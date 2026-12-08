#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "gui/PreProcess.h"

#include <algorithm>

using namespace madizer::gui;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr float from = 0.30f, to = 0.46f;

// 範囲の中の値の振れ幅（最大 - 最小）
template <typename F>
float swing(F&& f)
{
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i <= 64; ++i)
    {
        const float v = f(from + (to - from) * (float) i / 64.0f);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    return hi - lo;
}
} // namespace

TEST_CASE("center 0 and drift 0 leave the pitch as it is")
{
    for (float t : { 0.30f, 0.34f, 0.38f, 0.42f, 0.46f })
    {
        INFO(t);
        REQUIRE_THAT(pitchflatten::smoothed(t, from, to, 0.0f, 0.0f), WithinAbs(pitchflatten::samplePitch(t), 1e-4));
    }
}

TEST_CASE("center 1 flattens the pitch to the region's mean")
{
    REQUIRE(swing([](float t) { return pitchflatten::smoothed(t, from, to, 1.0f, 0.0f); }) < 1e-4f);
    REQUIRE(swing([](float t) { return pitchflatten::smoothed(t, from, to, 1.0f, 1.0f); }) < 1e-4f);
}

TEST_CASE("drift reduces only the slow part")
{
    const float original = swing([](float t) { return pitchflatten::samplePitch(t); });
    const float drifted = swing([](float t) { return pitchflatten::smoothed(t, from, to, 0.0f, 1.0f); });
    REQUIRE(drifted < original);
    REQUIRE(drifted > 0.05f); // ビブラートは残る
}

TEST_CASE("pitch flatten params survive a round trip through var")
{
    pitchflatten::Params p;
    REQUIRE(p.center == 0.8f);
    REQUIRE(p.drift == 0.8f);
    p.center = 0.25f;
    p.drift = 0.5f;
    pitchflatten::Params q;
    q.fromVar(p.toVar());
    REQUIRE(q.center == 0.25f);
    REQUIRE(q.drift == 0.5f);
}

TEST_CASE("harmonic gains stay within -24..+12 dB and reset to 0")
{
    harmoniceq::Gains g;
    g.set(0, 50.0f);
    REQUIRE(g.db[0] == 12.0f);
    g.set(31, -99.0f);
    REQUIRE(g.db[31] == -24.0f);
    g.set(40, 3.0f); // 範囲外の番号は何もしない
    g.set(-1, 3.0f);
    g.set(5, -6.0f);

    harmoniceq::Gains h;
    h.fromVar(g.toVar());
    REQUIRE(h.db == g.db);

    g.reset(0);
    REQUIRE(g.db[0] == 0.0f);
    g.resetAll();
    REQUIRE(g.db[31] == 0.0f);
    REQUIRE(g.db[5] == 0.0f);
}
