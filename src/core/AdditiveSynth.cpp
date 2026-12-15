#include "core/AdditiveSynth.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
namespace
{
constexpr double twoPi = 6.283185307179586;
// 臨界帯域の境目（Zwicker の 24 帯。Hz）。一番上の帯は素材・出力のナイキストの手前で切る
constexpr std::array<double, AdditiveSynth::bands + 1> edges { 20,   100,  200,  300,  400,  510,  630,  770,  920,
                                                               1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700,
                                                               4400, 5300, 6400, 7700, 9500, 12000, 15500 };

struct Coefs
{
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    bool enabled = false;
};

// 帯 b の帯域通過（2 次。山の高さ 1）。帯がナイキストを越えるなら使わない
Coefs design(double fs, int b)
{
    Coefs c;
    const double lo = edges[(size_t) b], hi = std::min(edges[(size_t) b + 1], 0.48 * fs);
    if (lo >= hi * 0.98)
        return c;
    const double fc = std::sqrt(lo * hi), q = fc / (hi - lo);
    const double w0 = twoPi * fc / fs, alpha = std::sin(w0) / (2.0 * q), a0 = 1.0 + alpha;
    c.b0 = (float) (alpha / a0);
    c.b1 = 0.0f;
    c.b2 = (float) (-alpha / a0);
    c.a1 = (float) (-2.0 * std::cos(w0) / a0);
    c.a2 = (float) ((1.0 - alpha) / a0);
    c.enabled = true;
    return c;
}

// 単位の白色雑音（分散 1）を通したときの RMS（帯の大きさを雑音の大きさに直す係数）
float calibrate(const Coefs& c)
{
    if (! c.enabled)
        return 0.0f;
    juce::Random r(0x5eed);
    float z1 = 0, z2 = 0;
    double e = 0.0;
    const int skip = 4096, n = 1 << 17;
    for (int i = 0; i < skip + n; ++i)
    {
        const float x = (r.nextFloat() * 2.0f - 1.0f) * 1.7320508f;
        const float y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        if (i >= skip)
            e += (double) y * y;
    }
    return (float) std::sqrt(e / n);
}
} // namespace

std::shared_ptr<const AdditiveSynth::NoiseBands> AdditiveSynth::buildNoiseBands(const HarmonicModel& m)
{
    auto out = std::make_shared<NoiseBands>();
    out->hop = m.hop;
    out->frames = m.frames();
    out->rms.assign((size_t) out->frames * bands, 0.0f);
    const int n = m.residual.getNumSamples(), channels = m.residual.getNumChannels();
    if (n == 0 || channels == 0 || out->frames == 0)
        return out;
    std::vector<float> mono((size_t) n, 0.0f);
    for (int c = 0; c < channels; ++c)
    {
        const float* x = m.residual.getReadPointer(c);
        for (int i = 0; i < n; ++i)
            mono[(size_t) i] += x[i] / (float) channels;
    }
    std::vector<double> prefix((size_t) n + 1);
    for (int b = 0; b < bands; ++b)
    {
        const auto c = design(m.sampleRate, b);
        if (! c.enabled)
            continue;
        float z1 = 0, z2 = 0;
        prefix[0] = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float x = mono[(size_t) i];
            const float y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            prefix[(size_t) i + 1] = prefix[(size_t) i] + (double) y * y;
        }
        // 刻み f の大きさ：中心 f·hop の前後 1 刻みの RMS
        for (int f = 0; f < out->frames; ++f)
        {
            const int from = juce::jlimit(0, n, (int) std::floor((f - 1) * m.hop));
            const int to = juce::jlimit(0, n, (int) std::ceil((f + 1) * m.hop));
            if (to > from)
                out->rms[(size_t) f * bands + (size_t) b] = (float) std::sqrt((prefix[(size_t) to] - prefix[(size_t) from]) / (to - from));
        }
    }
    return out;
}

