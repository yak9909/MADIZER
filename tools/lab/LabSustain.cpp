#include "LabSustain.h"

#include <cmath>
#include <vector>

namespace lab
{
std::shared_ptr<const madizer::HarmonicModel> flattenSlowTrend(const madizer::HarmonicModel& m, double loopStart, double loopEnd,
                                                                double trendSeconds, double rampSeconds)
{
    auto out = std::make_shared<madizer::HarmonicModel>(m);
    const int frames = m.frames();
    if (frames < 3 || trendSeconds <= 0.0 || loopEnd <= loopStart)
        return out;
    const int fa = juce::jlimit(0, frames - 1, (int) std::ceil(loopStart / m.hop));
    const int fb = juce::jlimit(0, frames - 1, (int) std::floor(loopEnd / m.hop));
    if (fb <= fa)
        return out;
    // 刻みごとの全体の音量（倍音の大きさの 2 乗和の対数の半分）と log F0
    std::vector<double> logE((size_t) frames, 0.0), logF((size_t) frames, 0.0);
    std::vector<bool> voiced((size_t) frames, false);
    for (int f = fa; f <= fb; ++f)
    {
        if (m.f0[(size_t) f] <= 0.0f || m.count(f) == 0)
            continue;
        double e = 0.0;
        for (int k = m.first[(size_t) f]; k < m.first[(size_t) f + 1]; ++k)
            e += (double) m.amp[(size_t) k] * m.amp[(size_t) k];
        if (e <= 1e-20)
            continue;
        voiced[(size_t) f] = true;
        logE[(size_t) f] = 0.5 * std::log(e);
        logF[(size_t) f] = std::log((double) m.f0[(size_t) f]);
    }
    double meanE = 0.0, meanF = 0.0;
    int count = 0;
    for (int f = fa; f <= fb; ++f)
        if (voiced[(size_t) f])
        {
            meanE += logE[(size_t) f];
            meanF += logF[(size_t) f];
            ++count;
        }
    if (count == 0)
        return out;
    meanE /= count;
    meanF /= count;
    // ゆっくりした成分：ループの範囲の中の有声の刻みだけで、±trendSeconds/2 の移動平均
    const int half = juce::jmax(1, (int) std::lround(0.5 * trendSeconds * m.sampleRate / m.hop));
    const int ramp = juce::jmax(1, (int) std::lround(juce::jmin(rampSeconds, 0.25 * (loopEnd - loopStart) / m.sampleRate) * m.sampleRate / m.hop));
    std::vector<double> dE((size_t) frames, 0.0), dF((size_t) frames, 0.0);
    for (int f = fa; f <= fb; ++f)
    {
        double se = 0.0, sf = 0.0;
        int n = 0;
        for (int g = juce::jmax(fa, f - half); g <= juce::jmin(fb, f + half); ++g)
            if (voiced[(size_t) g])
            {
                se += logE[(size_t) g];
                sf += logF[(size_t) g];
                ++n;
            }
        if (n == 0)
            continue;
        const double r = juce::jlimit(0.0, 1.0, (double) (f - fa) / ramp);
        dE[(size_t) f] = r * (meanE - se / n);
        dF[(size_t) f] = r * (meanF - sf / n);
    }
    // 大きさと F0
    for (int f = fa; f <= fb; ++f)
    {
        const float g = (float) std::exp(dE[(size_t) f]);
        for (int k = m.first[(size_t) f]; k < m.first[(size_t) f + 1]; ++k)
        {
            out->amp[(size_t) k] *= g;
            out->logAmp[(size_t) k] += (float) dE[(size_t) f];
        }
        if (m.f0[(size_t) f] > 0.0f)
            out->f0[(size_t) f] = (float) (m.f0[(size_t) f] * std::exp(dF[(size_t) f]));
    }
    // 基本波の位相 Φ：刻みの間の進みを、両端の F0 の倍率の平均で伸び縮みさせてつなぎ直す（ループの後ろはそのままの進み）
    for (int f = fa + 1; f < frames; ++f)
    {
        const double ratio = 0.5 * (std::exp(dF[(size_t) f - 1]) + std::exp(dF[(size_t) f]));
        out->phase[(size_t) f] = out->phase[(size_t) f - 1] + (m.phase[(size_t) f] - m.phase[(size_t) f - 1]) * ratio;
    }
    // 残り：同じ音量の補正を、刻みの間は直線で
    auto& res = out->residual;
    const int s0 = juce::jmax(0, (int) std::floor(fa * m.hop)), s1 = juce::jmin(res.getNumSamples(), (int) std::ceil(fb * m.hop));
    for (int s = s0; s < s1; ++s)
    {
        const double x = s / m.hop;
        const int f = juce::jlimit(fa, fb - 1, (int) std::floor(x));
        const double t = juce::jlimit(0.0, 1.0, x - f);
        const float g = (float) std::exp(dE[(size_t) f] * (1.0 - t) + dE[(size_t) f + 1] * t);
        for (int c = 0; c < res.getNumChannels(); ++c)
            res.setSample(c, s, res.getSample(c, s) * g);
    }
    return out;
}

RandomSegments::RandomSegments(double start, double ls, double le, double minLen, double f, juce::uint32 seed)
    : loopStart(ls), loopEnd(le), minLength(juce::jlimit(1.0, juce::jmax(1.0, le - ls), minLen)),
      fade(juce::jmax(0.0, juce::jmin(f, 0.5 * minLen, ls))), position(start), segmentEnd(le), random((juce::int64) seed)
{
    pickNext();
}

void RandomSegments::pickNext()
{
    const double length = loopEnd - loopStart;
    const double len = minLength + random.nextDouble() * (length - minLength);
    nextStart = loopStart + random.nextDouble() * (length - len);
    nextEnd = nextStart + len;
}

void RandomSegments::next(double advance, double& pos, double& blendPos, float& weight)
{
    pos = position;
    weight = 0.0f;
    if (fade >= 1.0 && position >= segmentEnd - fade)
    {
        blendPos = nextStart - (segmentEnd - position);
        weight = (float) ((position - (segmentEnd - fade)) / fade);
    }
    position += advance;
    if (position >= segmentEnd)
    {
        position = nextStart + (position - segmentEnd);
        segmentEnd = nextEnd;
        pickNext();
    }
}
} // namespace lab
