#include "core/Psola.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
void Psola::prepare()
{
    for (auto& r : ring)
        r.assign((size_t) ringSize, 0.0f);
}

void Psola::reset()
{
    // 読んだ所は 0 に戻しているので、汚れているのは「今」から「書いた一番先」までだけ。そこだけ消す
    // （リング全体を消すと、ノートのたびにオーディオスレッドで数百 KB を書くことになる）
    for (auto t = outTime; t <= writtenEnd; ++t)
        for (auto& r : ring)
            r[(size_t) (t & (ringSize - 1))] = 0.0f;
    writtenEnd = outTime - 1;
    nextSynth = (double) outTime;
}

namespace
{
float readLinear(const juce::AudioBuffer<float>& audio, int channel, double pos)
{
    const int n = audio.getNumSamples();
    const int i = (int) std::floor(pos);
    if (i < 0 || i + 1 >= n)
        return (i >= 0 && i < n) ? audio.getSample(channel, i) : 0.0f;
    const float t = (float) (pos - (double) i);
    const float* data = audio.getReadPointer(channel);
    return data[i] + (data[i + 1] - data[i]) * t;
}
} // namespace

void Psola::addGrain(const Source& source, double centreOut, double centreSource, double halfSource, double factor, float gain)
{
    const auto& audio = *source.audio;
    const int channels = juce::jmin(2, audio.getNumChannels());
    const double halfOut = halfSource / factor;
    const auto first = (std::int64_t) std::ceil(centreOut - halfOut);
    const auto last = (std::int64_t) std::floor(centreOut + halfOut);
    for (auto t = juce::jmax(first, outTime); t <= last; ++t)
    {
        if (t - outTime >= ringSize)
            break;
        const double offsetSource = ((double) t - centreOut) * factor;
        const float w = gain * 0.5f * (1.0f + (float) std::cos(juce::MathConstants<double>::pi * offsetSource / halfSource));
        const size_t index = (size_t) (t & (ringSize - 1));
        const double from = centreSource + offsetSource;
        for (int c = 0; c < channels; ++c)
            ring[(size_t) c][index] += w * readLinear(audio, c, from);
        if (channels == 1)
            ring[1][index] = ring[0][index];
        writtenEnd = juce::jmax(writtenEnd, t);
    }
}

void Psola::next(const Source& source, double sourcePosition, double advance, double pitchScale, double formantFactor,
                 float& left, float& right)
{
    const auto& a = *source.analysis;
    const double fs = a.sampleRate;
    const double sourcePerOut = 1.0 / source.hostPerSource;
    const double factor = juce::jlimit(0.125, 8.0, sourcePerOut * formantFactor);   // 粒の中で、出力 1 サンプルあたりの素材の進み
    pitchScale = juce::jlimit(0.03, 32.0, pitchScale);

    // 出力の時刻 nextSynth の粒は、粒の頭に来たときに作る（読む位置は今の進み方で先を読む）
    for (int guard = 0; guard < 64; ++guard)
    {
        const double predicted = sourcePosition + (nextSynth - (double) outTime) * advance;
        const float hz = a.f0At((int) predicted);
        double centre = predicted, half = 0.005 * fs, hopOut = half * source.hostPerSource;
        if (hz > 0.0f)
        {
            const double period = fs / hz;
            // 一番近い周期の位置。離れすぎていれば（周期の位置がない所）読む位置をそのまま使う
            const auto it = std::lower_bound(a.pitchMarks.begin(), a.pitchMarks.end(), (int) predicted);
            double best = -1.0;
            for (auto candidate : { it, it == a.pitchMarks.begin() ? it : std::prev(it) })
                if (candidate != a.pitchMarks.end()
                    && (best < 0.0 || std::abs(*candidate - predicted) < std::abs(best - predicted)))
                    best = (double) *candidate;
            if (best >= 0.0 && std::abs(best - predicted) <= period)
                centre = best;
            half = period;
            hopOut = period / pitchScale * source.hostPerSource;
        }
        const double halfOut = half / factor;
        if (nextSynth - halfOut > (double) outTime)
            break;
        // ハン窓（半分の長さ halfOut）を hopOut ごとに重ねると約 halfOut ÷ hopOut 倍になるので、その分を割る
        addGrain(source, nextSynth, centre, half, factor, (float) juce::jmin(1.0, hopOut / halfOut));
        nextSynth += juce::jmax(1.0, hopOut);
    }

    const size_t index = (size_t) (outTime & (ringSize - 1));
    left = ring[0][index];
    right = ring[1][index];
    ring[0][index] = ring[1][index] = 0.0f;
    ++outTime;
}
} // namespace madizer
