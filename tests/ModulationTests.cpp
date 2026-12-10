#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "gui/AbSlots.h"
#include "gui/ModMatrix.h"

using namespace madizer::gui;
using Catch::Matchers::WithinAbs;

TEST_CASE("dropping a source on a knob connects it once with the default amount (09 section 3.4)")
{
    ModMatrix m;
    REQUIRE(m.connect("ENV 2", "layer.shift"));
    REQUIRE_FALSE(m.connect("ENV 2", "layer.shift"));   // 同じ組は 1 つだけ
    REQUIRE(m.connect("LFO 1", "layer.shift"));        // 1 つのつまみに複数のソース
    REQUIRE(m.linksTo("layer.shift").size() == 2);
    REQUIRE_THAT(m.find("ENV 2", "layer.shift")->amount, WithinAbs(ModMatrix::defaultAmount, 1e-9));
}

TEST_CASE("a source cannot modulate its own knobs")
{
    ModMatrix m;
    REQUIRE_FALSE(m.connect("LFO 2", "lfo2.rate"));
    REQUIRE(m.connect("LFO 1", "lfo2.rate"));
    REQUIRE_FALSE(m.connect("ENV 3", "env3.attack"));
}

TEST_CASE("amount is limited to -100 .. +100 percent and links can be removed")
{
    ModMatrix m;
    m.connect("MACRO 1", "master.volume");
    m.setAmount("MACRO 1", "master.volume", 3.0);
    REQUIRE_THAT(m.find("MACRO 1", "master.volume")->amount, WithinAbs(1.0, 1e-9));
    m.setAmount("MACRO 1", "master.volume", -3.0);
    REQUIRE_THAT(m.find("MACRO 1", "master.volume")->amount, WithinAbs(-1.0, 1e-9));

    m.connect("LFO 1", "master.volume");
    m.remove("MACRO 1", "master.volume");
    REQUIRE(m.linksTo("master.volume").size() == 1);
    m.removeAllTo("master.volume");
    REQUIRE(m.all().empty());
}

TEST_CASE("the ring shows the range the value moves through")
{
    ModLink link { "LFO 1", "x", 0.3 };
    auto r = ModMatrix::sweep(0.5, link);              // 片側：値から量のぶんだけ
    REQUIRE_THAT(r.getStart(), WithinAbs(0.5, 1e-9));
    REQUIRE_THAT(r.getEnd(), WithinAbs(0.8, 1e-9));

    link.amount = -0.3;
    r = ModMatrix::sweep(0.5, link);                   // マイナスは下へ
    REQUIRE_THAT(r.getStart(), WithinAbs(0.2, 1e-9));

    link.bipolar = true;
    r = ModMatrix::sweep(0.5, link);                   // 両側：上下に同じだけ
    REQUIRE_THAT(r.getStart(), WithinAbs(0.2, 1e-9));
    REQUIRE_THAT(r.getEnd(), WithinAbs(0.8, 1e-9));

    link.amount = 0.9;
    r = ModMatrix::sweep(0.5, link);                   // 範囲の外には出さない
    REQUIRE_THAT(r.getStart(), WithinAbs(0.0, 1e-9));
    REQUIRE_THAT(r.getEnd(), WithinAbs(1.0, 1e-9));

    link.bypass = true;
    REQUIRE(ModMatrix::sweep(0.5, link).isEmpty());
}

TEST_CASE("links survive a round trip through var (A/B)")
{
    ModMatrix m;
    m.connect("ENV 2", "layer.shift", -0.25);
    m.find("ENV 2", "layer.shift")->bipolar = true;
    ModMatrix copy;
    copy.fromVar(m.toVar());
    REQUIRE(copy.all().size() == 1);
    REQUIRE(copy.find("ENV 2", "layer.shift")->bipolar);
    REQUIRE_THAT(copy.find("ENV 2", "layer.shift")->amount, WithinAbs(-0.25, 1e-9));
}

TEST_CASE("A/B keeps two states and B starts as a copy of A (10 section 3.9)")
{
    AbSlots ab;
    REQUIRE(ab.getActive() == 0);

    // 初めて B を開くと、A と同じ状態から始まる
    REQUIRE(ab.switchTo(1, juce::var(1)) == juce::var(1));
    REQUIRE(ab.getActive() == 1);

    // B で変えてから A に戻ると A の状態、もう一度 B で B の状態
    REQUIRE(ab.switchTo(0, juce::var(2)) == juce::var(1));
    REQUIRE(ab.switchTo(1, juce::var(1)) == juce::var(2));
}

TEST_CASE("copy on A and paste on B copies A to B")
{
    AbSlots ab;
    REQUIRE_FALSE(ab.canPaste());
    ab.copy(juce::var(10));                 // A で COPY
    ab.switchTo(1, juce::var(10));
    REQUIRE(ab.canPaste());
    REQUIRE(ab.paste() == juce::var(10));   // B で PASTE
    REQUIRE(ab.switchTo(0, juce::var(10)) == juce::var(10));
    REQUIRE(ab.switchTo(1, juce::var(10)) == juce::var(10));
}

TEST_CASE("a matrix row can change its source and destination, but not into a duplicate or a self link")
{
    ModMatrix m;
    m.connect("LFO 1", "layer1.shift");
    m.connect("ENV 2", "layer1.pan");
    REQUIRE(m.size() == 2);

    REQUIRE(m.relink(0, "MACRO 3", "layer1.shift"));
    REQUIRE(m.at(0)->source == "MACRO 3");
    REQUIRE_FALSE(m.relink(0, "ENV 2", "layer1.pan"));    // 2 行目と同じ組
    REQUIRE_FALSE(m.relink(1, "LFO 2", "lfo2.rate"));     // 自分を動かす
    REQUIRE_FALSE(m.relink(5, "LFO 2", "layer1.vol"));    // ない行
    REQUIRE(m.at(1)->source == "ENV 2");
    REQUIRE(m.relink(1, "ENV 2", "layer1.pan"));          // 同じ値のままは変えてよい

    m.removeAt(0);
    REQUIRE(m.size() == 1);
    REQUIRE(m.at(0)->target == "layer1.pan");
    m.removeAt(3);
    REQUIRE(m.size() == 1);
    REQUIRE(m.at(1) == nullptr);
}
