#pragma once

// 解析のテストに使う、作った音
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace testsignals
{
// 帯域を制限したのこぎり波（倍音を足して作る。折り返しがない）。vibratoCents で高さを揺らす
inline std::vector<float> sawtooth(double hz, double seconds, double fs, double vibratoCents = 0.0, double vibratoHz = 5.0,
                                   float level = 0.5f)
{
    const int n = (int) (seconds * fs);
    std::vector<float> out((size_t) n);
    double phase = 0.0;
    const double twoPi = 6.283185307179586;
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / fs;
        const double f = hz * std::pow(2.0, vibratoCents / 1200.0 * std::sin(twoPi * vibratoHz * t));
        phase += f / fs;
        phase -= std::floor(phase);
        double v = 0.0;
        for (int k = 1; k * f < fs * 0.45; ++k)
            v += std::sin(twoPi * k * phase) / k;
        out[(size_t) i] = (float) (level * 0.6 * v);
    }
    return out;
}

// 帯域いっぱいのノイズ（決まった種で作る）
inline std::vector<float> noise(double seconds, double fs, float level = 0.3f, unsigned seed = 1)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::vector<float> out((size_t) (seconds * fs));
    for (auto& v : out)
        v = level * dist(rng);
    return out;
}

inline std::vector<float> silence(double seconds, double fs)
{
    return std::vector<float>((size_t) (seconds * fs), 0.0f);
}

inline std::vector<float> join(std::initializer_list<std::vector<float>> parts)
{
    std::vector<float> out;
    for (auto& p : parts)
        out.insert(out.end(), p.begin(), p.end());
    return out;
}

// 有声の刻みの F0 の中央値（0 は除く）。有声がなければ 0
inline double voicedMedian(std::vector<float> f0)
{
    std::vector<float> v;
    for (auto x : f0)
        if (x > 0.0f)
            v.push_back(x);
    if (v.empty())
        return 0.0;
    std::nth_element(v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}

inline double voicedRatio(const std::vector<float>& f0)
{
    if (f0.empty())
        return 0.0;
    int voiced = 0;
    for (auto x : f0)
        voiced += x > 0.0f ? 1 : 0;
    return (double) voiced / (double) f0.size();
}
} // namespace testsignals
