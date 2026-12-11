#include "core/Wavetable.h"

#include <algorithm>

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <complex>

namespace madizer
{
namespace
{
constexpr int N = Wavetable::frameSize;

// 1 周期の波形から、段ごとに倍音を減らした版を作って足す（直流は消す。最大値を 1 にそろえる）
void addFrame(Wavetable& table, const std::vector<float>& cycle)
{
    juce::dsp::FFT fft(11);   // 2048
    std::vector<float> spectrum((size_t) N * 2, 0.0f);
    std::copy(cycle.begin(), cycle.end(), spectrum.begin());
    fft.performRealOnlyForwardTransform(spectrum.data());
    auto* bins = reinterpret_cast<std::complex<float>*>(spectrum.data());
    bins[0] = 0.0f;   // 直流

    std::vector<float> levelData((size_t) Wavetable::levels * N);
    float peak = 0.0f;
    for (int level = 0; level < Wavetable::levels; ++level)
    {
        const int keep = (N / 2) >> level;   // この段で残す倍音の数
        std::vector<float> work((size_t) N * 2, 0.0f);
        auto* w = reinterpret_cast<std::complex<float>*>(work.data());
        for (int k = 1; k < keep && k < N / 2; ++k)
        {
            w[k] = bins[k];
            w[N - k] = bins[N - k];
        }
        fft.performRealOnlyInverseTransform(work.data());
        for (int i = 0; i < N; ++i)
        {
            levelData[(size_t) (level * N + i)] = work[(size_t) i];
            if (level == 0)
                peak = juce::jmax(peak, std::abs(work[(size_t) i]));
        }
    }
    const float gain = peak > 1e-9f ? 1.0f / peak : 0.0f;
    for (auto& v : levelData)
        v *= gain;
    table.data.insert(table.data.end(), levelData.begin(), levelData.end());
    ++table.frames;
}
} // namespace

int Wavetable::levelFor(double frequency, double sampleRate)
{
    // 鳴らす高さで、ナイキスト周波数を越えない段を選ぶ
    const double allowed = juce::jmax(1.0, 0.5 * sampleRate / juce::jmax(1.0, frequency));
    return juce::jlimit(0, levels - 1, (int) std::ceil(std::log2(1024.0 / allowed)));
}

float Wavetable::read(double framePosition, double phase, double frequency, double sampleRate) const
{
    return readLevel(framePosition, phase, levelFor(frequency, sampleRate));
}

float Wavetable::readLevel(double framePosition, double phase, int level) const
{
    if (frames <= 0)
        return 0.0f;
    const double f = juce::jlimit(0.0, 1.0, framePosition) * (frames - 1);
    const int f0 = (int) std::floor(f), f1 = juce::jmin(frames - 1, f0 + 1);
    const float mix = (float) (f - f0);
    const double p = (phase - std::floor(phase)) * N;
    const int i0 = (int) p, i1 = (i0 + 1) % N;
    const float t = (float) (p - i0);
    const auto at = [&](int frame, int index) { return data[(size_t) ((frame * levels + level) * N + index)]; };
    const float a = at(f0, i0) + (at(f0, i1) - at(f0, i0)) * t;
    const float b = at(f1, i0) + (at(f1, i1) - at(f1, i0)) * t;
    return a + (b - a) * mix;
}

WavetablePtr makeBuiltInWavetable(BuiltInWave wave)
{
    std::vector<float> cycle((size_t) N);
    for (int i = 0; i < N; ++i)
    {
        const double x = (double) i / N;
        double v = 0.0;
        switch (wave)
        {
            case BuiltInWave::sine: v = std::sin(2.0 * juce::MathConstants<double>::pi * x); break;
            case BuiltInWave::saw: v = 2.0 * x - 1.0; break;
            case BuiltInWave::square: v = x < 0.5 ? 1.0 : -1.0; break;
            case BuiltInWave::triangle: v = x < 0.5 ? 4.0 * x - 1.0 : 3.0 - 4.0 * x; break;
            case BuiltInWave::pulse: v = x < 0.25 ? 1.0 : -1.0; break;
        }
        cycle[(size_t) i] = (float) v;
    }
    auto table = std::make_shared<Wavetable>();
    addFrame(*table, cycle);
    return table;
}

double Wavetable::positionForSample(double sample) const
{
    const int n = (int) frameSources.size();
    if (n <= 1)
        return 0.0;
    if (sample <= frameSources.front())
        return 0.0;
    if (sample >= frameSources.back())
        return 1.0;
    const auto it = std::upper_bound(frameSources.begin(), frameSources.end(), sample);
    const int k = (int) (it - frameSources.begin()) - 1;
    const double a = frameSources[(size_t) k], b = frameSources[(size_t) k + 1];
    const double t = b > a ? (sample - a) / (b - a) : 0.0;
    return ((double) k + t) / (double) (n - 1);
}

WavetablePtr makeWavetableFromAnalysis(const Analysis& a, int maxFrames)
{
    // 使える周期：隣り合う周期の位置の間が、その位置の F0 の周期と 20% 以内で合うもの
    std::vector<std::pair<int, int>> cycles;
    for (size_t i = 0; i + 1 < a.pitchMarks.size(); ++i)
    {
        const int from = a.pitchMarks[i], to = a.pitchMarks[i + 1];
        const float hz = a.f0At(from);
        if (hz <= 0.0f)
            continue;
        const double period = a.sampleRate / hz;
        if (std::abs((to - from) - period) <= 0.2 * period)
            cycles.push_back({ from, to });
    }
    if (cycles.empty())
        return nullptr;
    auto table = std::make_shared<Wavetable>();
    const int count = juce::jmin(maxFrames, (int) cycles.size());
    std::vector<float> cycle((size_t) N);
    for (int k = 0; k < count; ++k)
    {
        const auto [from, to] = cycles[(size_t) ((long long) k * (long long) cycles.size() / count)];
        for (int i = 0; i < N; ++i)
        {
            const double pos = from + (double) i / N * (to - from);
            const int j = (int) pos;
            const float t = (float) (pos - j);
            const float v0 = a.mono[(size_t) j], v1 = a.mono[(size_t) juce::jmin(a.numSamples - 1, j + 1)];
            cycle[(size_t) i] = v0 + (v1 - v0) * t;
        }
        addFrame(*table, cycle);
        table->frameSources.push_back((double) from);
    }
    return table;
}
} // namespace madizer
