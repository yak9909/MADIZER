#include "core/Psola.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
void Psola::prepare()
{
    for (auto& r : ring)
        r.assign((size_t) ringSize, 0.0f);
    weights.assign((size_t) ringSize, 0.0f);
}

void Psola::reset()
{
    // 読んだ所は 0 に戻しているので、汚れているのは「今」から「書いた一番先」までだけ。そこだけ消す
    // （リング全体を消すと、ノートのたびにオーディオスレッドで数百 KB を書くことになる）
    for (auto t = outTime; t <= writtenEnd; ++t)
    {
        for (auto& r : ring)
            r[(size_t) (t & (ringSize - 1))] = 0.0f;
        weights[(size_t) (t & (ringSize - 1))] = 0.0f;
    }
    writtenEnd = outTime - 1;
    nextSynth = (double) outTime;
    lastSpacing = 0.0;
    lastVoiced = false;
    previousFactor = 0.0;
    random.setSeed(0x5053);
    wet = -1.0;
}

double Psola::periodNear(const Source& source, double sourcePosition, double reach)
{
    const auto& a = *source.analysis;
    if (a.pitchMarks.empty())
        return 0.0;
    const bool fine = a.pitchMarkTimes.size() == a.pitchMarks.size();
    const auto markAt = [&](size_t i) { return fine ? a.pitchMarkTimes[i] : (double) a.pitchMarks[i]; };
    const auto it = std::lower_bound(a.pitchMarks.begin(), a.pitchMarks.end(), (int) std::floor(sourcePosition));
    size_t index = (size_t) (it - a.pitchMarks.begin());
    if (index >= a.pitchMarks.size() || (index > 0 && std::abs(markAt(index - 1) - sourcePosition) < std::abs(markAt(index) - sourcePosition)))
        index = index > 0 ? index - 1 : 0;
    const double nearest = std::abs(markAt(index) - sourcePosition);
    double period = 0.0;
    const float hz = a.f0At((int) sourcePosition);
    if (hz > 0.0f)
        period = a.sampleRate / hz;
    else if (reach > 1.0 && a.pitchMarks.size() > 1)
    {
        // F0 が 0 の所：近い方の隣の印との間隔を周期とみなす（離れすぎた印どうしは周期ではない）
        const double next = index + 1 < a.pitchMarks.size() ? markAt(index + 1) - markAt(index) : 1.0e300;
        const double previous = index > 0 ? markAt(index) - markAt(index - 1) : 1.0e300;
        period = std::min(next, previous);
        if (period > a.sampleRate / 50.0)
            period = 0.0;
    }
    return period > 0.0 && nearest <= reach * period ? period : 0.0;
}

bool Psola::voicedAt(const Source& source, double sourcePosition, double reach)
{
    return periodNear(source, sourcePosition, reach) > 0.0;
}

void Psola::next(const Source& source, double sourcePosition, double advance, double pitchScale, double formantFactor,
                 float dryLeft, float dryRight, float& left, float& right)
{
    // 粒の予定は元の音を出している間も進める（高さが 1 をまたいだとき、粒のすき間からフェードインしないように）
    float grainLeft = 0.0f, grainRight = 0.0f;
    next(source, sourcePosition, advance, pitchScale, formantFactor, grainLeft, grainRight);

    constexpr double tolerance = 1.0e-9;
    const double natural = 1.0 / source.hostPerSource;   // 自然な速さ（出力 1 サンプルで進む素材のサンプル数）
    const bool naturalSpeed = std::abs(std::abs(advance) - natural) <= tolerance * natural;
    const bool identity = naturalSpeed && std::abs(pitchScale - 1.0) <= tolerance && std::abs(formantFactor - 1.0) <= tolerance;
    // 無声の所を元の音にするのは自然な速さのときだけ（遅く読むと子音が低くなる。そのときは今までの乱数の粒）。
    // 呼び出し元が時刻のそろった音を渡すとき（dryAtAnySpeed）は、どんな速さでも元の音
    const bool dryUsable = naturalSpeed || tuning.dryAtAnySpeed;
    const double target = identity || (dryUsable && ! voicedAt(source, sourcePosition, tuning.reach)) ? 0.0 : 1.0;
    const double gainTarget = identity ? 1.0 : (double) tuning.unvoicedGain;
    if (wet < 0.0)
    {
        wet = target;   // 鳴らし始めは目標の値から（START からちょうど鳴らす。D-105）
        dryGain = gainTarget;
    }
    else
    {
        const double hostRate = source.analysis->sampleRate * source.hostPerSource;
        const double k = std::min(1.0, 1.0 / (juce::jmax(1.0e-4, tuning.fadeSeconds) * hostRate));
        wet += (target - wet) * k;
        dryGain += (gainTarget - dryGain) * k;
        if (std::abs(target - wet) < 1.0e-6)
            wet = target;   // 落ち着いたらちょうど元の音（か粒の音）にする
        if (std::abs(gainTarget - dryGain) < 1.0e-6)
            dryGain = gainTarget;
    }
    const auto w = (float) wet;
    const auto g = (float) dryGain;
    left = g * dryLeft + w * (grainLeft - g * dryLeft);
    right = g * dryRight + w * (grainRight - g * dryRight);
}

