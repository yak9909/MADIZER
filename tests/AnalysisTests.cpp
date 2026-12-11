// 解析（02）のテスト。作った音で、解析の結果が合っているかを見る
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "TestSignals.h"
#include "core/PitchTracking.h"

using namespace madizer;
using namespace testsignals;

namespace
{
constexpr double framePeriod = 0.005;

std::vector<float> track(PitchMethod method, const std::vector<float>& x, double fs)
{
    return trackPitch(method, x.data(), (int) x.size(), fs, framePeriod, 50.0, 1100.0);
}
} // namespace

TEST_CASE("pitch trackers follow a 220 Hz sawtooth")
{
    const auto method = GENERATE(PitchMethod::harvest, PitchMethod::yin);
    const double fs = GENERATE(44100.0, 48000.0);
    const auto x = sawtooth(220.0, 1.0, fs);
    const auto f0 = track(method, x, fs);
    REQUIRE(f0.size() == (size_t) ((double) x.size() / (fs * framePeriod)) + 1);
    REQUIRE(voicedMedian(f0) == Catch::Approx(220.0).epsilon(0.01));
    REQUIRE(voicedRatio(f0) >= 0.9);
}

TEST_CASE("Harvest is run in pieces without seams and can be stopped between them")
{
    // 2 秒ごとの区切りをまたぐ素材：区切りの前後でも高さを取り違えない
    const double fs = 44100.0;
    const auto x = join({ sawtooth(220.0, 2.0, fs), sawtooth(330.0, 3.0, fs) });
    const auto f0 = track(PitchMethod::harvest, x, fs);
    for (size_t i = 0; i < f0.size(); ++i)
    {
        const double t = (double) i * framePeriod;
        if (t < 0.05 || t > 4.95 || std::abs(t - 2.0) < 0.05)
            continue;
        const double truth = t < 2.0 ? 220.0 : 330.0;
        INFO("t = " << t);
        REQUIRE(f0[i] == Catch::Approx(truth).epsilon(0.02));
    }

    int calls = 0;
    const auto stopped = trackPitch(PitchMethod::harvest, x.data(), (int) x.size(), fs, framePeriod, 50.0, 1100.0,
                                    [&calls] { return ++calls > 1; });
    REQUIRE(stopped.empty());
    REQUIRE(calls == 2);
}

TEST_CASE("pitch trackers mark noise as unvoiced")
{
    const auto method = GENERATE(PitchMethod::harvest, PitchMethod::yin);
    const auto x = noise(1.0, 44100.0);
    REQUIRE(voicedRatio(track(method, x, 44100.0)) < 0.2);
}

TEST_CASE("pitch trackers follow vibrato")
{
    const auto method = GENERATE(PitchMethod::harvest, PitchMethod::yin);
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs, 50.0, 5.0);
    const auto f0 = track(method, x, fs);
    int good = 0, counted = 0;
    for (size_t i = 0; i < f0.size(); ++i)
    {
        const double t = (double) i * framePeriod;
        if (t < 0.1 || t > 0.9)
            continue;
        ++counted;
        const double truth = 220.0 * std::pow(2.0, 50.0 / 1200.0 * std::sin(6.283185307179586 * 5.0 * t));
        if (f0[i] > 0.0f && std::abs(12.0 * std::log2(f0[i] / truth)) < 1.0)
            ++good;
    }
    REQUIRE((double) good / (double) counted >= 0.9);
}

// ---- 解析の本体（Task 2） ----
#include "core/Analysis.h"
#include "core/LoopCandidates.h"

namespace
{
juce::AudioBuffer<float> bufferOf(const std::vector<float>& x, int channels = 1)
{
    juce::AudioBuffer<float> b(channels, (int) x.size());
    for (int c = 0; c < channels; ++c)
        b.copyFrom(c, 0, x.data(), (int) x.size());
    return b;
}

AnalysisPtr analyseSignal(const std::vector<float>& x, double fs, int channels = 1)
{
    return analyse(bufferOf(x, channels), fs, AnalysisSettings {});
}

int medianGap(const std::vector<int>& marks)
{
    std::vector<int> gaps;
    for (size_t i = 1; i < marks.size(); ++i)
        gaps.push_back(marks[i] - marks[i - 1]);
    std::nth_element(gaps.begin(), gaps.begin() + (long) gaps.size() / 2, gaps.end());
    return gaps[gaps.size() / 2];
}
} // namespace

TEST_CASE("analysis of a sawtooth")
{
    const double fs = GENERATE(44100.0, 48000.0);
    const int channels = GENERATE(1, 2);
    const auto a = analyseSignal(sawtooth(220.0, 1.0, fs), fs, channels);
    REQUIRE(a != nullptr);
    REQUIRE(a->numSamples == (int) fs);
    REQUIRE(a->mono.size() == (size_t) a->numSamples);
    REQUIRE(a->frameCount() == (int) a->f0.size());
    REQUIRE(a->loudnessDb.size() == a->f0.size());
    REQUIRE(a->envelopeBins > 0);
    REQUIRE(a->envelopeDb.size() == (size_t) a->envelopeBins * a->f0.size());
    REQUIRE(a->pitchMarks.size() > 150);
    REQUIRE((double) medianGap(a->pitchMarks) == Catch::Approx(fs / 220.0).epsilon(0.02));
    REQUIRE(a->f0At(a->numSamples / 2) == Catch::Approx(220.0).epsilon(0.01));
}

