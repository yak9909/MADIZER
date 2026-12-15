#include "core/Resynth.h"

#include <cmath>
#include <complex>

namespace madizer
{
void Resynth::prepare(double rate)
{
    hostRate = rate;
    gainCoef = (float) (1.0 - std::exp(-1.0 / (0.05 * rate)));
    for (auto& t : tables)
        t.assign((size_t) HarmonicTableBuilder::tableSize, 0.0f);
    for (auto* v : { &smoothAmp, &lastPhase, &tmpAmp, &tmpPhase, &tmpAmpB, &tmpPhaseB })
        v->assign((size_t) HarmonicTableBuilder::tableSize / 2, 0.0f);
    window.resize((size_t) grainLength);
    for (int i = 0; i < grainLength; ++i)   // ハン窓（周期の形）。4 重に重ねると和が 2
        window[(size_t) i] = 0.5f - 0.5f * (float) std::cos(6.283185307179586 * i / grainLength);
}

void Resynth::reset()
{
    frameA = -10;
    voiced = { false, false };
    smoothPath = smoothStarted = false;
    smoothCount = 0;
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
    // つまみ（高さ・フォルマント・倍音の数）の変化は、ふだんは次の刻み（約 5 ms ごと）で効く。
    // 刻みが進まないとき（SPEED 0% など）だけ、1024 サンプルに 1 回作り直す（毎回作り直すと、LFO をつないだとき重すぎた）
    const bool changed = ! (p == builtWith) && sinceBuild >= 1024;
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

bool Resynth::buildSmoothed(const HarmonicModel& m, int frame, int blendFrame, const HarmonicTableBuilder::Params& p, const Settings& s,
                            bool advanceSmooth, int hostSamples, float* table)
{
    const int maxCount = HarmonicTableBuilder::tableSize / 2;
    int n = HarmonicTableBuilder::partials(m, frame, p, tmpAmp.data(), tmpPhase.data(), maxCount);
    for (int k = n; k < maxCount; ++k)
        tmpAmp[(size_t) k] = 0.0f;
    if (blendFrame >= 0)
    {
        // 継ぎ目：大きさは直線で、位相は複素数の和の向き（大きさが 0 に近いときは重い方の位相）
        const float w = juce::jlimit(0.0f, 1.0f, s.blendWeight);
        const int nb = HarmonicTableBuilder::partials(m, blendFrame, p, tmpAmpB.data(), tmpPhaseB.data(), maxCount);
        for (int k = 0; k < juce::jmax(n, nb); ++k)
        {
            const float a = k < n ? tmpAmp[(size_t) k] : 0.0f, b = k < nb ? tmpAmpB[(size_t) k] : 0.0f;
            const float pa = k < n ? tmpPhase[(size_t) k] : tmpPhaseB[(size_t) k], pb = k < nb ? tmpPhaseB[(size_t) k] : pa;
            const auto z = std::polar(a * (1.0f - w), pa) + std::polar(b * w, pb);
            tmpAmp[(size_t) k] = a * (1.0f - w) + b * w;
            tmpPhase[(size_t) k] = std::abs(z) > 1e-9f ? std::arg(z) : (w < 0.5f ? pa : pb);
        }
        n = juce::jmax(n, nb);
    }
    // 平滑：鳴らし始めは今の値から。刻みが進むたびに、経った時間（ホストのサンプル）で近づける
    const float c = s.blurSeconds > 0.0 ? (float) (1.0 - std::exp(-(double) hostSamples / (s.blurSeconds * hostRate))) : 1.0f;
    for (int k = 0; k < maxCount; ++k)
    {
        if (! smoothStarted)
            smoothAmp[(size_t) k] = tmpAmp[(size_t) k];
        else if (advanceSmooth)
            smoothAmp[(size_t) k] += c * (tmpAmp[(size_t) k] - smoothAmp[(size_t) k]);
        if (k < n)
            lastPhase[(size_t) k] = tmpPhase[(size_t) k];
    }
    smoothStarted = true;
    // 有声の刻みでは、その刻みの倍音の数まで（高さが上がって折り返さないように）。無声の刻みでは、前の倍音を消えていくまで鳴らす
    if (n > 0)
        smoothCount = n;
    return builder.buildFrom(smoothAmp.data(), lastPhase.data(), smoothCount, table);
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
    if (s.blurSeconds > 0.0 || s.blendWeight > 0.0f)
    {
        // BLUR・継ぎ目：刻みが進むたびに、ならした倍音で表を作る（刻みの中ではつまみの変化を待つ）
        if (! smoothPath)
            frameA = -10;
        smoothPath = true;
        const int blendFrame = s.blendWeight > 0.0f ? m.frameFor(s.blendPosition, alpha) : -1;
        m.frameFor(position, alpha);   // alpha は読む位置のもの
        if (frame != frameA)
        {
            const int elapsed = juce::jmax(1, sinceBuild);
            if (frame == frameA + 1)
            {
                std::swap(tables[0], tables[1]);
                voiced[0] = voiced[1];
            }
            else
                voiced[0] = buildSmoothed(m, frame, blendFrame, p, s, false, elapsed, tables[0].data());
            voiced[1] = buildSmoothed(m, frame + 1, blendFrame < 0 ? -1 : blendFrame + 1, p, s, true, elapsed, tables[1].data());
            frameA = frame;
            sinceBuild = 0;
        }
    }
    else
    {
        if (smoothPath)
            frameA = -10;   // 今までの作りへ戻る（表を作り直す）
        smoothPath = smoothStarted = false;
        ensureTables(m, frame, p);
    }
    ++sinceBuild;
    float h = 0.0f;
    if (voiced[0] || voiced[1])
        h = (1.0f - (float) alpha) * HarmonicTableBuilder::read(tables[0].data(), psi)
            + (float) alpha * HarmonicTableBuilder::read(tables[1].data(), psi);
    // 基本波の位相：素材の sourcePerHost サンプル分の進み × 高さの倍率（SPEED によらない。SPEED 100%・高さそのままなら Φ(位置) と同じ）
    // 次の位置が同じ刻みの区間なら、その区間の傾き（Φ は区間の中で直線）
    const double next = position + s.sourcePerHost;
    if (m.frames() >= 2 && position >= frame * m.hop && next < (frame + 1) * m.hop)
        psi += s.pitchScale * s.sourcePerHost * (m.phase[(size_t) frame + 1] - m.phase[(size_t) frame]) / m.hop;
    else
        psi += s.pitchScale * (m.phaseAt(next) - m.phaseAt(position));
    if (psi > 1.0e6)
        psi = std::fmod(psi, 6.283185307179586);

    // ---- 残り ----
    const int dir = advance >= 0.0 ? 1 : -1;
    const double readStep = s.sourcePerHost;   // 粒の中は元の速さで読む
    const double deviation = std::abs(std::abs(advance) - readStep) / readStep;
    // 散らす量（0〜1）：今までは 1% より大きくずれたら 1。scatterRamp があれば、ずれに比例して 0 から 1 へ
    const double amount = s.freeResidual ? 1.0
                          : s.scatterRamp > 0.0 ? juce::jlimit(0.0, 1.0, deviation / s.scatterRamp)
                                                 : (deviation > 0.01 ? 1.0 : 0.0);
    const bool scatter = amount > 0.0;
    if (untilGrain <= 0)
    {
        for (auto& g : grains)
            if (g.age < 0)
            {
                double from = position;
                // 元の速さでないときは、粒の読み始めを少し散らす（同じ所のくり返しで櫛のような音になるのを避ける）
                if (scatter)
                {
                    seed = seed * 1664525u + 1013904223u;
                    from += ((double) (seed >> 8) / 16777216.0 - 0.5) * grainHop * readStep * amount;
                }
                g = { from, 0, dir };
                break;
            }
        untilGrain = grainHop;
    }
    --untilGrain;
    float rl = 0.0f, rr = 0.0f;
    const auto& res = m.residual;
    const bool stereo = res.getNumChannels() > 1;
    const bool readNoise = s.noise > 0.0f && res.getNumSamples() > 1;
    const float* r0 = readNoise ? res.getReadPointer(0) : nullptr;
    const float* r1 = readNoise && stereo ? res.getReadPointer(1) : nullptr;
    const int last = res.getNumSamples() - 1;
    for (auto& g : grains)
    {
        if (g.age < 0)
            continue;
        if (std::isnan(g.from))
            g.from = position - g.age * readStep * g.direction;
        if (readNoise)
        {
            const double at = g.from + g.age * readStep * g.direction;
            const float w = window[(size_t) g.age];
            const int i = (int) std::floor(at);
            if (i >= 0 && i < last)
            {
                const float f = (float) (at - i);
                rl += w * (r0[i] + (r0[i + 1] - r0[i]) * f);
                if (r1 != nullptr)
                    rr += w * (r1[i] + (r1[i + 1] - r1[i]) * f);
            }
            else if (i == last)
            {
                rl += w * r0[i];
                if (r1 != nullptr)
                    rr += w * r1[i];
            }
        }
        if (++g.age >= grainLength)
            g.age = -1;
    }
    // 元の速さなら粒はそろっているので、4 重のハン窓の和 2 で割る。速さが違うと粒は互いに無関係（読み始めを散らす）になり、
    // 大きさは窓の 2 乗の和（1.5）の平方根で割るのが合う（割らないと残りが約 4 dB 小さくなる）。切り替えは 50 ms でなめらかに
    // そろった粒の和は 2、無関係な粒の和は √1.5。散らす量で間をとる
    const float target = (float) (1.0 / (2.0 * (1.0 - amount) + 1.2247449 * amount));
    residualGain += (target - residualGain) * gainCoef;
    // 高さを変えるときは、有声の所の残りを弱める：有声の所の残りには、倍音で表しきれなかった元の高さの成分が入っていて、
    // 高さを変えると元の高さの影として聞こえる（2026-12-12 夜。そろわない倍音を残りに回したので、残りが −17 → −11.7 dB に増えた）。
    // ±0 では弱めない（元に戻る性質を保つ）。2 半音で最大に効かせる
    const double semis = std::abs(12.0 * std::log2(juce::jmax(1e-6, s.pitchScale)));
    const float voicedNow = (1.0f - (float) alpha) * (voiced[0] ? 1.0f : 0.0f) + (float) alpha * (voiced[1] ? 1.0f : 0.0f);
    const float shadowCut = 1.0f - voicedResidualCut * (float) juce::jmin(1.0, semis / 2.0) * voicedNow;
    const float noise = residualGain * s.noise * shadowCut;
    left = h + noise * rl;
    right = h + noise * (stereo ? rr : rl);
}
} // namespace madizer
