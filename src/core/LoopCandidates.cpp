#include "core/LoopCandidates.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
namespace
{
// ループの長さ（周期の数。無声の所では 5 ms の数）
constexpr int lengths[] = { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 };
constexpr double unvoicedUnitSec = 0.005;

struct Scored
{
    LoopCandidateSamples candidate;
    double unit = 1.0;   // まとめるときの物差し（1 周期、無声では 5 ms）
};

// つなぎ目の前後の波形の相関（負は 0）。start と end のまわり window サンプルを比べる
float correlation(const std::vector<float>& x, int start, int end, int window)
{
    const int n = (int) x.size();
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (int t = -window / 2; t < window - window / 2; ++t)
    {
        const int ia = start + t, ib = end + t;
        if (ia < 0 || ib < 0 || ia >= n || ib >= n)
            continue;
        const double a = x[(size_t) ia], b = x[(size_t) ib];
        ab += a * b;
        aa += a * a;
        bb += b * b;
    }
    if (aa <= 0.0 || bb <= 0.0)
        return 0.0f;
    return (float) juce::jmax(0.0, ab / std::sqrt(aa * bb));
}

// 点数（設計書 §3-5）：0.4 × 相関 + 0.2 × ピッチの近さ + 0.2 × 音量の近さ + 0.2 × 包絡の近さ
float score(const Analysis& a, int start, int end, int window)
{
    const float c = correlation(a.mono, start, end, window);
    const float fa = a.f0At(start), fb = a.f0At(end);
    float p = 0.0f;
    if (fa > 0.0f && fb > 0.0f)
        p = std::exp(-std::abs(12.0f * std::log2(fa / fb)) / 0.5f);
    else if (fa <= 0.0f && fb <= 0.0f)
        p = 1.0f;
    const int frameA = a.frameAt(start), frameB = a.frameAt(end);
    const float l = std::exp(-std::abs(a.loudnessDb[(size_t) frameA] - a.loudnessDb[(size_t) frameB]) / 3.0f);
    float e = 1.0f;
    if (const float *ea = a.envelopeFrame(frameA), *eb = a.envelopeFrame(frameB); ea != nullptr && eb != nullptr)
    {
        double sum = 0.0;
        for (int k = 0; k < a.envelopeBins; ++k)
            sum += std::abs(ea[k] - eb[k]);
        e = std::exp(-(float) (sum / a.envelopeBins) / 6.0f);
    }
    return 0.4f * c + 0.2f * p + 0.2f * l + 0.2f * e;
}
} // namespace

std::vector<LoopCandidateSamples> findLoopCandidates(const Analysis& a, int from, int to, int maxCount)
{
    const int n = a.numSamples;
    from = juce::jlimit(0, n, from);
    to = juce::jlimit(0, n, to);
    if (to - from < 2 || maxCount <= 0 || a.f0.empty())
        return {};

    // 範囲の刻みの半分以上が有声なら周期の位置、そうでなければ 0 をまたぐ位置を使う
    const int firstFrame = a.frameAt(from), lastFrame = a.frameAt(to - 1);
    int voiced = 0;
    for (int f = firstFrame; f <= lastFrame; ++f)
        voiced += a.f0[(size_t) f] > 0.0f ? 1 : 0;
    const bool useMarks = voiced * 2 >= lastFrame - firstFrame + 1;

    std::vector<Scored> all;
    if (useMarks)
    {
        const auto begin = std::lower_bound(a.pitchMarks.begin(), a.pitchMarks.end(), from);
        const auto finish = std::lower_bound(a.pitchMarks.begin(), a.pitchMarks.end(), to);
        const std::vector<int> marks(begin, finish);
        for (size_t i = 0; i < marks.size(); ++i)
        {
            const float hz = a.f0At(marks[i]);
            if (hz <= 0.0f)
                continue;
            const double period = a.sampleRate / hz;
            for (const int k : lengths)
            {
                const size_t j = i + (size_t) k;
                if (j >= marks.size())
                    break;
                const int length = marks[j] - marks[i];
                // 途中に無声の切れ目があると、周期の数と長さが合わない
                if (std::abs(length - k * period) > 0.25 * k * period)
                    continue;
                all.push_back({ { marks[i], marks[j], k, score(a, marks[i], marks[j], (int) std::lround(period)) }, period });
            }
        }
    }
    else
    {
        const double unit = unvoicedUnitSec * a.sampleRate;
        std::vector<int> crossings;
        for (int s = juce::jmax(1, from); s < to; ++s)
            if (a.mono[(size_t) s - 1] < 0.0f && a.mono[(size_t) s] >= 0.0f
                && (crossings.empty() || s - crossings.back() >= (int) unit))
                crossings.push_back(s);
        for (size_t i = 0; i < crossings.size(); ++i)
            for (const int k : lengths)
            {
                const auto j = std::lower_bound(crossings.begin(), crossings.end(), crossings[i] + (int) std::lround(k * unit));
                if (j == crossings.end())
                    break;
                all.push_back({ { crossings[i], *j, 0, score(a, crossings[i], *j, 256) }, unit });
            }
    }

    std::stable_sort(all.begin(), all.end(),
                     [](const Scored& l, const Scored& r) { return l.candidate.score > r.candidate.score; });
    std::vector<LoopCandidateSamples> out;
    for (const auto& s : all)
    {
        const auto& c = s.candidate;
        const bool near = std::any_of(out.begin(), out.end(), [&](const LoopCandidateSamples& o) {
            return std::abs(o.start - c.start) < 2.0 * s.unit && std::abs((o.end - o.start) - (c.end - c.start)) < s.unit;
        });
        if (near)
            continue;
        out.push_back(c);
        if ((int) out.size() >= maxCount)
            break;
    }
    return out;
}
} // namespace madizer
