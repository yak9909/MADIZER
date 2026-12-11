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
