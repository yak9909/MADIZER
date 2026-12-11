#include "core/Slicing.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
namespace
{
// 始まりの並びから、隣どうしがつながった範囲を作る（最後は素材の終わりまで）
std::vector<SliceRange> fromStarts(std::vector<int> starts, int n, int maxSlices)
{
    starts.push_back(0);
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    std::erase_if(starts, [n](int s) { return s < 0 || s >= n; });
    if ((int) starts.size() > maxSlices)
        starts.resize((size_t) maxSlices);
    std::vector<SliceRange> out;
    for (size_t i = 0; i < starts.size(); ++i)
        out.push_back({ starts[i], i + 1 < starts.size() ? starts[i + 1] : n });
    return out;
}

int pick(float sensitivity, int choices)
{
    return juce::jlimit(0, choices - 1, juce::roundToInt(juce::jlimit(0.0f, 1.0f, sensitivity) * (float) (choices - 1)));
}

std::vector<SliceRange> transients(const Analysis& a, float sensitivity, int maxSlices)
{
    const int n = a.numSamples;
    const int minLength = (int) (0.05 * a.sampleRate), early = (int) (0.005 * a.sampleRate);
    std::vector<Onset> strong;
    for (const auto& o : a.onsets)
        if (o.strength >= 1.0f - sensitivity)
            strong.push_back(o);
    // 強い順に、ほかの区切りから 50 ms 以上離れたものだけ取る
    std::sort(strong.begin(), strong.end(), [](const Onset& l, const Onset& r) { return l.strength > r.strength; });
    std::vector<int> starts;
    for (const auto& o : strong)
    {
        const int s = juce::jmax(0, o.sample - early);
        const bool near = s < minLength || n - s < minLength
                          || std::any_of(starts.begin(), starts.end(), [&](int t) { return std::abs(t - s) < minLength; });
        if (! near)
            starts.push_back(s);
        if ((int) starts.size() >= maxSlices - 1)
            break;
    }
    return fromStarts(starts, n, maxSlices);
}

std::vector<SliceRange> evenly(int n, double length, int maxSlices)
{
    std::vector<int> starts;
    for (double s = length; s < n && (int) starts.size() < maxSlices - 1; s += length)
        starts.push_back((int) std::lround(s));
    return fromStarts(starts, n, maxSlices);
}

std::vector<SliceRange> silences(const Analysis& a, float sensitivity, int maxSlices)
{
    const int frames = a.frameCount();
    if (frames == 0)
        return { { 0, a.numSamples } };
    const float peak = *std::max_element(a.loudnessDb.begin(), a.loudnessDb.end());
    const float threshold = peak + (-60.0f + 30.0f * juce::jlimit(0.0f, 1.0f, sensitivity));
    const int minGap = juce::jmax(1, (int) std::lround(0.05 / a.framePeriodSec));
    const double hop = a.sampleRate * a.framePeriodSec;
    const auto sampleOf = [&](int frame) { return juce::jlimit(0, a.numSamples, (int) std::lround((frame - 0.5) * hop)); };

    std::vector<SliceRange> out;
    int f = 0;
    while (f < frames && (int) out.size() < maxSlices)
    {
        while (f < frames && a.loudnessDb[(size_t) f] < threshold)
            ++f;
        if (f >= frames)
            break;
        const int first = f;
        int quiet = 0, last = f;
        for (; f < frames; ++f)
        {
            if (a.loudnessDb[(size_t) f] < threshold)
            {
                if (++quiet >= minGap)
                    break;
            }
            else
            {
                quiet = 0;
                last = f;
            }
        }
        const int start = sampleOf(first), end = sampleOf(last + 1);
        if (end > start)
            out.push_back({ start, end });
    }
    if (out.empty())
        out.push_back({ 0, a.numSamples });
    return out;
}

std::vector<SliceRange> pitches(const Analysis& a, float sensitivity, int maxSlices)
{
    const int frames = a.frameCount();
    const double tolerance = (100.0 - 75.0 * juce::jlimit(0.0f, 1.0f, sensitivity)) / 100.0;   // 半音
    const int hold = juce::jmax(1, (int) std::lround(0.03 / a.framePeriodSec));
    const int minGap = juce::jmax(1, (int) std::lround(0.05 / a.framePeriodSec));
    const double hop = a.sampleRate * a.framePeriodSec;
    std::vector<int> starts;
    std::vector<double> segment;   // 今のスライスの有声の刻みの高さ（半音）
    int away = 0, unvoiced = 0;
    for (int f = 0; f < frames && (int) starts.size() < maxSlices - 1; ++f)
    {
        const float hz = a.f0[(size_t) f];
        if (hz <= 0.0f)
        {
            if (++unvoiced == minGap && ! segment.empty())
            {
                segment.clear();   // 無声が続いた：次の有声から新しいスライス
                away = 0;
            }
            continue;
        }
        const double note = 12.0 * std::log2(hz / 440.0);
        if (segment.empty())
        {
            if (unvoiced >= minGap && f > 0)
                starts.push_back((int) std::lround(f * hop));
            unvoiced = 0;
            segment.push_back(note);
            continue;
        }
        unvoiced = 0;
        auto sorted = segment;
        std::nth_element(sorted.begin(), sorted.begin() + (long) sorted.size() / 2, sorted.end());
        if (std::abs(note - sorted[sorted.size() / 2]) > tolerance)
        {
            if (++away >= hold)
            {
                const int at = f - hold + 1;
                starts.push_back((int) std::lround(at * hop));
                segment.assign(1, note);
                away = 0;
            }
            continue;
        }
        away = 0;
        segment.push_back(note);
    }
    return fromStarts(starts, a.numSamples, maxSlices);
}
} // namespace

std::vector<SliceRange> makeSlices(const Analysis& a, SliceMethod method, float sensitivity, double bpm, int maxSlices)
{
    const int n = a.numSamples;
    maxSlices = juce::jmax(1, maxSlices);
    if (n <= 0)
        return {};
    switch (method)
    {
        case SliceMethod::transient: return transients(a, sensitivity, maxSlices);
        case SliceMethod::beat:
        {
            const double beat = 60.0 / (bpm > 0.0 ? bpm : 120.0) * a.sampleRate;
            return evenly(n, beat / (double) (1 << pick(sensitivity, 4)), maxSlices);   // 1/4・1/8・1/16・1/32
        }
        case SliceMethod::equal: return evenly(n, (double) n / (double) (2 << pick(sensitivity, 5)), maxSlices);   // 2〜32 等分
        case SliceMethod::silence: return silences(a, sensitivity, maxSlices);
        case SliceMethod::pitch: return pitches(a, sensitivity, maxSlices);
        case SliceMethod::none:
        case SliceMethod::manual: break;
    }
    return { { 0, n } };
}
} // namespace madizer
