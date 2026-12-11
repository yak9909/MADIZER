#include "core/Analysis.h"

#include "world/cheaptrick.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace madizer
{
int Analysis::frameAt(int sample) const
{
    if (f0.empty())
        return 0;
    return juce::jlimit(0, frameCount() - 1, (int) std::lround((double) sample / (sampleRate * framePeriodSec)));
}

float Analysis::f0At(int sample) const
{
    return f0.empty() ? 0.0f : f0[(size_t) frameAt(sample)];
}

const float* Analysis::envelopeFrame(int frame) const
{
    if (envelopeBins <= 0 || frame < 0 || frame >= frameCount())
        return nullptr;
    return envelopeDb.data() + (size_t) frame * (size_t) envelopeBins;
}

namespace
{
std::vector<float> mixToMono(const juce::AudioBuffer<float>& audio)
{
    const int n = audio.getNumSamples(), channels = audio.getNumChannels();
    std::vector<float> mono((size_t) n, 0.0f);
    if (channels == 0)
        return mono;
    for (int c = 0; c < channels; ++c)
    {
        const float* src = audio.getReadPointer(c);
        for (int i = 0; i < n; ++i)
            mono[(size_t) i] += src[i];
    }
    for (auto& v : mono)
        v /= (float) channels;
    return mono;
}

std::vector<float> loudness(const std::vector<float>& x, int frames, double hop)
{
    const int n = (int) x.size();
    std::vector<float> out((size_t) frames, -120.0f);
    const int half = juce::jmax(1, (int) std::lround(hop));
    for (int i = 0; i < frames; ++i)
    {
        const int c = (int) std::lround(i * hop);
        const int from = juce::jmax(0, c - half), to = juce::jmin(n, c + half);
        if (to <= from)
            continue;
        double sum = 0.0;
        for (int k = from; k < to; ++k)
            sum += (double) x[(size_t) k] * x[(size_t) k];
        const double rms = std::sqrt(sum / (to - from));
        out[(size_t) i] = (float) juce::jmax(-120.0, 20.0 * std::log10(juce::jmax(rms, 1e-7)));
    }
    return out;
}

// スペクトルの増え方（スペクトルフラックス）の山。位置は 64 サンプルの区間のエネルギーが一番増えた所に寄せる
std::vector<Onset> detectOnsets(const std::vector<float>& x)
{
    constexpr int order = 10, size = 1 << order, hop = 256, block = 64;
    const int n = (int) x.size();
    if (n < size)
        return {};
    const int frames = (n - size) / hop + 1;
    juce::dsp::FFT fft(order);
    juce::dsp::WindowingFunction<float> window((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> buffer((size_t) size * 2), previous((size_t) size / 2 + 1, 0.0f), flux((size_t) frames, 0.0f);
    for (int t = 0; t < frames; ++t)
    {
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        std::copy(x.begin() + t * hop, x.begin() + t * hop + size, buffer.begin());
        window.multiplyWithWindowingTable(buffer.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform(buffer.data(), true);
        float sum = 0.0f;
        for (int k = 0; k <= size / 2; ++k)
        {
            const float level = std::log1p(buffer[(size_t) k]);
            if (t > 0)
                sum += juce::jmax(0.0f, level - previous[(size_t) k]);
            previous[(size_t) k] = level;
        }
        flux[(size_t) t] = sum;
    }

    const float maxFlux = *std::max_element(flux.begin(), flux.end());
    if (maxFlux <= 0.0f)
        return {};
    std::vector<Onset> out;
    std::vector<float> local;
    for (int t = 1; t < frames; ++t)
    {
        const float v = flux[(size_t) t];
        if (v <= 1e-3f * maxFlux)
            continue;
        bool peak = true;
        for (int d = 1; d <= 3 && peak; ++d)
            peak = (t - d < 0 || v > flux[(size_t) (t - d)]) && (t + d >= frames || v >= flux[(size_t) (t + d)]);
        if (! peak)
            continue;
        local.assign(flux.begin() + juce::jmax(0, t - 10), flux.begin() + juce::jmin(frames, t + 11));
        std::nth_element(local.begin(), local.begin() + (long) local.size() / 2, local.end());
        if (v <= 1.5f * local[local.size() / 2])
            continue;

        // 窓の中で、短い区間のエネルギーが一番増えた所を頭の位置にする
        const int from = juce::jmax(block, t * hop - hop), to = juce::jmin(n - block, t * hop + size);
        int best = t * hop;
        double bestRise = -1.0, before = 0.0;
        for (int k = from - block; k < from; ++k)
            before += (double) x[(size_t) k] * x[(size_t) k];
        for (int s = from; s + block <= to; s += block)
        {
            double energy = 0.0;
            for (int k = s; k < s + block; ++k)
                energy += (double) x[(size_t) k] * x[(size_t) k];
            if (energy - before > bestRise)
            {
                bestRise = energy - before;
                best = s;
            }
            before = energy;
        }
        if (! out.empty() && out.back().sample >= best)
        {
            out.back().strength = juce::jmax(out.back().strength, v);
            continue;
        }
        out.push_back({ best, v });
    }
    float strongest = 0.0f;
    for (auto& o : out)
        strongest = juce::jmax(strongest, o.strength);
    for (auto& o : out)
        o.strength /= strongest;
    return out;
}

// 周期の位置：有声の区間ごとに、低域を通した波形の山を 1 周期ずつたどる
std::vector<int> findPitchMarks(const std::vector<float>& x, const std::vector<float>& f0, double fs, double hop)
{
    const int n = (int) x.size(), frames = (int) f0.size();
    // 前後から 1 次の低域フィルタをかけて（位相がずれない）、倍音の山を均す
    std::vector<float> low(x);
    const float a = (float) std::exp(-2.0 * juce::MathConstants<double>::pi * 1000.0 / fs);
    for (int pass = 0; pass < 2; ++pass)
    {
        float state = 0.0f;
        if (pass == 0)
            for (int i = 0; i < n; ++i)
                low[(size_t) i] = state = (1.0f - a) * low[(size_t) i] + a * state;
        else
            for (int i = n - 1; i >= 0; --i)
                low[(size_t) i] = state = (1.0f - a) * low[(size_t) i] + a * state;
    }
    const auto f0At = [&](int sample) {
        return f0[(size_t) juce::jlimit(0, frames - 1, (int) std::lround(sample / hop))];
    };
    const auto argmax = [&](int from, int to) {
        int best = from;
        for (int i = from; i < to; ++i)
            if (low[(size_t) i] > low[(size_t) best])
                best = i;
        return best;
    };

    std::vector<int> marks;
    for (int f = 0; f < frames;)
    {
        if (f0[(size_t) f] <= 0.0f)
        {
            ++f;
            continue;
        }
        int last = f;
        while (last + 1 < frames && f0[(size_t) last + 1] > 0.0f)
            ++last;
        const int start = juce::jlimit(0, n - 1, (int) std::lround(f * hop));
        const int end = juce::jlimit(0, n, (int) std::lround(last * hop) + 1);
        const int firstPeriod = (int) std::lround(fs / f0[(size_t) f]);
        f = last + 1;
        if (end - start < 2)
            continue;
        int mark = argmax(start, juce::jmin(end, start + juce::jmax(1, firstPeriod)));
        marks.push_back(mark);
        while (true)
        {
            const float hz = f0At(mark);
            if (hz <= 0.0f)
                break;
            const double period = fs / hz;
            const int expected = mark + (int) std::lround(period);
            const int width = juce::jmax(1, (int) std::lround(0.3 * period));
            const int from = expected - width, to = juce::jmin(end, expected + width + 1);
            if (from >= end || to <= from || from <= mark)
                break;
            mark = argmax(from, to);
            marks.push_back(mark);
        }
    }
    return marks;
}

// スペクトル包絡（WORLD の CheapTrick）。400 刻みずつ計算して dB の float にする（倍精度の大きな配列を持たない）
bool spectralEnvelope(const std::vector<float>& x, double fs, const std::vector<float>& f0, double framePeriodSec,
                      Analysis& out, const std::function<bool()>& shouldStop)
{
    CheapTrickOption option;
    const int rate = juce::roundToInt(fs);
    InitializeCheapTrickOption(rate, &option);
    const int n = (int) x.size(), frames = (int) f0.size();
    if (n < option.fft_size)
        return true;   // 短すぎる：包絡は持たない
    const int bins = option.fft_size / 2 + 1;
    out.envelopeBins = bins;
    out.envelopeDb.assign((size_t) frames * (size_t) bins, 0.0f);
    std::vector<double> in(x.begin(), x.end());
    constexpr int chunk = 400;
    std::vector<double> positions, f0Chunk, rows((size_t) chunk * (size_t) bins);
    std::vector<double*> rowPointers((size_t) chunk);
    for (int first = 0; first < frames; first += chunk)
    {
        if (shouldStop && shouldStop())
            return false;
        const int count = juce::jmin(chunk, frames - first);
        positions.resize((size_t) count);
        f0Chunk.resize((size_t) count);
        for (int i = 0; i < count; ++i)
        {
            positions[(size_t) i] = (first + i) * framePeriodSec;
            f0Chunk[(size_t) i] = f0[(size_t) (first + i)];
            rowPointers[(size_t) i] = rows.data() + (size_t) i * (size_t) bins;
        }
        CheapTrick(in.data(), n, rate, positions.data(), f0Chunk.data(), count, &option, rowPointers.data());
        for (int i = 0; i < count; ++i)
            for (int k = 0; k < bins; ++k)
                out.envelopeDb[(size_t) (first + i) * (size_t) bins + (size_t) k] =
                    (float) (10.0 * std::log10(juce::jmax(rowPointers[(size_t) i][k], 1e-12)));
    }
    return true;
}
// ピッチと、ピッチに頼る部分（周期の位置・包絡）。止めたら false
bool pitchParts(Analysis& a, PitchMethod method, const AnalysisSettings& settings, const std::function<bool()>& shouldStop)
{
    auto f0 = trackPitch(method, a.mono.data(), a.numSamples, a.sampleRate, settings.framePeriodSec, settings.f0Floor,
                         settings.f0Ceil, shouldStop);
    if (f0.empty() || (shouldStop && shouldStop()))
        return false;
    a.f0 = std::move(f0);
    a.pitchMethod = method;
    a.pitchMarks = findPitchMarks(a.mono, a.f0, a.sampleRate, a.sampleRate * settings.framePeriodSec);
    if (shouldStop && shouldStop())
        return false;
    a.envelopeBins = 0;
    a.envelopeDb.clear();
    return spectralEnvelope(a.mono, a.sampleRate, a.f0, settings.framePeriodSec, a, shouldStop);
}
} // namespace

AnalysisPtr analyse(const juce::AudioBuffer<float>& audio, double sampleRate, const AnalysisSettings& settings,
                    const std::function<bool()>& shouldStop)
{
    const auto stop = [&] { return shouldStop && shouldStop(); };
    auto a = std::make_shared<Analysis>();
    a->sampleRate = sampleRate;
    a->framePeriodSec = settings.framePeriodSec;
    a->numSamples = audio.getNumSamples();
    a->mono = mixToMono(audio);
    if (stop())
        return nullptr;

    if (! pitchParts(*a, settings.pitch, settings, shouldStop))
        return nullptr;
    a->loudnessDb = loudness(a->mono, a->frameCount(), sampleRate * settings.framePeriodSec);
    if (stop())
        return nullptr;
    a->onsets = detectOnsets(a->mono);
    if (stop())
        return nullptr;
    return a;
}

AnalysisPtr refinePitch(const Analysis& quick, PitchMethod method, const AnalysisSettings& settings,
                        const std::function<bool()>& shouldStop)
{
    auto a = std::make_shared<Analysis>(quick);
    if (! pitchParts(*a, method, settings, shouldStop))
        return nullptr;
    return a;
}

float representativePitch(const Analysis& a, int from, int to)
{
    if (a.f0.empty() || to <= from)
        return 0.0f;
    std::vector<float> logs;
    for (int f = a.frameAt(from); f <= a.frameAt(to - 1); ++f)
        if (a.f0[(size_t) f] > 0.0f)
            logs.push_back(std::log(a.f0[(size_t) f]));
    if (logs.empty())
        return 0.0f;
    std::nth_element(logs.begin(), logs.begin() + (long) logs.size() / 2, logs.end());
    return std::exp(logs[logs.size() / 2]);
}
} // namespace madizer