namespace
{
// 4 点のエルミート補間（Resample と同じ。直線の補間は高域を削っていた：8〜16 kHz で −1.5 dB、16 kHz より上で −3.5 dB）
float readHermite(const juce::AudioBuffer<float>& audio, int channel, double pos)
{
    const int n = audio.getNumSamples();
    const float* data = audio.getReadPointer(channel);
    const int i = (int) std::floor(pos);
    const float t = (float) (pos - (double) i);
    const auto at = [data, n](int k) { return k >= 0 && k < n ? data[k] : 0.0f; };
    const float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

// WSOLA for consonants and uncertain F0. Compare the incoming grain with
// the previous grain's continuation, using one displacement for both ears.
// Bound the work per grain and keep the search tied to the transport.
double alignOverlap(const Psola::Source& source, double predicted, double continuation, double width)
{
    const auto& audio = *source.audio;
    const int radius = (int) std::min(0.003 * source.analysis->sampleRate, width * 0.45);
    if (radius < 2 || std::abs(predicted - continuation) < 0.5)
        return predicted;
    const int channels = std::min(2, audio.getNumChannels());
    const int stride = std::max(1, radius / 24);
    double best = 0.32;
    int offset = 0;
    const auto check = [&](int lag) {
        const double centre = predicted + lag;
        if (centre < width || centre >= audio.getNumSamples() || continuation < width || continuation >= audio.getNumSamples())
            return;
        double ab = 0, energy = 0;
        for (int c = 0; c < channels; ++c)
        {
            const float* data = audio.getReadPointer(c);
            for (int k = 0; k < 40; ++k)
            {
                const double d = width * (0.1 + 0.02 * k);
                const double a = data[(int) (continuation - d)], b = data[(int) (centre - d)];
                ab += a * b;
                energy += a * a + b * b;
            }
        }
        const double score = 2 * ab / (energy + 1e-10) - 0.08 * std::abs(lag) / radius;
        if (score > best)
        {
            best = score;
            offset = lag;
        }
    };
    for (int lag = -radius; lag <= radius; lag += stride)
        check(lag);
    const int coarse = offset;
    if (best > 0.32)
        for (int lag = std::max(-radius, coarse - stride); lag <= std::min(radius, coarse + stride); ++lag)
            check(lag);
    return predicted + offset;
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
            ring[(size_t) c][index] += w * readHermite(audio, c, from);
        if (channels == 1)
            ring[1][index] = ring[0][index];
        weights[index] += gain != 0.0f ? w / gain : 0.0f;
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
        double predicted = sourcePosition + (nextSynth - (double) outTime) * advance;
        if (source.loopEnd > source.loopStart && predicted >= source.loopEnd)
            predicted = source.loopStart + std::fmod(predicted - source.loopStart, source.loopEnd - source.loopStart);
        // 有声のときの周期（F0 から。Tuning::reach が 1 より大きければ、F0 が 0 の所も周期の位置の間隔から）
        const double nearPeriod = periodNear(source, predicted, tuning.reach);
        double centre = predicted, spacing = 0.0, leftLimit = maxWidth, rightLimit = maxWidth;
        bool voiced = false;
        if (nearPeriod > 0.0)
        {
            const double period = nearPeriod;
            // 読む位置に一番近い元のマーク（Praat の PointProcess_getNearestIndex）。reach 周期より離れていれば無声として扱う（periodNear で済み）
            const auto it = std::lower_bound(a.pitchMarks.begin(), a.pitchMarks.end(), (int) std::floor(predicted));
            size_t index = (size_t) (it - a.pitchMarks.begin());
            if (index >= a.pitchMarks.size() || (index > 0 && std::abs(markAt(index - 1) - predicted) < std::abs(markAt(index) - predicted)))
                index = index > 0 ? index - 1 : 0;
            {
                voiced = true;
                const double reach = 1.5 * period;
                // 有声の始まり（鳴らし始め・無声のあと）は、進む向きの次の印にちょうど粒を置く。こうすると ±0・SPEED 100% では
                // 出力の印が元の印と重なり、窓が補い合って元の音に戻る（2026-12-12 夜の指摘「±0 なのに Resample と音が違う」）
                // ノートの鳴らし始め（まだ粒を置いていない）：START の手前の印に粒を置く（出力の過去の側に。窓の過去の部分は書かれない）。
                // その粒の立ち下がりと次の粒の立ち上がりが START のところで補い合い、START から元の音どおりに鳴る
                // （2026-12-13 の指摘「アタックが不安定」：前は次の印に置いていて、START から次の印までは窓の立ち上がりの途中だった）
                const bool noteStart = lastSpacing <= 0.0 && std::abs(advance) > 1.0e-3;
                if (noteStart)
                {
                    if (advance > 0.0 && markAt(index) > predicted && index > 0 && predicted - markAt(index - 1) <= period)
                        --index;
                    else if (advance < 0.0 && markAt(index) < predicted && index + 1 < a.pitchMarks.size()
                             && markAt(index + 1) - predicted <= period)
                        ++index;
                    // At slow speeds, dividing by advance can move the first
                    // grain dozens of periods into the past or future.
                    nextSynth += (markAt(index) - predicted) / std::copysign(std::max(std::abs(advance), factor), advance);
                }
                else if (! lastVoiced && std::abs(advance) > 1.0e-3)
                {
                    if (advance > 0.0 && markAt(index) < predicted && index + 1 < a.pitchMarks.size() && markAt(index + 1) - predicted <= period)
                        ++index;
                    else if (advance < 0.0 && markAt(index) > predicted && index > 0 && predicted - markAt(index - 1) <= period)
                        --index;
                    const double shift = (markAt(index) - predicted) / advance;   // 出力のサンプル数（0 以上）
                    if (shift > 0.0 && shift <= period / pitchScale * source.hostPerSource)   // 遅い SPEED で長く空けない
                    {
                        nextSynth += shift;
                        if (lastSpacing > 0.0)
                            lastSpacing += shift;   // 前の粒から離れたぶん、左の窓を広げる
                    }
                }
                centre = markAt(index);
                // 置く間隔は、進む向きの隣の印までの間隔 ÷ 高さの倍率。高さの曲線の周期（fs ÷ F0）を使っていたときは、
                // 印の間隔と少しずつ合わず、±0 でも出力が元から最大 8 ms さまよい、周期が抜けたり重なったりしていた
                double interval = period;
                const bool hasNext = index + 1 < a.pitchMarks.size() && markAt(index + 1) - centre <= reach;
                const bool hasPrevious = index > 0 && centre - markAt(index - 1) <= reach;
                if (advance >= 0.0 ? hasNext : ! hasPrevious && hasNext)
                    interval = markAt(index + 1) - centre;
                else if (hasPrevious)
                    interval = centre - markAt(index - 1);
                spacing = interval / pitchScale * source.hostPerSource;   // 目標の周期（出力のサンプル数）
                // 幅は元のマークの隣との間隔を超えない（同じ有声の続きのときだけ。Praat の copyBell2）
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
        const bool symmetric = normalisedWindows && voiced;
        // 試しの形：半幅は元の周期（出力のサンプル数。高さで変えず、フォルマントの倍率でも縮めない）
        const double half = juce::jlimit(1.0, maxWidth, spacing * pitchScale);
        const double leftOut = symmetric ? half : juce::jlimit(1.0, maxWidth, juce::jmin(previous, leftLimit));
        if (nextSynth - leftOut > (double) outTime)
            break;
        const double rightOut = symmetric ? half : juce::jlimit(1.0, maxWidth, juce::jmin(spacing, rightLimit));
        // 高くすると狭い窓で山の近くだけを多く並べるので、音量がおよそ √(高さの倍率) で上がる。有声の粒だけ割ってそろえる
        // （無声の粒は高さで間隔が変わらないので割らない。Praat はこの補正をしない）
        const float gain = voiced && ! normalisedWindows ? (float) (1.0 / std::sqrt(pitchScale)) : 1.0f;
        // Preserve the spectrum of unvoiced speech when moving formants.
        const double readStep = voiced ? factor : sourcePerOut;
        if (! voiced && ! lastVoiced && previousFactor > 0 && ! tuning.dryAtAnySpeed
            && std::abs(advance - sourcePerOut) > 1e-6 && advance > 0)
            centre = alignOverlap(source, predicted, previousCentre + previous * previousFactor, leftOut * readStep);
        addGrain(source, nextSynth, leftOut, rightOut, centre, readStep, gain);
        previousCentre = centre;
        previousFactor = readStep;
        spacing = juce::jmax(1.0, spacing);
        lastSpacing = spacing;
        lastVoiced = voiced;
        nextSynth += spacing;
    }

    const size_t index = (size_t) (outTime & (ringSize - 1));
    const float norm = normalisedWindows ? 1.0f / juce::jmax(1.0f, weights[index]) : 1.0f;
    left = ring[0][index] * norm;
    right = ring[1][index] * norm;
    ring[0][index] = ring[1][index] = 0.0f;
    weights[index] = 0.0f;
    ++outTime;
}
} // namespace madizer
