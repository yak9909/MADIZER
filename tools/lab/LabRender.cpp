#include "LabRender.h"

#include "core/HarmonicModel.h"
#include "core/Psola.h"
#include "core/Resynth.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace lab
{
double Globals::pitchScale() const
{
    return std::pow(2.0, semitones / 12.0);
}

double Globals::formant() const
{
    return std::pow(2.0, (shift + (1.0 - keep) * semitones) / 12.0);
}

bool Globals::identity() const
{
    return semitones == 0.0 && shift == 0.0 && speed == 1.0;
}

namespace
{
float readHermite(const juce::AudioBuffer<float>& audio, int channel, double pos)
{
    const int n = audio.getNumSamples();
    const float* data = audio.getReadPointer(juce::jmin(channel, audio.getNumChannels() - 1));
    const int i = (int) std::floor(pos);
    const float t = (float) (pos - (double) i);
    const auto at = [data, n](int k) { return k >= 0 && k < n ? data[k] : 0.0f; };
    const float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

struct Span
{
    double start = 0.0, end = 0.0;
};

Span spanOf(const Material& m, const Globals& g)
{
    const double n = m.audio.getNumSamples();
    Span s { juce::jlimit(0.0, n, g.from * n), juce::jlimit(0.0, n, g.to * n) };
    if (s.end <= s.start + 16.0)
        s.end = juce::jmin(n, s.start + 16.0);
    return s;
}

ReadPath pathWithAdvance(const Material& m, const Globals& g, double advance)
{
    const auto span = spanOf(m, g);
    const double n = m.audio.getNumSamples();
    ReadPath p;
    p.start = span.start;
    p.advance = advance;
    if (g.loop)
    {
        p.loopStart = juce::jlimit(span.start, span.end, g.loopFrom * n);
        p.loopEnd = juce::jlimit(span.start, span.end, g.loopTo * n);
        p.loop = p.loopEnd - p.loopStart >= 2.0;
    }
    return p;
}

// 書き出す長さ（出力のサンプル）：ループなら押し続ける長さ、なければ範囲の終わりまで
int outputLength(const Material& m, const Globals& g, const ReadPath& p, double outRate)
{
    if (p.loop)
        return juce::jmax(1, (int) (g.holdSeconds * outRate));
    const auto span = spanOf(m, g);
    return juce::jmax(1, (int) ((span.end - span.start) / p.advance));
}

// Resample・STRETCH のループのクロスフェード。プラグインの SamplerVoice::prepareLoopFade・loopFadeGains と同じ式（D-103）：
// 終わりの F 手前から、開始の F 手前からの音を重ね、曲線は 2 つの音の相関に合わせる
struct WaveFade
{
    double length = 0.0, loopLength = 0.0, loopEnd = 0.0;
    double correlation = 1.0;

    WaveFade(const Material& m, const ReadPath& p, double fraction)
    {
        if (! p.loop || fraction <= 0.0)
            return;
        loopLength = p.loopEnd - p.loopStart;
        loopEnd = p.loopEnd;
        const double fade = juce::jmin(juce::jlimit(0.0, 1.0, fraction) * loopLength, p.loopStart);
        if (fade < 2.0)
            return;
        length = fade;
        const int step = juce::jmax(1, (int) (fade / 1024.0));
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (double d = 0.0; d < fade; d += step)
        {
            float a = 0.0f, b = 0.0f;
            for (int c = 0; c < m.audio.getNumChannels(); ++c)
            {
                a += readHermite(m.audio, c, p.loopEnd - fade + d);
                b += readHermite(m.audio, c, p.loopStart - fade + d);
            }
            ab += (double) a * b;
            aa += (double) a * a;
            bb += (double) b * b;
        }
        correlation = aa > 1e-12 && bb > 1e-12 ? juce::jlimit(0.0, 1.0, ab / std::sqrt(aa * bb)) : 0.0;
    }

    float read(const Material& m, int channel, double pos) const
    {
        if (length <= 0.0 || pos < loopEnd - length || pos >= loopEnd)
            return readHermite(m.audio, channel, pos);
        const double t = (pos - (loopEnd - length)) / length;
        const double o = 0.5 * std::sin(juce::MathConstants<double>::pi * (t - 0.5));
        const double e = std::sqrt(juce::jmax(0.0, (1.0 - 2.0 * o * o * (1.0 - correlation)) / (2.0 * (1.0 + correlation))));
        return (float) ((e - o) * readHermite(m.audio, channel, pos) + (e + o) * readHermite(m.audio, channel, pos - loopLength));
    }
};

// STRETCH（Signalsmith。ブロック 120 ms・間隔 30 ms は presetDefault。D-097）。範囲を出力のレートに読み直してから伸ばす。
// ループのときは、読み直す所でループを折り返して（クロスフェードも入れて）から伸ばす
juce::AudioBuffer<float> renderStretch(const Material& m, const Globals& g, double outRate, const std::atomic<bool>& cancel)
{
    const double natural = m.sampleRate / outRate;
    const auto in0 = pathWithAdvance(m, g, natural);
    const auto out0 = pathWithAdvance(m, g, g.speed * natural);
    const WaveFade fade(m, in0, g.waveFade);
    const int channels = juce::jmin(2, m.audio.getNumChannels());
    const int outLen = outputLength(m, g, out0, outRate);
    const int inLen = in0.loop ? juce::jmax(1, (int) (outLen * g.speed)) : outputLength(m, g, in0, outRate);
    const int outLenFinal = in0.loop ? outLen : juce::jmax(1, (int) (inLen / g.speed));
    // 短い素材では exact が働かない（ブロックより短い）ので、後ろに無音を足して書き出し、あとで切る
    const int pad = (int) (0.5 * outRate);
    const int padOut = (int) (pad / g.speed);
    std::vector<std::vector<float>> in((size_t) channels, std::vector<float>((size_t) (inLen + pad), 0.0f));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < inLen; ++i)
            in[(size_t) c][(size_t) i] = fade.read(m, c, in0.at(i));
    std::vector<std::vector<float>> out((size_t) channels, std::vector<float>((size_t) (outLenFinal + padOut), 0.0f));
    if (cancel)
        return {};
    signalsmith::stretch::SignalsmithStretch<float> st(0x4d41);
    st.presetDefault(channels, (float) outRate);
    st.setTransposeFactor((float) g.pitchScale());
    st.setFormantFactor((float) g.formant(), true);
    st.exact(in, inLen + pad, out, outLenFinal + padOut);
    juce::AudioBuffer<float> result(2, outLenFinal);
    for (int c = 0; c < 2; ++c)
        result.copyFrom(c, 0, out[(size_t) juce::jmin(c, channels - 1)].data(), outLenFinal);
    return result;
}

// 発音の頭の前後で 1（倍音でない成分を元の残りにする）、離れると 0。頭の 3 ms 手前から入り、attack のあと attack/2 で抜ける
struct AttackWeight
{
    std::vector<double> onsets;
    double pre = 0.0, hold = 0.0, release = 0.0;

    AttackWeight(const Material& m, double attackMs)
    {
        if (attackMs <= 0.0 || m.analysis == nullptr)
            return;
        for (const auto& o : m.analysis->onsets)
            onsets.push_back((double) o.sample);
        pre = 0.003 * m.sampleRate;
        hold = attackMs * 0.001 * m.sampleRate;
        release = 0.5 * hold;
    }

    float at(double pos) const
    {
        if (onsets.empty())
            return 0.0f;
        // pos より後ろで一番近い頭と、前で一番近い頭
        auto it = std::upper_bound(onsets.begin(), onsets.end(), pos);
        float w = 0.0f;
        if (it != onsets.end())
        {
            const double d = *it - pos;   // 頭の手前
            if (d < pre)
                w = juce::jmax(w, (float) (1.0 - d / pre));
        }
        if (it != onsets.begin())
        {
            const double d = pos - *(it - 1);   // 頭のあと
            if (d <= hold)
                w = 1.0f;
            else if (d < hold + release)
                w = juce::jmax(w, (float) (1.0 - (d - hold) / release));
        }
        return w;
    }
};
} // namespace

ReadPath readPathFor(Method method, const Material& m, const Globals& g, double outRate)
{
    const double natural = m.sampleRate / outRate;
    return pathWithAdvance(m, g, method == Method::resample ? g.pitchScale() * natural : g.speed * natural);
}

juce::AudioBuffer<float> render(Method method, const Material& m, const Globals& g, const MethodParams& p, double outRate,
                                const std::atomic<bool>& cancel)
{
    if (m.audio.getNumSamples() == 0)
        return {};
    const double natural = m.sampleRate / outRate;   // 出力 1 サンプルで進む素材のサンプル（元の速さ）
    const double r = g.pitchScale(), f = g.formant();

    if (method == Method::stretch)
        return renderStretch(m, g, outRate, cancel);

    const auto path = readPathFor(method, m, g, outRate);
    const int len = outputLength(m, g, path, outRate);
    const double advance = path.advance;

    if (method == Method::resample)
    {
        const WaveFade fade(m, path, g.waveFade);
        juce::AudioBuffer<float> out(2, len);
        for (int i = 0; i < len; ++i)
        {
            const double pos = path.at(i);
            for (int c = 0; c < 2; ++c)
                out.setSample(c, i, fade.read(m, c, pos));
        }
        return out;
    }

    if (m.analysis == nullptr || m.analysis->harmonic == nullptr)
        return {};
    const auto& model = *m.analysis->harmonic;
    juce::AudioBuffer<float> out(2, len);
    out.clear();

    if (method == Method::psola)
    {
        // Shifted：無声の所に混ぜる音を、STRETCH でキーへ移した音にする（出力と時刻がそろう）
        juce::AudioBuffer<float> shifted;
        const bool useShifted = p.unvoiced == 1 && ! g.identity();
        if (useShifted)
            shifted = renderStretch(m, g, outRate, cancel);
        madizer::Psola psola;
        psola.prepare();
        psola.reset();
        psola.tuning.reach = p.reach;
        psola.tuning.fadeSeconds = p.fadeMs / 1000.0;
        psola.tuning.dryAtAnySpeed = useShifted;
        psola.tuning.unvoicedGain = (float) juce::Decibels::decibelsToGain(p.unvoicedGainDb, -100.0);
        const madizer::Psola::Source source { &m.audio, m.analysis.get(), outRate / m.sampleRate };
        for (int i = 0; i < len; ++i)
        {
            if ((i & 4095) == 0 && cancel)
                return {};
            const double pos = path.at(i);
            float dl, dr;
            if (useShifted)
            {
                dl = i < shifted.getNumSamples() ? shifted.getSample(0, i) : 0.0f;
                dr = i < shifted.getNumSamples() ? shifted.getSample(1, i) : 0.0f;
            }
            else
            {
                dl = readHermite(m.audio, 0, pos);
                dr = readHermite(m.audio, 1, pos);
            }
            float l = 0.0f, rr = 0.0f;
            psola.next(source, pos, advance, r, f, dl, dr, l, rr);
            out.setSample(0, i, l);
            out.setSample(1, i, rr);
        }
        return out;
    }

    if (method == Method::resynth)
    {
        madizer::Resynth rs;
        rs.prepare(outRate);
        rs.reset();
        rs.start(model, path.start, 1);
        madizer::Resynth::Settings s;
        s.pitchScale = r;
        s.formant = f;
        s.sourcePerHost = natural;
        s.harmonics = p.harmonics;
        s.noise = (float) p.noise;
        s.blurSeconds = p.blurMs / 1000.0;
        // ループの継ぎ目（Additive と同じ「継ぎ目 ms」）
        const double loopLength = path.loopEnd - path.loopStart;
        const double spectFade = path.loop ? juce::jmin(g.spectFadeSeconds * m.sampleRate, 0.5 * loopLength, path.loopStart) : 0.0;
        for (int i = 0; i < len; ++i)
        {
            if ((i & 4095) == 0 && cancel)
                return {};
            const double pos = path.at(i);
            s.blendWeight = 0.0f;
            if (spectFade >= 1.0 && pos >= path.loopEnd - spectFade)
            {
                s.blendPosition = pos - loopLength;
                s.blendWeight = (float) ((pos - (path.loopEnd - spectFade)) / spectFade);
            }
            float l = 0.0f, rr = 0.0f;
            rs.next(model, pos, advance, s, l, rr);
            out.setSample(0, i, l);
            out.setSample(1, i, rr);
        }
        return out;
    }

    // Additive（案）
    madizer::AdditiveSynth synth;
    synth.prepare(outRate);
    madizer::AdditiveSynth::Settings s;
    s.pitchScale = r;
    s.formant = f;
    s.sourcePerHost = natural;
    s.harmonics = p.harmonics;
    const float bandNoise = p.noiseSource == 0 ? (float) p.noise : 0.0f;
    s.noise = bandNoise;
    s.blurSeconds = p.blurMs / 1000.0;
    s.phase = p.phase == 0 ? madizer::AdditiveSynth::Phase::source
                           : p.phase == 1 ? madizer::AdditiveSynth::Phase::random : madizer::AdditiveSynth::Phase::zero;
    synth.start(model, path.start, s);
    // Residual：倍音でない成分を、今の Resynth と同じく残りを粒で読んで足す（倍音 0 本の Resynth）。
    // 帯域の雑音のときも、発音の頭の前後（attackMs）だけは元の残りにする（Resynth のアタック感。2026-12-15 のユーザーの評価）
    const AttackWeight attack(m, p.noiseSource == 0 ? p.attackMs : 0.0);
    madizer::Resynth residual;
    madizer::Resynth::Settings rs;
    const bool useResidual = p.noise > 0.0 && (p.noiseSource == 1 || ! attack.onsets.empty());
    if (useResidual)
    {
        residual.prepare(outRate);
        residual.reset();
        residual.start(model, path.start, 1);
        rs.pitchScale = r;
        rs.formant = f;
        rs.sourcePerHost = natural;
        rs.harmonics = 0;
        rs.noise = (float) p.noise;
    }
    // Spec のループの継ぎ目：終わりの手前 F で、表をループの頭の手前の所へ移していく（発振器は回したまま）
    const double loopLength = path.loopEnd - path.loopStart;
    const double spectFade = path.loop ? juce::jmin(g.spectFadeSeconds * m.sampleRate, 0.5 * loopLength, path.loopStart) : 0.0;
    bool wrapped = false;   // 一度ループで折り返したか（アタックは鳴らし始めの 1 回だけ）
    double previous = path.start;
    for (int i = 0; i < len; ++i)
    {
        if ((i & 4095) == 0 && cancel)
            return {};
        const double pos = path.at(i);
        wrapped = wrapped || pos < previous;
        previous = pos;
        s.blendWeight = 0.0f;
        if (spectFade >= 1.0 && pos >= path.loopEnd - spectFade)
        {
            s.blendPosition = pos - loopLength;
            s.blendWeight = (float) ((pos - (path.loopEnd - spectFade)) / spectFade);
        }
        const float w = p.noiseSource == 0 ? (wrapped ? 0.0f : attack.at(pos)) : 1.0f;   // 元の残りの重み
        s.noise = bandNoise * (1.0f - w);
        const float v = synth.next(model, m.bands.get(), pos, s);
        float l = v, rr = v;
        if (useResidual)
        {
            float nl = 0.0f, nr = 0.0f;
            residual.next(model, pos, advance, rs, nl, nr);
            l += w * nl;
            rr += w * nr;
        }
        out.setSample(0, i, l);
        out.setSample(1, i, rr);
    }
    return out;
}
} // namespace lab
