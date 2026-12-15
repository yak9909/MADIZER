#include "LabRender.h"

#include "core/HarmonicModel.h"
#include "core/Psola.h"
#include "core/Resynth.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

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

// STRETCH（Signalsmith。ブロック 120 ms・間隔 30 ms は presetDefault。D-097）。範囲を出力のレートに読み直してから伸ばす
juce::AudioBuffer<float> renderStretch(const Material& m, const Globals& g, double outRate, const std::atomic<bool>& cancel)
{
    const auto span = spanOf(m, g);
    const double natural = m.sampleRate / outRate;
    const int channels = juce::jmin(2, m.audio.getNumChannels());
    const int inLen = juce::jmax(1, (int) ((span.end - span.start) / natural));
    const int outLen = juce::jmax(1, (int) (inLen / g.speed));
    // 短い素材では exact が働かない（ブロックより短い）ので、後ろに無音を足して書き出し、あとで切る
    const int pad = (int) (0.5 * outRate);
    const int padOut = (int) (pad / g.speed);
    std::vector<std::vector<float>> in((size_t) channels, std::vector<float>((size_t) (inLen + pad), 0.0f));
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < inLen; ++i)
            in[(size_t) c][(size_t) i] = readHermite(m.audio, c, span.start + i * natural);
    std::vector<std::vector<float>> out((size_t) channels, std::vector<float>((size_t) (outLen + padOut), 0.0f));
    if (cancel)
        return {};
    signalsmith::stretch::SignalsmithStretch<float> st(0x4d41);
    st.presetDefault(channels, (float) outRate);
    st.setTransposeFactor((float) g.pitchScale());
    st.setFormantFactor((float) g.formant(), true);
    st.exact(in, inLen + pad, out, outLen + padOut);
    juce::AudioBuffer<float> result(2, outLen);
    for (int c = 0; c < 2; ++c)
        result.copyFrom(c, 0, out[(size_t) juce::jmin(c, channels - 1)].data(), outLen);
    return result;
}
} // namespace

juce::AudioBuffer<float> render(Method method, const Material& m, const Globals& g, const MethodParams& p, double outRate,
                                const std::atomic<bool>& cancel)
{
    if (m.audio.getNumSamples() == 0)
        return {};
    const auto span = spanOf(m, g);
    const double natural = m.sampleRate / outRate;   // 出力 1 サンプルで進む素材のサンプル（元の速さ）
    const double r = g.pitchScale(), f = g.formant();

    if (method == Method::stretch)
        return renderStretch(m, g, outRate, cancel);

    if (method == Method::resample)
    {
        const double advance = r * natural;
        const int len = juce::jmax(1, (int) ((span.end - span.start) / advance));
        juce::AudioBuffer<float> out(2, len);
        for (int i = 0; i < len; ++i)
            for (int c = 0; c < 2; ++c)
                out.setSample(c, i, readHermite(m.audio, c, span.start + i * advance));
        return out;
    }

    if (m.analysis == nullptr || m.analysis->harmonic == nullptr)
        return {};
    const auto& model = *m.analysis->harmonic;
    const double advance = g.speed * natural;
    const int len = juce::jmax(1, (int) ((span.end - span.start) / advance));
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
            const double pos = span.start + i * advance;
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
        rs.start(model, span.start, 1);
        madizer::Resynth::Settings s;
        s.pitchScale = r;
        s.formant = f;
        s.sourcePerHost = natural;
        s.harmonics = p.harmonics;
        s.noise = (float) p.noise;
        for (int i = 0; i < len; ++i)
        {
            if ((i & 4095) == 0 && cancel)
                return {};
            float l = 0.0f, rr = 0.0f;
            rs.next(model, span.start + i * advance, advance, s, l, rr);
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
    s.noise = p.noiseSource == 0 ? (float) p.noise : 0.0f;
    s.blurSeconds = p.blurMs / 1000.0;
    s.phase = p.phase == 0 ? madizer::AdditiveSynth::Phase::source
                           : p.phase == 1 ? madizer::AdditiveSynth::Phase::random : madizer::AdditiveSynth::Phase::zero;
    synth.start(model, span.start, s);
    // Residual：倍音でない成分を、今の Resynth と同じく残りを粒で読んで足す（倍音 0 本の Resynth）
    madizer::Resynth residual;
    madizer::Resynth::Settings rs;
    const bool useResidual = p.noiseSource == 1 && p.noise > 0.0;
    if (useResidual)
    {
        residual.prepare(outRate);
        residual.reset();
        residual.start(model, span.start, 1);
        rs.pitchScale = r;
        rs.formant = f;
        rs.sourcePerHost = natural;
        rs.harmonics = 0;
        rs.noise = (float) p.noise;
    }
    for (int i = 0; i < len; ++i)
    {
        if ((i & 4095) == 0 && cancel)
            return {};
        const double pos = span.start + i * advance;
        const float v = synth.next(model, m.bands.get(), pos, s);
        float l = v, rr = v;
        if (useResidual)
        {
            float nl = 0.0f, nr = 0.0f;
            residual.next(model, pos, advance, rs, nl, nr);
            l += nl;
            rr += nr;
        }
        out.setSample(0, i, l);
        out.setSample(1, i, rr);
    }
    return out;
}
} // namespace lab
