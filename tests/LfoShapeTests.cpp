#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "gui/LfoShape.h"

using namespace madizer::gui;
using Catch::Matchers::WithinAbs;

TEST_CASE("the sine preset is close to a sine (D-070)")
{
    const auto s = LfoShape::preset(LfoShape::sine);
    for (int i = 0; i <= 40; ++i)
    {
        const double phase = i / 40.0;
        INFO(phase);
        REQUIRE_THAT(s.valueAt(phase), WithinAbs(0.5 + 0.5 * std::sin(juce::MathConstants<double>::twoPi * phase), 0.03));
    }
}

TEST_CASE("presets have their edge points at 0 and 1")
{
    for (int kind = 0; kind < LfoShape::presetNames().size(); ++kind)
    {
        const auto s = LfoShape::preset(kind);
        INFO(kind);
        REQUIRE(s.numPoints() >= 2);
        REQUIRE(s.point(0).x == 0.0);
        REQUIRE(s.point(s.numPoints() - 1).x == 1.0);
    }
    // 矩形は同じ x に 2 つの点を置いて段にする
    const auto sq = LfoShape::preset(LfoShape::square);
    REQUIRE(sq.valueAt(0.25) == 1.0);
    REQUIRE(sq.valueAt(0.75) == 0.0);
}

TEST_CASE("curve power bends a segment, zero is a straight line")
{
    REQUIRE_THAT(LfoShape::curve(0.5, 0.0), WithinAbs(0.5, 1e-9));
    REQUIRE(LfoShape::curve(0.5, -3.0) > 0.5);   // マイナス：始めに速く進む
    REQUIRE(LfoShape::curve(0.5, 3.0) < 0.5);    // プラス：終わりに速く進む
    REQUIRE_THAT(LfoShape::curve(1.0, 5.0), WithinAbs(1.0, 1e-9));

    auto s = LfoShape::preset(LfoShape::sawUp);
    s.setPower(0, 50.0);
    REQUIRE(s.power(0) == LfoShape::maxPower);
}

TEST_CASE("adding, moving and removing points")
{
    auto s = LfoShape::preset(LfoShape::sawUp);   // (0,0) - (1,1)
    const int i = s.addPoint(0.5, 0.9);
    REQUIRE(i == 1);
    REQUIRE(s.numPoints() == 3);
    REQUIRE_THAT(s.valueAt(0.5), WithinAbs(0.9, 1e-9));

    s.movePoint(1, 2.0, -1.0);                      // 隣の点を越えず、0〜1 に収める
    REQUIRE(s.point(1).x == 1.0);
    REQUIRE(s.point(1).y == 0.0);
    s.movePoint(0, 0.4, 0.3);                       // 両端は x を動かさない
    REQUIRE(s.point(0).x == 0.0);
    REQUIRE(s.point(0).y == 0.3);

    REQUIRE_FALSE(s.removePoint(0));
    REQUIRE_FALSE(s.removePoint(2));
    REQUIRE(s.removePoint(1));
    REQUIRE(s.numPoints() == 2);
}

TEST_CASE("snapping to the grid and a round trip through var")
{
    REQUIRE_THAT(LfoShape::snap(0.27, 4), WithinAbs(0.25, 1e-9));
    REQUIRE_THAT(LfoShape::snap(0.27, 0), WithinAbs(0.27, 1e-9));

    auto s = LfoShape::preset(LfoShape::triangle);
    s.addPoint(0.6, 0.2);
    s.setPower(1, 2.5);
    LfoShape copy;
    copy.fromVar(s.toVar());
    REQUIRE(copy == s);
}
