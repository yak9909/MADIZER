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
    lastSpacing = 0.0;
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

void Psola::addGrain(const Source& source, double centreOut, double leftOut, double rightOut, double centreSource, double factor,
                     float gain)
{
    const auto& audio = *source.audio;
    const int channels = juce::jmin(2, audio.getNumChannels());
    const auto first = (std::int64_t) std::ceil(centreOut - leftOut);
    const auto last = (std::int64_t) std::floor(centreOut + rightOut);
    const double pi = juce::MathConstants<double>::pi;
    for (auto t = juce::jmax(first, outTime); t <= last; ++t)
    {
        if (t - outTime >= ringSize)
            break;
        const double offset = (double) t - centreOut;
        // 左は立ち上がり、右は立ち下がりのハン（Praat の copyRise・copyFall）
        const float w = gain * (offset < 0.0 ? 0.5f * (1.0f - (float) std::cos(pi * (offset + leftOut) / leftOut))
                                             : 0.5f * (1.0f + (float) std::cos(pi * offset / rightOut)));
        const size_t index = (size_t) (t & (ringSize - 1));
        const double from = centreSource + offset * factor;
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
    const bool fine = a.pitchMarkTimes.size() == a.pitchMarks.size();
    const auto markAt = [&](size_t i) { return fine ? a.pitchMarkTimes[i] : (double) a.pitchMarks[i]; };
    const double maxWidth = 0.45 * ringSize;

    // 出力の時刻 nextSynth の粒は、粒の左の端に来たときに作る（読む位置は今の進み方で先を読む）
    for (int guard = 0; guard < 64; ++guard)
    {
        const double predicted = sourcePosition + (nextSynth - (double) outTime) * advance;
        const float hz = a.f0At((int) predicted);
        double centre = predicted, spacing = 0.0, leftLimit = maxWidth, rightLimit = maxWidth;
        bool voiced = false;
        if (hz > 0.0f && ! a.pitchMarks.empty())
        {
            const double period = fs / hz;
            // 読む位置に一番近い元のマーク（Praat の PointProcess_getNearestIndex）。1 周期より離れていれば無声として扱う
            const auto it = std::lower_bound(a.pitchMarks.begin(), a.pitchMarks.end(), (int) std::floor(predicted));
            size_t index = (size_t) (it - a.pitchMarks.begin());
            if (index >= a.pitchMarks.size() || (index > 0 && std::abs(markAt(index - 1) - predicted) < std::abs(markAt(index) - predicted)))
                index = index > 0 ? index - 1 : 0;
            if (std::abs(markAt(index) - predicted) <= period)
            {
                voiced = true;
                centre = markAt(index);
                spacing = period / pitchScale * source.hostPerSource;   // 目標の周期（出力のサンプル数）
                // 幅は元のマークの隣との間隔を超えない（同じ有声の続きのときだけ。Praat の copyBell2）
                const double reach = 1.5 * period;
                if (index > 0 && centre - markAt(index - 1) <= reach)
                    leftLimit = (centre - markAt(index - 1)) / factor;
                if (index + 1 < a.pitchMarks.size() && markAt(index + 1) - centre <= reach)
                    rightLimit = (markAt(index + 1) - centre) / factor;
                // 片側に隣がないときは、もう片側と同じ幅（左右対称）
                if (leftLimit >= maxWidth && rightLimit < maxWidth)
                    leftLimit = rightLimit;
                if (rightLimit >= maxWidth && leftLimit < maxWidth)
                    rightLimit = leftLimit;
                leftLimit = juce::jmin(leftLimit, 2.0 * period / factor);
                rightLimit = juce::jmin(rightLimit, 2.0 * period / factor);
            }
        }
        if (! voiced)
            spacing = (0.008 + 0.004 * (double) random.nextFloat()) * fs * source.hostPerSource;   // 8〜12 ms
        // 左の幅は前の粒との間隔、右の幅は次の粒との間隔（隣どうしの窓が補い合う）
        const double previous = lastSpacing > 0.0 ? lastSpacing : spacing;
        const double leftOut = juce::jlimit(1.0, maxWidth, juce::jmin(previous, leftLimit));
        if (nextSynth - leftOut > (double) outTime)
            break;
        const double rightOut = juce::jlimit(1.0, maxWidth, juce::jmin(spacing, rightLimit));
        // 高くすると狭い窓で山の近くだけを多く並べるので、音量がおよそ √(高さの倍率) で上がる。有声の粒だけ割ってそろえる
        // （無声の粒は高さで間隔が変わらないので割らない。Praat はこの補正をしない）
        addGrain(source, nextSynth, leftOut, rightOut, centre, factor, voiced ? (float) (1.0 / std::sqrt(pitchScale)) : 1.0f);
        spacing = juce::jmax(1.0, spacing);
        lastSpacing = spacing;
        nextSynth += spacing;
    }

    const size_t index = (size_t) (outTime & (ringSize - 1));
    left = ring[0][index];
    right = ring[1][index];
    ring[0][index] = ring[1][index] = 0.0f;
    ++outTime;
}
} // namespace madizer
