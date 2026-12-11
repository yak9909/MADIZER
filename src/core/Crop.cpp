#include "core/Crop.h"

#include <cmath>

namespace madizer
{
namespace
{
// 全チャンネルの平均（0 をまたぐ所はこれで見る）
float mixed(const juce::AudioBuffer<float>& audio, juce::int64 i)
{
    float sum = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        sum += audio.getSample(c, (int) i);
    return sum;
}

float loudest(const juce::AudioBuffer<float>& audio, juce::int64 i)
{
    float m = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        m = juce::jmax(m, std::abs(audio.getSample(c, (int) i)));
    return m;
}
} // namespace

std::vector<float> peaksOf(const juce::AudioBuffer<float>& audio, juce::int64 from, juce::int64 to, int bins)
{
    const juce::int64 total = audio.getNumSamples();
    from = juce::jlimit<juce::int64>(0, total, from);
    to = juce::jlimit<juce::int64>(from, total, to);
    if (bins <= 0 || to <= from)
        return {};
    std::vector<float> peaks((size_t) bins, 0.0f);
    const auto length = to - from;
    for (int b = 0; b < bins; ++b)
    {
        const auto a = from + length * b / bins;
        const auto e = juce::jmin(to, juce::jmax(a + 1, from + length * (b + 1) / bins));
        float m = 0.0f;
        for (int c = 0; c < audio.getNumChannels(); ++c)
            m = juce::jmax(m, audio.getMagnitude(c, (int) a, (int) (e - a)));
        peaks[(size_t) b] = juce::jlimit(0.0f, 1.0f, m);
    }
    return peaks;
}

juce::int64 nearestZeroCrossing(const juce::AudioBuffer<float>& audio, juce::int64 pos, juce::int64 radius)
{
    const juce::int64 total = audio.getNumSamples();
    const auto crosses = [&](juce::int64 i) {
        if (i <= 0 || i >= total)
            return false;
        const float a = mixed(audio, i - 1), b = mixed(audio, i);
        return (a < 0.0f && b >= 0.0f) || (a > 0.0f && b <= 0.0f);
    };
    for (juce::int64 d = 0; d <= radius; ++d)
    {
        if (crosses(pos - d))
            return pos - d;
        if (crosses(pos + d))
            return pos + d;
    }
    return pos;
}

juce::Range<juce::int64> trimSilence(const juce::AudioBuffer<float>& audio, juce::Range<juce::int64> range,
                                     float thresholdDb)
{
    const juce::int64 total = audio.getNumSamples();
    float peak = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        peak = juce::jmax(peak, audio.getMagnitude(c, 0, (int) total));
    const float threshold = peak * juce::Decibels::decibelsToGain(thresholdDb);
    auto start = juce::jlimit<juce::int64>(0, total, range.getStart());
    auto end = juce::jlimit<juce::int64>(start, total, range.getEnd());
    while (start < end && loudest(audio, start) < threshold)
        ++start;
    while (end > start && loudest(audio, end - 1) < threshold)
        --end;
    if (peak <= 0.0f || end <= start)
        return range;
    return { start, end };
}
} // namespace madizer
