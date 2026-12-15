#include "LabLoop.h"

#include "core/LoopCandidates.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace lab
{
namespace
{
// 値はすべて自分で決めたもの（D-100）
constexpr int shapePoints = 64;              // 周期の形を読み直す点の数
constexpr double tooLongVsF0 = 1.5;          // その所の F0 の周期のこれより長い印の間は周期とみなさない
constexpr double keepLow = 0.8, keepHigh = 1.25;   // 周期の長さの中央値に対して使う範囲
constexpr double lengthWeight = 2.5;         // |ln(長さ ÷ 中央値)| の重み
constexpr double shapeWeight = 0.6;          // 典型の形からの距離の重み
constexpr double energyWeight = 0.4;         // 次の周期とのエネルギーの比の重み
constexpr int keepAfterFirstPass = 48;
constexpr double searchWidth = 0.025;        // 長さを探し直す幅（±）
constexpr int seamHalf = 3;                  // 継ぎ目を比べる前後のサンプル
constexpr double seamStep = 0.5;             // 継ぎ目の位置をずらす刻み（サンプル）
constexpr int maxResults = 8;

constexpr double specBelowLoudest = 36.0;    // 有声の一番大きい刻みから何 dB 下まで使うか
constexpr double specCents = 30.0;           // 区間の平均の高さからのずれ
constexpr double specEnvelopeDb = 5.0;       // 区間の平均の声の色（包絡）からのずれ（RMS）
constexpr int specEnvelopeGroups = 20;       // 包絡をまとめる帯の数
constexpr double specMaxSeconds = 0.8, specGoodSeconds = 0.12, specMinSeconds = 0.05;
constexpr double specMarginFraction = 0.12, specMarginSeconds = 0.015;

struct Signal
{
    const std::vector<float>& x;
    float at(double pos) const
    {
        const int n = (int) x.size();
        const int i = (int) std::floor(pos);
        const float t = (float) (pos - i);
        const auto v = [&](int k) { return k >= 0 && k < n ? x[(size_t) k] : 0.0f; };
        const float y0 = v(i - 1), y1 = v(i), y2 = v(i + 1), y3 = v(i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }
};

double median(std::vector<double> v)
{
    if (v.empty())
        return 0.0;
    std::nth_element(v.begin(), v.begin() + (long) (v.size() / 2), v.end());
    return v[v.size() / 2];
}

// [s, s+L) と [s+L, s+2L) の似かた：正規化した相関 − エネルギーの比
double nextPeriodMatch(const Signal& sig, double s, double length)
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    const int n = (int) std::floor(length);
    for (int d = 0; d < n; ++d)
    {
        const double a = sig.at(s + d), b = sig.at(s + length + d);
        ab += a * b;
        aa += a * a;
        bb += b * b;
    }
    if (aa <= 1e-12 || bb <= 1e-12)
        return -1.0;
    return ab / std::sqrt(aa * bb) - energyWeight * std::abs(std::log(aa / bb));
}

std::vector<LoopFound> findWave(const madizer::Analysis& a, double from, double to, int cycles)
{
    std::vector<double> marks = a.pitchMarkTimes;
    if (marks.empty())
        for (const int k : a.pitchMarks)
            marks.push_back((double) k);
    const Signal sig { a.mono };
    cycles = juce::jmax(1, cycles);

    struct Period
    {
        int index = 0;
        double start = 0.0, length = 0.0;
        std::array<float, shapePoints> shape {};
    };
    std::vector<Period> periods;
    for (size_t i = 0; i + 1 < marks.size(); ++i)
    {
        const double t0 = marks[i], t1 = marks[i + 1];
        if (t0 < from || t1 > to)
            continue;
        const double length = t1 - t0;
        const float f0 = a.f0At((int) t0);
        if (length < 8.0 || (f0 > 0.0f && length > tooLongVsF0 * a.sampleRate / f0))
            continue;
        Period p;
        p.index = (int) i;
        p.start = t0;
        p.length = length;
        for (int k = 0; k < shapePoints; ++k)
            p.shape[(size_t) k] = sig.at(t0 + length * k / shapePoints);
        periods.push_back(p);
    }
    std::vector<double> lengths;
    for (const auto& p : periods)
        lengths.push_back(p.length);
    const double med = median(lengths);
    if (med <= 0.0)
        return {};
    periods.erase(std::remove_if(periods.begin(), periods.end(),
                                 [med](const Period& p) { return p.length < keepLow * med || p.length > keepHigh * med; }),
                  periods.end());
    if (periods.empty())
        return {};
    std::array<double, shapePoints> typical {};
    for (const auto& p : periods)
        for (int k = 0; k < shapePoints; ++k)
            typical[(size_t) k] += p.shape[(size_t) k];
    for (auto& v : typical)
        v /= (double) periods.size();
    const auto distance = [&typical](const Period& p) {
        double num = 0.0, den = 0.0;
        for (int k = 0; k < shapePoints; ++k)
        {
            const double d = p.shape[(size_t) k] - typical[(size_t) k];
            num += d * d;
            den += (double) p.shape[(size_t) k] * p.shape[(size_t) k] + typical[(size_t) k] * typical[(size_t) k];
        }
        return den > 1e-12 ? num / den : 1.0;
    };

    // 一次：典型の形への近さと長さの中央値への近さ。次の cycles 周期と比べる余地があるものだけ
    struct Candidate
    {
        const Period* p = nullptr;
        double first = 0.0, length = 0.0, score = 0.0, start = 0.0;
    };
    std::vector<Candidate> cands;
    for (const auto& p : periods)
    {
        double length = cycles * p.length;
        if (p.index + cycles < (int) marks.size())
            length = marks[(size_t) (p.index + cycles)] - p.start;
        if (p.start + 2.0 * length > to)
            continue;
        Candidate c;
        c.p = &p;
        c.length = length;
        c.first = lengthWeight * std::abs(std::log(p.length / med)) + shapeWeight * distance(p);
        cands.push_back(c);
    }
    std::sort(cands.begin(), cands.end(), [](const Candidate& x, const Candidate& y) { return x.first < y.first; });
    if ((int) cands.size() > keepAfterFirstPass)
        cands.resize((size_t) keepAfterFirstPass);

    // 二次：長さを探し直し、次の cycles 周期との似かたで点数を付ける
    for (auto& c : cands)
    {
        const double lo = c.length * (1.0 - searchWidth), hi = c.length * (1.0 + searchWidth);
        const double coarse = juce::jmin(1.0, (hi - lo) / 8.0);
        double best = c.length, bestMatch = -1e9;
        for (double L = lo; L <= hi; L += coarse)
            if (c.p->start + 2.0 * L <= to)
            {
                const double v = nextPeriodMatch(sig, c.p->start, L);
                if (v > bestMatch)
                    bestMatch = v, best = L;
            }
        for (double L = best - coarse; L <= best + coarse; L += 0.1)
            if (L > 2.0 && c.p->start + 2.0 * L <= to)
            {
                const double v = nextPeriodMatch(sig, c.p->start, L);
                if (v > bestMatch)
                    bestMatch = v, best = L;
            }
        c.length = best;
        c.score = bestMatch - shapeWeight * distance(*c.p) - lengthWeight * std::abs(std::log(best / (cycles * med)));
        // 継ぎ目：長さは変えず、頭を 1 周期の中でずらし、頭と終わりの前後の値（傾きも）が一番そろう所に置く
        double bestShift = c.p->start, bestErr = 1e30;
        for (double s = c.p->start; s < c.p->start + c.p->length; s += seamStep)
        {
            if (s + best > to)
                break;
            double err = 0.0;
            for (int d = -seamHalf; d <= seamHalf; ++d)
            {
                const double e = sig.at(s + d) - sig.at(s + best + d);
                err += e * e;
            }
            if (err < bestErr)
                bestErr = err, bestShift = s;
        }
        c.start = bestShift;
    }
    std::sort(cands.begin(), cands.end(), [](const Candidate& x, const Candidate& y) { return x.score > y.score; });
    std::vector<LoopFound> out;
    for (const auto& c : cands)
    {
        bool near = false;
        for (const auto& o : out)
            near = near || std::abs(o.start - c.start) < 0.5 * med;
        if (near)
            continue;
        out.push_back({ c.start, c.start + c.length, cycles, (float) c.score });
        if ((int) out.size() >= maxResults)
            break;
    }
    return out;
}

std::vector<LoopFound> findSpec(const madizer::Analysis& a, double from, double to)
{
    const int frames = a.frameCount();
    if (frames == 0)
        return {};
    const double hop = a.framePeriodSec * a.sampleRate;
    const int f0Frame = juce::jlimit(0, frames - 1, (int) std::ceil(from / hop));
    const int f1Frame = juce::jlimit(0, frames, (int) std::floor(to / hop));
    float loudest = -1000.0f;
    for (int k = f0Frame; k < f1Frame; ++k)
        if (a.f0[(size_t) k] > 0.0f)
            loudest = juce::jmax(loudest, a.loudnessDb[(size_t) k]);
    const auto usable = [&](int k) { return a.f0[(size_t) k] > 0.0f && a.loudnessDb[(size_t) k] > loudest - specBelowLoudest; };
    const int groups = a.envelopeBins > 0 ? juce::jmin(specEnvelopeGroups, a.envelopeBins) : 0;
    const auto envelope = [&](int k, std::vector<double>& out) {
        out.assign((size_t) groups, 0.0);
        const float* e = a.envelopeFrame(k);
        if (e == nullptr)
            return;
        for (int b = 0; b < a.envelopeBins; ++b)
            out[(size_t) (b * groups / a.envelopeBins)] += e[b];
        for (int gi = 0; gi < groups; ++gi)
        {
            const int count = (gi + 1) * a.envelopeBins / groups - gi * a.envelopeBins / groups;
            out[(size_t) gi] /= juce::jmax(1, count);
        }
    };

    struct Region
    {
        int begin = 0, end = 0;
    };
    std::vector<Region> regions;
    std::vector<double> mean, env;
    for (int k = f0Frame; k < f1Frame;)
    {
        if (! usable(k))
        {
            ++k;
            continue;
        }
        double logF0 = std::log2(a.f0[(size_t) k]);
        envelope(k, mean);
        int j = k + 1;
        while (j < f1Frame && usable(j) && (j - k) * a.framePeriodSec < specMaxSeconds)
        {
            const int n = j - k;
            if (std::abs(1200.0 * (std::log2(a.f0[(size_t) j]) - logF0)) > specCents)
                break;
            if (groups > 0)
            {
                envelope(j, env);
                double sq = 0.0;
                for (int gi = 0; gi < groups; ++gi)
                    sq += (env[(size_t) gi] - mean[(size_t) gi]) * (env[(size_t) gi] - mean[(size_t) gi]);
                if (std::sqrt(sq / groups) > specEnvelopeDb)
                    break;
                for (int gi = 0; gi < groups; ++gi)
                    mean[(size_t) gi] += (env[(size_t) gi] - mean[(size_t) gi]) / (n + 1);
            }
            logF0 += (std::log2(a.f0[(size_t) j]) - logF0) / (n + 1);
            ++j;
        }
        if ((j - k) * a.framePeriodSec >= specMinSeconds)
            regions.push_back({ k, j });
        k = j;
    }
    // よい順：範囲の頭のあとの最初の「十分に長い」所、ほかは時刻の順
    std::stable_partition(regions.begin(), regions.end(), [&](const Region& r) { return (r.end - r.begin) * a.framePeriodSec >= specGoodSeconds; });
    if (! regions.empty())
    {
        const auto first = regions.front();
        std::sort(regions.begin(), regions.end(), [](const Region& x, const Region& y) { return x.begin < y.begin; });
        regions.erase(std::find_if(regions.begin(), regions.end(), [&](const Region& r) { return r.begin == first.begin; }));
        regions.insert(regions.begin(), first);
    }
    std::vector<LoopFound> out;
    for (const auto& r : regions)
    {
        const double s = juce::jmax(from, r.begin * hop), e = juce::jmin(to, r.end * hop);
        const double margin = juce::jmin(specMarginFraction * (e - s), specMarginSeconds * a.sampleRate);
        if (e - s - 2.0 * margin < 0.02 * a.sampleRate)
            continue;
        out.push_back({ s + margin, e - margin, 0, (float) ((r.end - r.begin) * a.framePeriodSec) });
        if ((int) out.size() >= maxResults)
            break;
    }
    return out;
}
} // namespace

std::vector<LoopFound> findLoops(LoopFinder finder, const Material& m, double from, double to, int cycles)
{
    if (m.analysis == nullptr)
        return {};
    const auto& a = *m.analysis;
    if (finder == LoopFinder::wave)
        return findWave(a, from, to, cycles);
    if (finder == LoopFinder::spec)
        return findSpec(a, from, to);
    std::vector<LoopFound> out;
    for (const auto& c : madizer::findLoopCandidates(a, (int) from, (int) to, 16))
        out.push_back({ (double) c.start, (double) c.end, c.cycles, c.score });
    return out;
}
} // namespace lab
