#include "core/Resynth.h"

#include <cmath>

namespace madizer
{
void Resynth::prepare(double rate)
{
    hostRate = rate;
    gainCoef = (float) (1.0 - std::exp(-1.0 / (0.05 * rate)));
    for (auto& t : tables)
        t.assign((size_t) HarmonicTableBuilder::tableSize, 0.0f);
    window.resize((size_t) grainLength);
    for (int i = 0; i < grainLength; ++i)   // ハン窓（周期の形）。4 重に重ねると和が 2
        window[(size_t) i] = 0.5f - 0.5f * (float) std::cos(6.283185307179586 * i / grainLength);
}

void Resynth::reset()
{
    frameA = -10;
    voiced = { false, false };
    sinceBuild = 0;
    psi = 0.0;
    for (auto& g : grains)
        g.age = -1;
    untilGrain = 0;
    residualGain = 0.5f;
}

void Resynth::start(const HarmonicModel& m, double position, int direction)
{
    reset();
    psi = m.phaseAt(position);
    // 粒の重なりを鳴らし始めからそろえる：前に 3 つの粒があったことにする（SPEED 100% なら、頭から残りそのもの）
    for (int g = 0; g < 3; ++g)
    {
        grains[(size_t) g].age = (g + 1) * grainHop;
        grains[(size_t) g].direction = direction >= 0 ? 1 : -1;
        grains[(size_t) g].from = std::numeric_limits<double>::quiet_NaN();   // 最初の next で、素材とホストのサンプルレートの比で決める
    }
    untilGrain = 0;
}

void Resynth::ensureTables(const HarmonicModel& m, int frame, const HarmonicTableBuilder::Params& p)
{
    // つまみ（高さ・フォルマント・倍音の数）が変わったら、64 サンプルに 1 回まで作り直す
    const bool changed = ! (p == builtWith) && sinceBuild >= 64;
    if (frame == frameA && ! changed)
        return;
    if (frame == frameA + 1 && ! changed)
    {
        std::swap(tables[0], tables[1]);
        voiced[0] = voiced[1];
    }
    else
        voiced[0] = builder.build(m, frame, p, tables[0].data());
    voiced[1] = builder.build(m, frame + 1, p, tables[1].data());
    frameA = frame;
    builtWith = p;
    sinceBuild = 0;
}

float Resynth::readResidual(const HarmonicModel& m, int channel, double at) const
{
    const auto& r = m.residual;
    if (r.getNumSamples() == 0)
        return 0.0f;
    const int c = juce::jmin(channel, r.getNumChannels() - 1);
    const int i = (int) std::floor(at);
    if (i < 0 || i + 1 >= r.getNumSamples())
        return i >= 0 && i < r.getNumSamples() ? r.getSample(c, i) : 0.0f;
    const float f = (float) (at - i);
    const float* x = r.getReadPointer(c);
    return x[i] + (x[i + 1] - x[i]) * f;
}

void Resynth::next(const HarmonicModel& m, double position, double advance, const Settings& s, float& left, float& right)
{
    // ---- 倍音 ----
    HarmonicTableBuilder::Params p;
    p.pitchScale = s.pitchScale;
    p.formant = s.formant;
    p.harmonics = s.harmonics;
    p.nyquistHz = 0.5 * hostRate * s.sourcePerHost;   // 表の周波数は素材のサンプルレートで数える（出す周波数 × 素材 ÷ ホスト）
    double alpha = 0.0;
    const int frame = m.frameFor(position, alpha);
    ensureTables(m, frame, p);
    ++sinceBuild;
    float h = 0.0f;
    if (voiced[0] || voiced[1])
        h = (1.0f - (float) alpha) * HarmonicTableBuilder::read(tables[0].data(), psi)
            + (float) alpha * HarmonicTableBuilder::read(tables[1].data(), psi);
    // 基本波の位相：素材の sourcePerHost サンプル分の進み × 高さの倍率（SPEED によらない。SPEED 100%・高さそのままなら Φ(位置) と同じ）
    psi += s.pitchScale * (m.phaseAt(position + s.sourcePerHost) - m.phaseAt(position));
    if (psi > 1.0e6)
        psi = std::fmod(psi, 6.283185307179586);

    // ---- 残り ----
    const int dir = advance >= 0.0 ? 1 : -1;
    const double readStep = s.sourcePerHost;   // 粒の中は元の速さで読む
    if (untilGrain <= 0)
    {
        for (auto& g : grains)
            if (g.age < 0)
            {
                double from = position;
                // 元の速さでないときは、粒の読み始めを少し散らす（同じ所のくり返しで櫛のような音になるのを避ける）
                if (std::abs(std::abs(advance) - readStep) > 0.01 * readStep)
                {
                    seed = seed * 1664525u + 1013904223u;
                    from += ((double) (seed >> 8) / 16777216.0 - 0.5) * grainHop * readStep;
                }
                g = { from, 0, dir };
                break;
            }
        untilGrain = grainHop;
    }
    --untilGrain;
    float rl = 0.0f, rr = 0.0f;
    const bool stereo = m.residual.getNumChannels() > 1;
    for (auto& g : grains)
    {
        if (g.age < 0)
            continue;
        if (std::isnan(g.from))
            g.from = position - g.age * readStep * g.direction;
        const double at = g.from + g.age * readStep * g.direction;
        const float w = window[(size_t) g.age];
        rl += w * readResidual(m, 0, at);
        if (stereo)
            rr += w * readResidual(m, 1, at);
        if (++g.age >= grainLength)
            g.age = -1;
    }
    // 元の速さなら粒はそろっているので、4 重のハン窓の和 2 で割る。速さが違うと粒は互いに無関係（読み始めを散らす）になり、
    // 大きさは窓の 2 乗の和（1.5）の平方根で割るのが合う（割らないと残りが約 4 dB 小さくなる）。切り替えは 50 ms でなめらかに
    const float target = std::abs(std::abs(advance) - readStep) > 0.01 * readStep ? 0.8164966f : 0.5f;
    residualGain += (target - residualGain) * gainCoef;
    const float noise = residualGain * s.noise;
    left = h + noise * rl;
    right = h + noise * (stereo ? rr : rl);
}
} // namespace madizer