TEST_CASE("onsets are found at note starts")
{
    const double fs = 44100.0;
    const auto x = join({ silence(0.3, fs), sawtooth(220.0, 0.3, fs), silence(0.3, fs), sawtooth(330.0, 0.3, fs, 0.0, 5.0, 0.8f) });
    const auto a = analyseSignal(x, fs);
    REQUIRE(a->onsets.size() >= 2);
    auto sorted = a->onsets;
    std::sort(sorted.begin(), sorted.end(), [](const Onset& l, const Onset& r) { return l.strength > r.strength; });
    std::vector<int> top { sorted[0].sample, sorted[1].sample };
    std::sort(top.begin(), top.end());
    REQUIRE(std::abs(top[0] - (int) (0.3 * fs)) <= (int) (0.01 * fs));
    REQUIRE(std::abs(top[1] - (int) (0.9 * fs)) <= (int) (0.01 * fs));
    REQUIRE(sorted[0].strength == Catch::Approx(1.0f));
    for (size_t i = 1; i < a->onsets.size(); ++i)
        REQUIRE(a->onsets[i - 1].sample < a->onsets[i].sample);
}

TEST_CASE("representative pitch is the median of voiced frames")
{
    const double fs = 44100.0;
    const auto a = analyseSignal(join({ sawtooth(220.0, 0.5, fs), sawtooth(330.0, 0.5, fs), silence(0.5, fs) }), fs);
    REQUIRE(representativePitch(*a, 0, (int) (0.5 * fs)) == Catch::Approx(220.0).epsilon(0.01));
    REQUIRE(representativePitch(*a, (int) (0.5 * fs), (int) (1.0 * fs)) == Catch::Approx(330.0).epsilon(0.01));
    REQUIRE(representativePitch(*a, (int) (1.1 * fs), (int) (1.5 * fs)) == 0.0f);
}

TEST_CASE("loop candidates fit the period")
{
    const double fs = 44100.0;
    const double period = fs / 220.0;
    const auto a = analyseSignal(sawtooth(220.0, 1.0, fs), fs);
    const int from = (int) (0.2 * fs), to = (int) (0.8 * fs);
    const auto list = findLoopCandidates(*a, from, to);
    REQUIRE(! list.empty());
    REQUIRE(list.size() <= 16);
    REQUIRE(list.front().score > 0.8f);
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& c = list[i];
        INFO("candidate " << i);
        REQUIRE(c.start >= from);
        REQUIRE(c.end <= to);
        REQUIRE(c.cycles >= 1);
        REQUIRE(std::abs((double) (c.end - c.start) - c.cycles * period) <= 3.0 + 0.005 * c.cycles * period);
        if (i > 0)
            REQUIRE(list[i - 1].score >= c.score);
        for (size_t j = 0; j < i; ++j)
        {
            const bool near = std::abs(list[j].start - c.start) < 2.0 * period
                              && std::abs((list[j].end - list[j].start) - (c.end - c.start)) < period;
            REQUIRE_FALSE(near);
        }
    }
}

TEST_CASE("loop candidates in unvoiced noise use zero crossings")
{
    const double fs = 44100.0;
    const auto a = analyseSignal(noise(1.0, fs), fs);
    const auto list = findLoopCandidates(*a, (int) (0.2 * fs), (int) (0.8 * fs));
    REQUIRE(! list.empty());
    for (const auto& c : list)
    {
        REQUIRE(c.cycles == 0);
        for (const int p : { c.start, c.end })
        {
            REQUIRE(a->mono[(size_t) p - 1] < 0.0f);
            REQUIRE(a->mono[(size_t) p] >= 0.0f);
        }
    }
}

TEST_CASE("analysis survives silence and tiny input")
{
    for (const auto& x : { silence(1.0, 44100.0), std::vector<float>(10, 0.1f) })
    {
        const auto a = analyseSignal(x, 44100.0);
        REQUIRE(a != nullptr);
        REQUIRE(voicedRatio(a->f0) == 0.0);
        REQUIRE(a->pitchMarks.empty());
        REQUIRE(findLoopCandidates(*a, 0, a->numSamples).empty());
        REQUIRE(representativePitch(*a, 0, a->numSamples) == 0.0f);
    }
}

TEST_CASE("analysis stops when asked")
{
    const auto x = sawtooth(220.0, 1.0, 44100.0);
    REQUIRE(analyse(bufferOf(x), 44100.0, AnalysisSettings {}, [] { return true; }) == nullptr);
}

TEST_CASE("refining the pitch replaces only the pitch parts")
{
    const double fs = 44100.0;
    const auto x = join({ silence(0.2, fs), sawtooth(220.0, 0.8, fs) });
    const auto quick = analyseSignal(x, fs);
    REQUIRE(quick->pitchMethod == PitchMethod::yin);
    const auto fine = refinePitch(*quick, PitchMethod::harvest, AnalysisSettings {});
    REQUIRE(fine != nullptr);
    REQUIRE(fine->pitchMethod == PitchMethod::harvest);
    REQUIRE(fine->f0 == track(PitchMethod::harvest, x, fs));
    REQUIRE(fine->onsets.size() == quick->onsets.size());
    REQUIRE(fine->loudnessDb == quick->loudnessDb);
    REQUIRE(fine->envelopeDb.size() == quick->envelopeDb.size());
    REQUIRE(! fine->pitchMarks.empty());
    REQUIRE(refinePitch(*quick, PitchMethod::harvest, AnalysisSettings {}, [] { return true; }) == nullptr);
}
