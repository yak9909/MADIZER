#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "gui/EnvScale.h"

using namespace madizer::gui::envscale;
using Catch::Matchers::WithinAbs;

TEST_CASE("tick step is 1, 2 or 5 times a power of ten and gives 4 to 10 ticks (10 section 3.8)")
{
    REQUIRE_THAT(tickStep(1000.0), WithinAbs(100.0, 1e-9));
    REQUIRE_THAT(tickStep(3000.0), WithinAbs(500.0, 1e-9));
    REQUIRE_THAT(tickStep(50.0), WithinAbs(5.0, 1e-9));
    REQUIRE_THAT(tickStep(20000.0), WithinAbs(2000.0, 1e-9));

    for (double visible : { 50.0, 73.0, 180.0, 999.0, 1234.0, 7000.0, 20000.0 })
    {
        const double ticks = visible / tickStep(visible);
        INFO(visible);
        REQUIRE(ticks >= 4.0);
        REQUIRE(ticks <= 10.0);
    }
}

TEST_CASE("a narrow graph asks for fewer ticks so the labels do not overlap")
{
    for (double visible : { 50.0, 73.0, 999.0, 1234.0, 20000.0 })
    {
        INFO(visible);
        REQUIRE(visible / tickStep(visible, 4) <= 4.0 + 1e-9);
        REQUIRE(visible / tickStep(visible, 4) >= 1.6);
    }
}

TEST_CASE("time labels use ms below one second and s from one second")
{
    REQUIRE(formatTime(0.0) == "0");
    REQUIRE(formatTime(250.0) == "250 ms");
    REQUIRE(formatTime(1000.0) == "1 s");
    REQUIRE(formatTime(1500.0) == "1.5 s");
    REQUIRE(formatTime(12.5) == "12.5 ms");
}

TEST_CASE("zoom is limited to 50 ms .. 20 s")
{
    REQUIRE(clampVisible(10.0) == 50.0);
    REQUIRE(clampVisible(800.0) == 800.0);
    REQUIRE(clampVisible(60000.0) == 20000.0);
}

TEST_CASE("sustain width depends on the lock state")
{
    const Adsr env { 100.0, 200.0, 0.5, 300.0 };
    // 固定の縮尺：表示している時間の 20%
    REQUIRE_THAT(sustainWidth(false, 2000.0, env), WithinAbs(400.0, 1e-9));
    // 自動：A・D・R の合計の 25%（最低 50 ms）
    REQUIRE_THAT(sustainWidth(true, 2000.0, env), WithinAbs(150.0, 1e-9));
    REQUIRE_THAT(sustainWidth(true, 2000.0, Adsr { 1.0, 1.0, 0.5, 1.0 }), WithinAbs(50.0, 1e-9));
}

TEST_CASE("fit duration contains the whole envelope with a margin")
{
    const Adsr env { 100.0, 200.0, 0.5, 300.0 };
    const double whole = 100.0 + 200.0 + sustainWidth(true, 0.0, env) + 300.0;
    REQUIRE(fitVisible(env) > whole);
    REQUIRE(fitVisible(env) < whole * 1.2);
    REQUIRE(fitVisible(Adsr { 0.0, 0.0, 1.0, 0.0 }) >= 50.0);
}

TEST_CASE("segment curves bend A, D and R like the LFO segments (D-077)")
{
    Adsr env { 100.0, 200.0, 0.5, 300.0 };
    // 直線：真ん中は始まりと終わりの真ん中
    REQUIRE_THAT(segmentValue(env, 0, 0.5), WithinAbs(0.5, 1e-9));
    REQUIRE_THAT(segmentValue(env, 1, 0.5), WithinAbs(0.75, 1e-9));
    REQUIRE_THAT(segmentValue(env, 2, 0.5), WithinAbs(0.25, 1e-9));
    // 端はカーブにかかわらず決まった高さ
    setCurve(env, 1, 4.0);
    REQUIRE_THAT(segmentValue(env, 1, 0.0), WithinAbs(1.0, 1e-9));
    REQUIRE_THAT(segmentValue(env, 1, 1.0), WithinAbs(0.5, 1e-9));
    // プラス：終わりに速く進む（LfoShape::curve と同じ）ので、下がる区間の真ん中は直線より高い
    REQUIRE(segmentValue(env, 1, 0.5) > 0.75);
    REQUIRE_THAT(segmentValue(env, 1, 0.5), WithinAbs(1.0 - 0.5 * madizer::gui::LfoShape::curve(0.5, 4.0), 1e-9));
    // ほかの区間は変わらない。範囲は LFO と同じ ±maxPower
    REQUIRE(env.attackCurve == 0.0);
    REQUIRE(env.releaseCurve == 0.0);
    setCurve(env, 2, 99.0);
    REQUIRE(env.releaseCurve == madizer::gui::LfoShape::maxPower);
}
