#include <catch2/catch_test_macros.hpp>

#include "gui/PreChain.h"

using namespace madizer::gui;

namespace
{
std::vector<PreOp> opsOf(const PreChain& c)
{
    std::vector<PreOp> ops;
    for (int i = 0; i < c.size(); ++i)
        ops.push_back(c.step(i).op);
    return ops;
}
} // namespace

TEST_CASE("a chain only accepts the processes allowed for its stage")
{
    PreChain c;
    REQUIRE_FALSE(c.add(PreOp::pitchFlatten, PreStage::source));
    REQUIRE(c.add(PreOp::pitchFlatten, PreStage::slice));
    REQUIRE_FALSE(c.add(PreOp::dcRemove, PreStage::slice));
    REQUIRE(c.size() == 1);
}

TEST_CASE("adding, moving, toggling and removing steps")
{
    PreChain c;
    REQUIRE(c.add(PreOp::normalize, PreStage::source));
    REQUIRE(c.add(PreOp::reverse, PreStage::source));
    REQUIRE(c.add(PreOp::fade, PreStage::source));

    c.move(2, 0);
    REQUIRE(opsOf(c) == std::vector<PreOp> { PreOp::fade, PreOp::normalize, PreOp::reverse });

    c.move(0, 99); // 範囲の外は末尾へ
    REQUIRE(opsOf(c) == std::vector<PreOp> { PreOp::normalize, PreOp::reverse, PreOp::fade });

    c.setEnabled(1, false);
    REQUIRE_FALSE(c.step(1).enabled);

    c.remove(0);
    REQUIRE(opsOf(c) == std::vector<PreOp> { PreOp::reverse, PreOp::fade });
}

TEST_CASE("a chain survives a round trip through var")
{
    PreChain c;
    c.add(PreOp::harmonicEq, PreStage::source);
    c.step(0).params = juce::Array<juce::var> { 1.0, -3.0 };
    c.step(0).uid = 7;
    c.step(0).link = 3;
    c.add(PreOp::normalize, PreStage::source);
    c.setEnabled(1, false);

    PreChain d;
    d.fromVar(c.toVar());
    REQUIRE(d.size() == 2);
    REQUIRE(d.step(0).op == PreOp::harmonicEq);
    REQUIRE(d.step(0).enabled);
    REQUIRE(d.step(0).params == c.step(0).params);
    REQUIRE(d.step(0).uid == 7);
    REQUIRE(d.step(0).link == 3);
    REQUIRE(d.step(1).uid == 0);
    REQUIRE(d.step(1).link == 0);
    REQUIRE(d.step(1).op == PreOp::normalize);
    REQUIRE_FALSE(d.step(1).enabled);
}

TEST_CASE("inserting a step puts it between rows, or at the end when out of range")
{
    PreChain c;
    c.add(PreOp::normalize, PreStage::source);
    c.add(PreOp::fade, PreStage::source);
    c.insert(1, { PreOp::reverse, true, {} });
    REQUIRE(opsOf(c) == std::vector<PreOp> { PreOp::normalize, PreOp::reverse, PreOp::fade });
    c.insert(99, { PreOp::breath, true, {} });
    REQUIRE(opsOf(c).back() == PreOp::breath);
    REQUIRE(isAllowed(PreOp::dcRemove, PreStage::source));
    REQUIRE_FALSE(isAllowed(PreOp::dcRemove, PreStage::slice));
}

TEST_CASE("every process has a display name")
{
    REQUIRE(preOpName(PreOp::dcRemove) == "DC Remove");
    REQUIRE(preOpName(PreOp::pitchFlatten) == "Pitch Flatten");
    REQUIRE(allowedOps(PreStage::source).size() == 7);
    REQUIRE(allowedOps(PreStage::slice).size() == 7);
}