void AdditiveSynth::prepare(double rate)
{
    hostRate = rate;
    const size_t k = (size_t) HarmonicModel::maxHarmonics;
    osc.assign(k, { 1.0, 0.0 });
    step.assign(k, { 1.0, 0.0 });
    amp.assign(k, 0.0f);
    ampTarget.assign(k, 0.0f);
    ampFrom.assign(k, 0.0f);
    tmpA.assign(k, 0.0f);
    tmpB.assign(k, 0.0f);
    tmpC.assign(k, 0.0f);
    tmpPhase.assign(k, 0.0f);
    tmpPhaseB.assign(k, 0.0f);
    for (int b = 0; b < bands; ++b)
    {
        const auto c = design(hostRate, b);
        filters[(size_t) b] = {};
        filters[(size_t) b].b0 = c.b0;
        filters[(size_t) b].b1 = c.b1;
        filters[(size_t) b].b2 = c.b2;
        filters[(size_t) b].a1 = c.a1;
        filters[(size_t) b].a2 = c.a2;
        calib[(size_t) b] = calibrate(c);
    }
}

float AdditiveSynth::white()
{
    seed = seed * 1664525u + 1013904223u;
    return ((float) (seed >> 8) / 8388608.0f - 1.0f) * 1.7320508f;   // 一様乱数 −1〜1 を分散 1 に
}

void AdditiveSynth::start(const HarmonicModel& m, double position, const Settings& s)
{
    started = false;
    untilUpdate = 0;
    blockPos = 0;
    active = 0;
    lastF0 = 0.0;
    std::fill(amp.begin(), amp.end(), 0.0f);
    std::fill(ampFrom.begin(), ampFrom.end(), 0.0f);
    for (auto& f : filters)
        f.z1 = f.z2 = 0.0f;
    gain.fill(0.0f);
    gainFrom.fill(0.0f);
    gainTarget.fill(0.0f);
    // 鳴らし始めの位相
    juce::Random r(0x0dd);
    const double phi = m.frames() > 0 ? m.phaseAt(position) : 0.0;
    double alpha = 0.0;
    const int frame = m.frames() > 0 ? m.frameFor(position, alpha) : 0;
    const int nearest = juce::jlimit(0, juce::jmax(0, m.frames() - 1), alpha < 0.5 ? frame : frame + 1);
    HarmonicTableBuilder::Params p;
    p.pitchScale = s.pitchScale;
    p.formant = s.formant;
    p.harmonics = s.harmonics;
    p.nyquistHz = 0.45 * hostRate;
    const int count = m.frames() > 0 ? HarmonicTableBuilder::partials(m, nearest, p, tmpA.data(), tmpPhase.data(), (int) tmpA.size()) : 0;
    for (size_t k = 0; k < osc.size(); ++k)
    {
        double ph = 0.0;
        if (s.phase == Phase::source)
            ph = (double) (k + 1) * phi + ((int) k < count ? (double) tmpPhase[k] : 0.0);
        else if (s.phase == Phase::random)
            ph = twoPi * r.nextDouble();
        osc[k] = std::polar(1.0, ph);
    }
}

double AdditiveSynth::targetsAt(const HarmonicModel& m, const NoiseBands* noise, double position, const Settings& s, float* ampOut,
                                float* bandOut)
{
    const int frames = m.frames();
    double alpha = 0.0;
    const int f = frames > 0 ? m.frameFor(position, alpha) : 0;
    const int g = juce::jmin(f + 1, juce::jmax(0, frames - 1));
    HarmonicTableBuilder::Params p;
    p.pitchScale = s.pitchScale;
    p.formant = s.formant;
    p.harmonics = s.harmonics;
    p.nyquistHz = 0.45 * hostRate;   // 塊の中で高さが動いても折り返さないよう、ナイキストの手前まで
    const int maxCount = (int) tmpA.size();
    const int countA = frames > 0 ? HarmonicTableBuilder::partials(m, f, p, tmpA.data(), tmpPhase.data(), maxCount) : 0;
    const int countB = frames > 0 ? HarmonicTableBuilder::partials(m, g, p, tmpB.data(), tmpPhase.data(), maxCount) : 0;
    const float fa = countA > 0 ? m.f0[(size_t) f] : 0.0f, fb = countB > 0 ? m.f0[(size_t) g] : 0.0f;
    double f0 = 0.0;
    if (fa > 0.0f && fb > 0.0f)
        f0 = fa + (fb - fa) * alpha;
    else
        f0 = std::max(fa, fb);
    const float a = (float) (1.0 - alpha);
    for (int k = 0; k < (int) amp.size(); ++k)
        ampOut[k] = (k < countA ? tmpA[(size_t) k] * a : 0.0f) + (k < countB ? tmpB[(size_t) k] * (1.0f - a) : 0.0f);
    for (int b = 0; b < bands; ++b)
    {
        float target = 0.0f;
        if (noise != nullptr && noise->frames > 0 && calib[(size_t) b] > 0.0f)
        {
            const int nf = juce::jlimit(0, noise->frames - 1, f), ng = juce::jlimit(0, noise->frames - 1, g);
            const float r = noise->at(nf)[b] * a + noise->at(ng)[b] * (1.0f - a);
            target = s.noise * r / calib[(size_t) b];
        }
        bandOut[b] = target;
    }
    return f0;
}

