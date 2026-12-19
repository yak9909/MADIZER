#include "core/HarmonicModel.h"

#include "core/Analysis.h"

#include <array>
#include <cmath>
#include <complex>

namespace madizer
{
namespace
{
constexpr double twoPi = 6.283185307179586;
// 倍音を測る窓の長さ（周期の数。2 のべき乗）。ハン窓なら、F0 が一定のとき隣の倍音はちょうど 0 の所に来る。
// 短いほど声の高さの揺れ（ビブラート）に強い（のこぎり波 ＋ ビブラート 40 セントで、2 周期なら残り −27.8 dB、4 周期なら −24.4 dB）
constexpr int windowOrder = 1, windowPeriods = 1 << windowOrder;

double wrapPi(double x)
{
    x = std::fmod(x + juce::MathConstants<double>::pi, twoPi);
    if (x < 0.0)
        x += twoPi;
    return x - juce::MathConstants<double>::pi;
}

// 4 点のエルミート補間（範囲の外は 0）
float hermite(const float* x, int n, double t)
{
    const int i = (int) std::floor(t);
    const float f = (float) (t - i);
    const auto at = [&](int k) { return k >= 0 && k < n ? x[k] : 0.0f; };
    const float xm = at(i - 1), x0 = at(i), x1 = at(i + 1), x2 = at(i + 2);
    const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

int nextPow2Order(int n)
{
    int order = 0;
    while ((1 << order) < n)
        ++order;
    return order;
}

// 順方向の FFT の向き（e^{-j} なら +1）。JUCE の実装によらないよう、測って決める
double forwardSign(juce::dsp::FFT& fft)
{
    const int n = fft.getSize();
    std::vector<float> d((size_t) n * 2, 0.0f);
    for (int i = 0; i < n; ++i)
        d[(size_t) i] = (float) std::cos(twoPi * i / n + 0.5);
    fft.performRealOnlyForwardTransform(d.data());
    const double arg = std::atan2(d[3], d[2]);
    return arg > 0.0 ? 1.0 : -1.0;
}
} // namespace

int HarmonicModel::frameFor(double s, double& alpha) const
{
    const int n = frames();
    if (n < 2)
    {
        alpha = 0.0;
        return 0;
    }
    const double t = s / hop;
    const int f = juce::jlimit(0, n - 2, (int) std::floor(t));
    alpha = juce::jlimit(0.0, 1.0, t - f);
    return f;
}

double HarmonicModel::omegaAt(double s) const
{
    const int n = frames();
    if (n < 2)
        return 0.0;
    const int f = juce::jlimit(0, n - 2, (int) std::floor(s / hop));
    return (phase[(size_t) f + 1] - phase[(size_t) f]) / hop;
}

double HarmonicModel::phaseAt(double s) const
{
    const int n = frames();
    if (n == 0)
        return 0.0;
    if (n < 2)
        return phase[0];
    const int f = juce::jlimit(0, n - 2, (int) std::floor(s / hop));
    return phase[(size_t) f] + (s - f * hop) * (phase[(size_t) f + 1] - phase[(size_t) f]) / hop;
}

// ---- 1 周期の表 ----
HarmonicTableBuilder::HarmonicTableBuilder() : bins((size_t) tableSize / 2)
{
    // 余弦（位相 0、振幅 1）の倍音 1 を逆 FFT し、出てきた大きさで倍率を決める
    std::vector<float> out((size_t) tableSize);
    std::fill(bins.begin(), bins.end(), std::complex<float> {});
    bins[1] = { 1.0f, 0.0f };
    fft.ifft(bins.data(), out.data());
    scale = std::abs(out[0]) > 1e-12f ? 1.0f / out[0] : 1.0f;
    // 向き：位相 0.5 の余弦の 1/4 周期の所は、e^{+j} なら cos(π/2 + 0.5) < 0
    bins[1] = std::polar(1.0f, 0.5f);
    fft.ifft(bins.data(), out.data());
    phaseSign = out[(size_t) tableSize / 4] * scale < 0.0f ? 1.0f : -1.0f;
}

bool HarmonicTableBuilder::build(const HarmonicModel& m, int frame, const Params& p, float* table)
{
    std::array<float, tableSize / 2> amps {}, phases {};
    const int n = partials(m, frame, p, amps.data(), phases.data(), tableSize / 2);
    return buildFrom(amps.data(), phases.data(), n, table);
}

bool HarmonicTableBuilder::buildFrom(const float* amps, const float* phases, int n, float* table)
{
    n = juce::jmin(n, tableSize / 2 - 1);
    if (n < 1)
    {
        std::fill(table, table + tableSize, 0.0f);
        return false;
    }
    std::fill(bins.begin(), bins.end(), std::complex<float> {});
    for (int k = 1; k <= n; ++k)
        bins[(size_t) k] = std::polar(amps[(size_t) k - 1] * scale, phases[(size_t) k - 1] * phaseSign);
    fft.ifft(bins.data(), table);
    return true;
}

int HarmonicTableBuilder::partials(const HarmonicModel& m, int frame, const Params& p, float* amps, float* phases, int maxCount)
{
    const int count = frame >= 0 && frame < m.frames() ? m.count(frame) : 0;
    const float hz = count > 0 ? m.f0[(size_t) frame] : 0.0f;
    const double outHz = hz * p.pitchScale;
    const int limit = outHz > 0.0 ? juce::jmin(p.harmonics, juce::jmin(tableSize / 2 - 1, maxCount), (int) std::floor(p.nyquistHz / outHz - 1e-9)) : 0;
    if (count == 0 || limit < 1)
        return 0;
    const float* amp = m.amp.data() + m.first[(size_t) frame];
    const float* logAmp = m.logAmp.data() + m.first[(size_t) frame];
    const float* rel = m.rel.data() + m.first[(size_t) frame];
    // 倍音 k が読む元の倍音の番号（小数）：idx = k × 高さ ÷ フォルマント。フォルマントを保つ（formant 1）なら、
    // 元の倍音の大きさを周波数で結んだ形（包絡）を、出す倍音の周波数で読む。
    // 高さで包絡の下の倍音の数が変わるので、大きさを √(高さ ÷ フォルマント) 倍してそろえる（PSOLA と同じ考え。D-094）
    const double step = p.pitchScale / p.formant;
    const float gain = (float) std::sqrt(juce::jlimit(0.25, 4.0, step));
    int written = 0;
    for (int k = 1; k <= limit; ++k)
    {
        const double idx = k * step;
        if (idx > count + 0.5)
            break;
        float a;
        if (idx <= 1.0)
            a = amp[0];
        else
        {
            const int i0 = juce::jmin(count, (int) std::floor(idx));
            const double fr = idx - i0;
            if (fr < 1e-9 || i0 >= count)
                a = amp[i0 - 1];
            else
            {
                // 大きさは対数で結ぶ
                const float l0 = logAmp[i0 - 1], l1 = logAmp[i0];
                a = std::exp(l0 + (l1 - l0) * (float) fr);
            }
        }
        const int source = juce::jlimit(1, count, (int) std::lround(idx));
        float theta = rel[source - 1];
        if (p.align)   // 借りる元の倍音の、alignPhase での位相（GRAIN の PERIOD の粒）
            theta = (float) std::fmod((double) theta + (double) source * p.alignPhase, twoPi);
        amps[k - 1] = a * gain;
        phases[k - 1] = theta;
        written = k;
    }
    return written;
}

float HarmonicTableBuilder::read(const float* table, double phase)
{
    double x = phase / twoPi;
    x -= std::floor(x);
    const double t = x * tableSize;
    const int i = (int) t;
    const float f = (float) (t - i);
    const auto at = [&](int k) { return table[k & (tableSize - 1)]; };
    const float xm = at(i - 1), x0 = at(i), x1 = at(i + 1), x2 = at(i + 2);
    const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

// ---- モデルを作る ----
namespace
{
// 倍音の θ を時間の方向にそろえる（2026-12-12 夜の指摘「Resynth がガラガラ」）。
// 再生は隣の刻み（5 ms）の表を時間の上で混ぜるので、倍音 k の θ が隣の刻みで大きく違うと、混ぜた途中で打ち消し合い、
// 5 ms ごとに音量が揺れる。本物の声では 30 番より上の倍音の θ がほぼでたらめで、刻みの真ん中で平均 −2〜−3 dB 落ちていた。
// ±0 では残りがこの分を埋めるので聞こえず、高さを変えると聞こえる。
// 直し：前後 phaseReach 刻みの θ を大きさの重みで円の上で平均し、そろい具合（平均の長さ 0〜1）が低い倍音は大きさを下げる。
// 下げた分と θ を動かした分は、このあと「元の音 − 倍音」で残りに入るので、±0 で元に戻る性質は変わらない。
constexpr int phaseReach = 2;
constexpr int phaseSmoothReach = 4;   // 基本波の位相のずれをならす前後の刻みの数（5 ms × 4 = ±20 ms。±40 ms は悪くなった）
constexpr int f0SmoothReach = 2;      // 積み上げる F0 をならす前後の刻みの数
// そろい具合がこれ以下なら倍音から外す・これ以上ならそのまま。θ がでたらめなら 5 刻みの平均の長さは約 0.4
constexpr double coherenceFloor = 0.3, coherenceFull = 0.6;

void stabilisePhases(HarmonicModel& m)
{
    const int frames = m.frames();
    std::vector<float> newRel(m.rel.size()), newAmp(m.amp.size());
    for (int f = 0; f < frames; ++f)
    {
        const int count = m.count(f);
        for (int k = 0; k < count; ++k)
        {
            double re = 0.0, im = 0.0, total = 0.0;
            for (int g = juce::jmax(0, f - phaseReach); g <= juce::jmin(frames - 1, f + phaseReach); ++g)
            {
                if (m.count(g) <= k)
                    continue;
                const double a = m.amp[(size_t) (m.first[(size_t) g] + k)], th = m.rel[(size_t) (m.first[(size_t) g] + k)];
                re += a * std::cos(th);
                im += a * std::sin(th);
                total += a;
            }
            const size_t at = (size_t) (m.first[(size_t) f] + k);
            const double coherence = total > 0.0 ? std::sqrt(re * re + im * im) / total : 0.0;
            const double keep = juce::jlimit(0.0, 1.0, (coherence - coherenceFloor) / (coherenceFull - coherenceFloor));
            newRel[at] = total > 0.0 ? (float) std::atan2(im, re) : m.rel[at];
            newAmp[at] = (float) (m.amp[at] * keep);
        }
    }
    m.rel = std::move(newRel);
    m.amp = std::move(newAmp);
}
} // namespace

HarmonicModelPtr buildHarmonicModel(const Analysis& a, const juce::AudioBuffer<float>* audio, const std::function<bool()>& shouldStop)
{
    const auto stop = [&] { return shouldStop && shouldStop(); };
    auto m = std::make_shared<HarmonicModel>();
    const double fs = a.sampleRate;
    m->sampleRate = fs;
    m->hop = a.framePeriodSec * fs;
    m->numSamples = a.numSamples;
    const int frames = a.frameCount();
    const float* mono = a.mono.data();
    const int n = (int) a.mono.size();
    m->f0.assign((size_t) frames, 0.0f);
    m->first.assign((size_t) frames + 1, 0);
    m->phase.assign((size_t) frames, 0.0);
    std::vector<double> fundamental((size_t) frames, 0.0);   // 刻みの中心で測った基本波の位相
    std::map<int, std::unique_ptr<juce::dsp::FFT>> ffts;
    std::map<int, double> signs;
    std::vector<float> data;

    for (int f = 0; f < frames; ++f)
    {
        if ((f & 63) == 0 && stop())
            return nullptr;
        m->first[(size_t) f] = (int) m->amp.size();
        const float hz = a.f0[(size_t) f];
        if (hz < 40.0f)
            continue;
        const double period = fs / hz;
        const int count = juce::jmin(HarmonicModel::maxHarmonics, (int) std::floor(0.5 * period - 1e-9));
        if (count < 1)
            continue;
        // windowPeriods 周期を、1 周期が M（2 のべき乗）点になるよう読み直す。倍音 k は windowPeriods × k 番目の点
        const int order = nextPow2Order(juce::jmax(64, (int) std::ceil(period))) + windowOrder;
        auto& fft = ffts[order];
        if (fft == nullptr)
        {
            fft = std::make_unique<juce::dsp::FFT>(order);
            signs[order] = forwardSign(*fft);
        }
        const int size = 1 << order;
        data.assign((size_t) size * 2, 0.0f);
        const double centre = f * m->hop, start = centre - 0.5 * windowPeriods * period, step = windowPeriods * period / size;
        for (int j = 0; j < size; ++j)
        {
            const float w = 0.5f - 0.5f * (float) std::cos(twoPi * j / size);
            data[(size_t) j] = w * hermite(mono, n, start + j * step);
        }
        fft->performRealOnlyForwardTransform(data.data());
        const double sign = signs[order];
        m->f0[(size_t) f] = hz;
        double phi1 = 0.0;
        for (int k = 1; k <= count; ++k)
        {
            const float re = data[(size_t) (2 * windowPeriods * k)], im = data[(size_t) (2 * windowPeriods * k + 1)];
            const float amp = 4.0f * std::sqrt(re * re + im * im) / (float) size;   // ハン窓の和は size / 2
            // 窓の頭は中心のちょうど整数周期前なので、倍音の位相は中心と同じ
            const double phi = sign * std::atan2((double) im, (double) re);
            if (k == 1)
                phi1 = phi;
            m->amp.push_back(amp);
            m->rel.push_back((float) wrapPi(phi - k * phi1));
        }
        fundamental[(size_t) f] = phi1;
    }
    m->first[(size_t) frames] = (int) m->amp.size();

    // 基本波の位相 Φ（2026-12-13。ユーザーの指摘「Resynth がまだガラガラ」）。
    // 前は刻みごとに測った基本波の位相をそのまま Φ にしていた。声の基本波は弱く、測った値が刻みごとにぶれる（vaiueo2d.wav で
    // F0 からの予測との差が 1 割の刻みで 0.3 ラジアン超え＝その 5 ms だけ約 120 セント跳ねるのと同じ）。±0 では残りが埋めるが、
    // 高さを変えると周期ごとに高さが跳ねてガラガラになる。倍音の θ（= 倍音の位相 − k × 基本波の位相）も k 倍ぶれていた。
    // 直し：Φ = F0 を積み上げた位相 ＋ 測った位相とのずれを前後 phaseSmoothReach 刻みで（基本波の大きさの重みで）ならしたもの。
    // θ はこの Φ を基準に測り直す。残りはこのあと同じ式で作るので、±0 で元に戻る性質は変わらない
    {
        std::vector<double> integral((size_t) frames, 0.0), offset((size_t) frames, 0.0), weight((size_t) frames, 0.0);
        // 積み上げる F0 も、有声の刻みどうしで前後 f0SmoothReach 刻みの平均にならす（F0 の推定も刻みごとにぶれるため）
        std::vector<float> smoothHz((size_t) frames, 0.0f);
        for (int f = 0; f < frames; ++f)
        {
            if (m->f0[(size_t) f] <= 0.0f)
                continue;
            double sum = 0.0;
            int n = 0;
            for (int g = juce::jmax(0, f - f0SmoothReach); g <= juce::jmin(frames - 1, f + f0SmoothReach); ++g)
                if (m->f0[(size_t) g] > 0.0f)
                {
                    sum += m->f0[(size_t) g];
                    ++n;
                }
            smoothHz[(size_t) f] = (float) (sum / n);
        }
        double lastHz = 150.0, previous = 0.0;
        bool have = false;
        for (int f = 0; f < frames; ++f)
        {
            const float hz = smoothHz[(size_t) f];
            if (f > 0)
            {
                const float prevHz = smoothHz[(size_t) f - 1];
                const double meanHz = hz > 0.0f && prevHz > 0.0f ? 0.5 * (hz + prevHz) : (hz > 0.0f ? hz : (prevHz > 0.0f ? prevHz : lastHz));
                integral[(size_t) f] = integral[(size_t) f - 1] + twoPi * meanHz * m->hop / fs;
            }
            if (hz > 0.0f)
                lastHz = hz;
            if (hz > 0.0f && m->count(f) > 0)
            {
                double o = fundamental[(size_t) f] - integral[(size_t) f];
                if (have)
                    o = previous + wrapPi(o - previous);   // つなぐ（2π の飛びを直す）
                previous = o;
                have = true;
                offset[(size_t) f] = o;
                weight[(size_t) f] = (double) m->amp[(size_t) m->first[(size_t) f]] + 1e-9;   // 基本波の大きさ
            }
        }
        double held = 0.0;
        for (int f = 0; f < frames; ++f)
        {
            if (weight[(size_t) f] > 0.0)
            {
                double sum = 0.0, total = 0.0;
                for (int g = juce::jmax(0, f - phaseSmoothReach); g <= juce::jmin(frames - 1, f + phaseSmoothReach); ++g)
                {
                    const double w = weight[(size_t) g] * (double) (phaseSmoothReach + 1 - std::abs(g - f));   // 三角の窓
                    sum += w * offset[(size_t) g];
                    total += w;
                }
                held = sum / total;
            }
            m->phase[(size_t) f] = integral[(size_t) f] + held;   // 無声の刻みは直前のずれのまま
            // θ を新しい Φ に対して測り直す：(倍音の位相 − k × 測った基本波の位相) + k × (測った基本波の位相 − Φ)
            const double shift = fundamental[(size_t) f] - m->phase[(size_t) f];
            for (int k = 0; k < m->count(f); ++k)
            {
                auto& rel = m->rel[(size_t) (m->first[(size_t) f] + k)];
                rel = (float) wrapPi((double) rel + (k + 1) * shift);
            }
        }
    }
    stabilisePhases(*m);
    m->logAmp.resize(m->amp.size());
    for (size_t i = 0; i < m->amp.size(); ++i)
        m->logAmp[i] = std::log(m->amp[i] + 1e-9f);
    if (stop())
        return nullptr;

    // 残り：元の音 − 倍音（ボイスと同じ式で倍音を作る）
    const int channels = audio != nullptr ? juce::jmax(1, audio->getNumChannels()) : 1;
    const int length = audio != nullptr ? audio->getNumSamples() : n;
    m->residual.setSize(channels, length);
    for (int c = 0; c < channels; ++c)
    {
        if (audio != nullptr)
            m->residual.copyFrom(c, 0, *audio, juce::jmin(c, audio->getNumChannels() - 1), 0, length);
        else
            m->residual.copyFrom(c, 0, mono, length);
    }
    HarmonicTableBuilder builder;
    HarmonicTableBuilder::Params params;
    params.nyquistHz = 0.5 * fs;
    std::vector<float> tableA((size_t) HarmonicTableBuilder::tableSize), tableB((size_t) HarmonicTableBuilder::tableSize);
    bool voicedA = false, voicedB = false;
    int built = -10;
    for (int i = 0; i < length; ++i)
    {
        double alpha = 0.0;
        const int f = m->frameFor(i, alpha);
        if (f != built)
        {
            if ((f & 63) == 0 && stop())
                return nullptr;
            if (f == built + 1)
            {
                std::swap(tableA, tableB);
                voicedA = voicedB;
            }
            else
                voicedA = builder.build(*m, f, params, tableA.data());
            voicedB = builder.build(*m, f + 1, params, tableB.data());
            built = f;
        }
        if (! voicedA && ! voicedB)
            continue;
        const double psi = m->phaseAt(i);
        const float h = (1.0f - (float) alpha) * HarmonicTableBuilder::read(tableA.data(), psi)
                        + (float) alpha * HarmonicTableBuilder::read(tableB.data(), psi);
        for (int c = 0; c < channels; ++c)
            m->residual.setSample(c, i, m->residual.getSample(c, i) - h);
    }
    return m;
}
} // namespace madizer
