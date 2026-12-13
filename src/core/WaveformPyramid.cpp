#include "core/WaveformPyramid.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
WaveformPyramid::WaveformPyramid(MaterialPtr m) : material(std::move(m))
{
    if (material == nullptr)
        return;
    const auto& audio = material->audio;
    length = audio.getNumSamples();
    const int blocks = (length + blockSize - 1) / blockSize;
    blockMin.assign((size_t) blocks, 0.0f);
    blockMax.assign((size_t) blocks, 0.0f);
    for (int b = 0; b < blocks; ++b)
    {
        rawRange(b * blockSize, std::min(length, (b + 1) * blockSize), blockMin[(size_t) b], blockMax[(size_t) b]);
        peakAbs = std::max(peakAbs, std::max(-blockMin[(size_t) b], blockMax[(size_t) b]));
    }
}

void WaveformPyramid::rawRange(int from, int to, float& lo, float& hi) const
{
    lo = 1.0e9f;
    hi = -1.0e9f;
    const auto& audio = material->audio;
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        const float* d = audio.getReadPointer(c);
        for (int i = std::max(0, from); i < std::min(length, to); ++i)
        {
            lo = std::min(lo, d[i]);
            hi = std::max(hi, d[i]);
        }
    }
    if (lo > hi)
        lo = hi = 0.0f;
}

void WaveformPyramid::query(double from, double to, int columns, float* mins, float* maxs) const
{
    if (columns <= 0)
        return;
    const double step = (to - from) / columns;
    for (int k = 0; k < columns; ++k)
    {
        const double a = from + k * step, b = a + step;
        int i0 = (int) std::floor(a), i1 = (int) std::ceil(b);
        if (i1 <= i0)
            i1 = i0 + 1;
        if (material == nullptr || i1 <= 0 || i0 >= length)
        {
            mins[k] = maxs[k] = 0.0f;
            continue;
        }
        if (i1 - i0 >= 2 * blockSize)
        {
            // 表を使う：両端の半端はそのまま読み、間のブロックは表から
            const int b0 = (std::max(0, i0) + blockSize - 1) / blockSize, b1 = std::min(length, i1) / blockSize;
            float lo = 1.0e9f, hi = -1.0e9f;
            for (int blk = b0; blk < b1; ++blk)
            {
                lo = std::min(lo, blockMin[(size_t) blk]);
                hi = std::max(hi, blockMax[(size_t) blk]);
            }
            float l2, h2;
            rawRange(i0, b0 * blockSize, l2, h2);
            if (b0 * blockSize > i0)
                lo = std::min(lo, l2), hi = std::max(hi, h2);
            rawRange(b1 * blockSize, i1, l2, h2);
            if (i1 > b1 * blockSize)
                lo = std::min(lo, l2), hi = std::max(hi, h2);
            mins[k] = lo > hi ? 0.0f : lo;
            maxs[k] = lo > hi ? 0.0f : hi;
        }
        else
            rawRange(i0, i1, mins[k], maxs[k]);
    }
}

float WaveformPyramid::valueAt(double s) const
{
    if (material == nullptr || length == 0)
        return 0.0f;
    const auto& audio = material->audio;
    const int i = (int) std::floor(s);
    const float t = (float) (s - i);
    float sum = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        const float* d = audio.getReadPointer(c);
        const auto at = [d, this](int k) { return k >= 0 && k < length ? d[k] : 0.0f; };
        const float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        sum += ((c3 * t + c2) * t + c1) * t + y1;
    }
    return sum / (float) std::max(1, audio.getNumChannels());
}
} // namespace madizer