void AdditiveSynth::update(const HarmonicModel& m, const NoiseBands* noise, double position, const Settings& s)
{
    double f0 = targetsAt(m, noise, position, s, ampTarget.data(), gainTarget.data());
    // 基本波の速さを Φ の傾き（その刻みの間の位相の進み＝瞬時周波数）から取る（Harmor が測った瞬時周波数で発振器を回すのにあたる）。
    // F0 をつないだ値で回すと Φ から少しずつずれ、SPEED 100% でも元の音の波形からずれていった（2026-12-16 に測った）
    if (s.followPhaseSlope && f0 > 0.0 && s.blendWeight <= 0.0f)
    {
        const double omega = m.omegaAt(position);
        if (omega > 0.0)
            f0 = omega * m.sampleRate / twoPi;
    }
    if (s.blendWeight > 0.0f)
    {
        // ループの継ぎ目：もう 1 つの位置の表と混ぜる（大きさは直線、F0 は両方が有声なら直線）
        const float w = juce::jlimit(0.0f, 1.0f, s.blendWeight);
        const double f0b = targetsAt(m, noise, s.blendPosition, s, tmpC.data(), gainBlend.data());
        for (size_t k = 0; k < ampTarget.size(); ++k)
            ampTarget[k] = ampTarget[k] * (1.0f - w) + tmpC[k] * w;
        for (int b = 0; b < bands; ++b)
            gainTarget[(size_t) b] = gainTarget[(size_t) b] * (1.0f - w) + gainBlend[(size_t) b] * w;
        if (f0 > 0.0 && f0b > 0.0)
            f0 = f0 + (f0b - f0) * w;
        else if (w >= 0.5f)
            f0 = f0b;
    }
    if (f0 > 0.0)
        lastF0 = f0;
    const double outF0 = lastF0 * s.pitchScale;
    const int limit = outF0 > 0.0 ? juce::jmin((int) amp.size(), (int) std::floor(0.45 * hostRate / outF0)) : 0;
    for (int k = limit; k < (int) amp.size(); ++k)
        ampTarget[(size_t) k] = 0.0f;
    const double c = s.blurSeconds > 0.0 ? 1.0 - std::exp(-(double) block / (s.blurSeconds * hostRate)) : 1.0;
    int newActive = 0;
    const int previousActive = active;
    for (int k = 0; k < (int) amp.size(); ++k)
    {
        ampFrom[(size_t) k] = amp[(size_t) k];
        const float target = ampTarget[(size_t) k];
        float v = started ? amp[(size_t) k] + (float) c * (target - amp[(size_t) k]) : target;
        if (std::abs(v) < 1.0e-7f && target == 0.0f)
            v = 0.0f;
        amp[(size_t) k] = v;
        if (! started)
            ampFrom[(size_t) k] = v;
        if (v != 0.0f || ampFrom[(size_t) k] != 0.0f)
            newActive = k + 1;
        if (outF0 > 0.0)
            step[(size_t) k] = std::polar(1.0, twoPi * (double) (k + 1) * outF0 / hostRate);
    }
    // 新しく鳴り始める倍音は、基本波と位相の関係をそろえて始める（倍音どうしが打ち消し合わないように）
    if (started && newActive > previousActive && previousActive > 0)
    {
        const double base = std::arg(osc[0]);
        for (int k = previousActive; k < newActive; ++k)
            osc[(size_t) k] = std::polar(1.0, (double) (k + 1) * base);
    }
    active = newActive;
    // 位相のそろえ（Settings の説明）
    if ((s.relativeLock > 0.0f || s.absolutePull > 0.0f) && active > 0 && m.frames() > 0)
    {
        double alpha = 0.0;
        const int frame = m.frameFor(position, alpha);
        const int fa = juce::jlimit(0, m.frames() - 1, frame), fb = juce::jlimit(0, m.frames() - 1, frame + 1);
        HarmonicTableBuilder::Params p;
        p.pitchScale = s.pitchScale;
        p.formant = s.formant;
        p.harmonics = s.harmonics;
        p.nyquistHz = 0.45 * hostRate;
        const auto wrap = [](double x) { return x - twoPi * std::floor(x / twoPi + 0.5); };
        // θ_k は前後の刻みの値を、割合で（2π の飛びを避けて）つなぐ。一番近い刻みだけだと、刻みが変わるたびに目標が跳ぶ
        int count = HarmonicTableBuilder::partials(m, fa, p, tmpC.data(), tmpPhase.data(), (int) tmpC.size());
        const int countB = HarmonicTableBuilder::partials(m, fb, p, tmpB.data(), tmpPhaseB.data(), (int) tmpB.size());
        for (int k = 0; k < juce::jmin(count, countB); ++k)
            tmpPhase[(size_t) k] = (float) (tmpPhase[(size_t) k] + alpha * wrap(tmpPhaseB[(size_t) k] - tmpPhase[(size_t) k]));
        if (count == 0 && countB > 0)
        {
            count = countB;
            std::copy(tmpPhaseB.begin(), tmpPhaseB.begin() + countB, tmpPhase.begin());
        }
        if (count > 0)
        {
            double base = std::arg(osc[0]);
            if (s.absolutePull > 0.0f && std::abs(s.pitchScale - 1.0) < 1e-9)
                base += (double) juce::jlimit(0.0f, 1.0f, s.absolutePull) * wrap(m.phaseAt(position) + tmpPhase[0] - base);
            osc[0] = std::polar(1.0, base);
            // 山にそろえるのは時定数 5 ms（仮）で少しずつ寄せる（一気に合わせると、読む位置が跳んだ所で倍音の位相が跳ぶ）。
            // 頭で元の位相へ寄せるのは呼ぶ側の重みのまま
            const double lockRate = 1.0 - std::exp(-(double) block / (0.005 * hostRate));
            const double w = juce::jlimit(0.0, 1.0, juce::jmax((double) s.relativeLock * lockRate, (double) s.absolutePull));
            for (int k = 1; k < juce::jmin(active, count); ++k)
            {
                const double current = std::arg(osc[(size_t) k]);
                const double target = (double) (k + 1) * (base - tmpPhase[0]) + tmpPhase[(size_t) k];
                osc[(size_t) k] = std::polar(1.0, current + w * wrap(target - current));
            }
        }
    }
    for (int k = 0; k < active; ++k)
        osc[(size_t) k] /= std::abs(osc[(size_t) k]);   // 掛け算の誤差で大きさがずれないように

    // 倍音でない成分の大きさ
    for (int b = 0; b < bands; ++b)
    {
        gainFrom[(size_t) b] = started ? gain[(size_t) b] : gainTarget[(size_t) b];
        gain[(size_t) b] = gainTarget[(size_t) b];
    }
    started = true;
}

float AdditiveSynth::next(const HarmonicModel& m, const NoiseBands* noise, double position, const Settings& s)
{
    if (untilUpdate <= 0)
    {
        update(m, noise, position, s);
        untilUpdate = block;
        blockPos = 0;
    }
    const float t = (float) (blockPos + 1) / (float) block;
    double out = 0.0;
    for (int k = 0; k < active; ++k)
    {
        osc[(size_t) k] *= step[(size_t) k];
        const float a = ampFrom[(size_t) k] + (amp[(size_t) k] - ampFrom[(size_t) k]) * t;
        out += (double) a * osc[(size_t) k].real();
    }
    const float w = white();
    for (int b = 0; b < bands; ++b)
    {
        if (calib[(size_t) b] <= 0.0f)
            continue;
        const float g = gainFrom[(size_t) b] + (gain[(size_t) b] - gainFrom[(size_t) b]) * t;
        const float y = filters[(size_t) b].process(w);   // 大きさが 0 でも回す（鳴り始めで状態が古くならないように）
        out += (double) (g * y);
    }
    ++blockPos;
    --untilUpdate;
    return (float) out;
}
} // namespace madizer
