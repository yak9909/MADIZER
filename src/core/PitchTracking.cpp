#include "core/PitchTracking.h"

#include "world/harvest.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace madizer
{
int pitchFrameCount(int n, double fs, double framePeriodSec)
{
    // Harvest の GetSamplesForHarvest と同じ式
    return (int) (1000.0 * n / fs / (framePeriodSec * 1000.0)) + 1;
}

namespace
{
constexpr double chunkSec = 2.0, marginSec = 0.1;

std::vector<float> harvest(const float* x, int n, double fs, double framePeriodSec, double f0Floor, double f0Ceil,
                           const std::function<bool()>& shouldStop)
{
    const int frames = pitchFrameCount(n, fs, framePeriodSec);
    std::vector<float> out((size_t) frames, 0.0f);
    HarvestOption option;
    InitializeHarvestOption(&option);
    option.f0_floor = f0Floor;
    option.f0_ceil = f0Ceil;
    option.frame_period = framePeriodSec * 1000.0;
    const double hop = fs * framePeriodSec;   // 1 刻みのサンプル数（44.1 kHz では 220.5 と端数が出る）
    const int framesPerChunk = juce::jmax(1, (int) std::lround(chunkSec / framePeriodSec));
    const int margin = (int) std::lround(marginSec * fs);
    std::vector<double> in, positions, f0;

    // 区切り [first, last) の刻みを、前後に余白をつけた音で求め、余白の所は捨てる
    for (int first = 0; first < frames; first += framesPerChunk)
    {
        if (shouldStop && shouldStop())
            return {};
        const int last = juce::jmin(frames, first + framesPerChunk);
        const int from = juce::jmax(0, (int) std::floor(first * hop) - margin);
        const int to = juce::jmin(n, (int) std::ceil((last - 1) * hop) + margin + 1);
        in.assign(x + from, x + to);
        const int count = pitchFrameCount(to - from, fs, framePeriodSec);
        positions.assign((size_t) count, 0.0);
        f0.assign((size_t) count, 0.0);
        Harvest(in.data(), to - from, juce::roundToInt(fs), &option, positions.data(), f0.data());
        for (int i = first; i < last; ++i)
        {
            // 区切りの中の刻みの番号（区切りの始まりは刻みの境目に合うとは限らないので、一番近い刻み）
            const int k = juce::jlimit(0, count - 1, (int) std::lround((i * hop - from) / hop));
            out[(size_t) i] = (float) f0[(size_t) k];
        }
    }
    return out;
}

// YIN（de Cheveigné・Kawahara 2002）。差分関数は相関を FFT で求めて速くする
std::vector<float> yin(const float* x, int n, double fs, double framePeriodSec, double f0Floor, double f0Ceil,
                       const std::function<bool()>& shouldStop)
{
    const int frames = pitchFrameCount(n, fs, framePeriodSec);
    std::vector<float> out((size_t) frames, 0.0f);
    const int tauMin = juce::jmax(2, (int) std::floor(fs / f0Ceil));
    const int tauMax = (int) std::ceil(fs / f0Floor);
    const int window = tauMax;                       // 足し合わせる長さ（一番低い周期 1 つぶん）
    const int span = window + tauMax + 1;            // 1 つの刻みで読む長さ
    if (n < span)
        return out;

    int order = 1;
    while ((1 << order) < span + window)
        ++order;
    const int size = 1 << order;
    juce::dsp::FFT fft(order);
    std::vector<float> a((size_t) size * 2), b((size_t) size * 2);
    std::vector<double> prefix((size_t) n + 1, 0.0);   // 2 乗の累積（ずらした窓のエネルギー）
    for (int i = 0; i < n; ++i)
        prefix[(size_t) i + 1] = prefix[(size_t) i] + (double) x[i] * x[i];
    std::vector<double> d((size_t) tauMax + 2), cmnd((size_t) tauMax + 2);
    const double threshold = 0.15;

    const int framesPerCheck = juce::jmax(1, (int) std::lround(chunkSec / framePeriodSec));
    for (int f = 0; f < frames; ++f)
    {
        if (f % framesPerCheck == 0 && shouldStop && shouldStop())
            return {};
        const int centre = (int) std::lround(f * framePeriodSec * fs);
        const int start = juce::jlimit(0, n - span, centre - span / 2);
        const double e1 = prefix[(size_t) (start + window)] - prefix[(size_t) start];
        if (e1 < 1e-8 * window)
            continue;   // ほぼ無音

        std::fill(a.begin(), a.end(), 0.0f);
        std::fill(b.begin(), b.end(), 0.0f);
        std::copy(x + start, x + start + window, a.begin());
        std::copy(x + start, x + start + span, b.begin());
        fft.performRealOnlyForwardTransform(a.data());
        fft.performRealOnlyForwardTransform(b.data());
        auto* ca = reinterpret_cast<std::complex<float>*>(a.data());
        auto* cb = reinterpret_cast<std::complex<float>*>(b.data());
        for (int k = 0; k < size; ++k)
            cb[k] = std::conj(ca[k]) * cb[k];   // r(τ) = Σ a[j]·b[j+τ]
        fft.performRealOnlyInverseTransform(b.data());

        double running = 0.0;
        cmnd[0] = 1.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            const double e2 = prefix[(size_t) (start + tau + window)] - prefix[(size_t) (start + tau)];
            d[(size_t) tau] = juce::jmax(0.0, e1 + e2 - 2.0 * (double) b[(size_t) tau]);
            running += d[(size_t) tau];
            cmnd[(size_t) tau] = running > 0.0 ? d[(size_t) tau] * tau / running : 1.0;
        }

        int best = -1;
        for (int tau = tauMin; tau <= tauMax; ++tau)
            if (cmnd[(size_t) tau] < threshold)
            {
                while (tau + 1 <= tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                    ++tau;
                best = tau;
                break;
            }
        if (best < 0)
            continue;   // 周期が見つからない：無声

        double refined = best;
        if (best > 1 && best < tauMax)
        {
            const double l = cmnd[(size_t) best - 1], c = cmnd[(size_t) best], r = cmnd[(size_t) best + 1];
            const double denom = l - 2.0 * c + r;
            if (std::abs(denom) > 1e-12)
                refined += juce::jlimit(-0.5, 0.5, 0.5 * (l - r) / denom);
        }
        const double hz = fs / refined;
        if (hz >= f0Floor && hz <= f0Ceil)
            out[(size_t) f] = (float) hz;
    }
    return out;
}
} // namespace

void fillMissedVoicing(std::vector<float>& harvest, const std::vector<float>& yin, int minRun)
{
    const int frames = (int) juce::jmin(harvest.size(), yin.size());
    for (int f = 0; f < frames;)
    {
        // Harvest が無声で YIN が有声の続き [f, end)
        if (harvest[(size_t) f] > 0.0f || yin[(size_t) f] <= 0.0f)
        {
            ++f;
            continue;
        }
        int end = f;
        while (end < frames && harvest[(size_t) end] <= 0.0f && yin[(size_t) end] > 0.0f)
            ++end;
        if (end - f >= minRun)
            for (int k = f; k < end; ++k)
                harvest[(size_t) k] = yin[(size_t) k];
        f = end;
    }
}

std::vector<float> trackPitch(PitchMethod method, const float* x, int n, double fs, double framePeriodSec, double f0Floor,
                              double f0Ceil, const std::function<bool()>& shouldStop)
{
    // 低い周期の 2 つぶんより短いと、どちらの方式も求められない（Harvest は短すぎると中で範囲の外を読む）
    if (n < (int) std::ceil(2.0 * fs / f0Floor) + 1)
        return std::vector<float>((size_t) pitchFrameCount(juce::jmax(0, n), fs, framePeriodSec), 0.0f);
    if (method == PitchMethod::yin)
        return yin(x, n, fs, framePeriodSec, f0Floor, f0Ceil, shouldStop);
    auto out = harvest(x, n, fs, framePeriodSec, f0Floor, f0Ceil, shouldStop);
    if (out.empty())
        return out;   // 止めた
    const auto backup = yin(x, n, fs, framePeriodSec, f0Floor, f0Ceil, shouldStop);
    if (backup.empty())
        return {};
    // 続きの最短は 20 ms（5 ms の刻みで 4 つ）
    fillMissedVoicing(out, backup, juce::jmax(2, (int) std::ceil(0.02 / framePeriodSec - 1e-9)));
    return out;
}
} // namespace madizer
