#include <catch2/catch_test_macros.hpp>

#include "gui/PreLinks.h"

#include <set>

using namespace madizer::gui;

TEST_CASE("uids are unique across chains and new ones come after the largest")
{
    PreChain a, b;
    a.add(PreOp::normalize, PreStage::source);
    a.add(PreOp::fade, PreStage::source);
    b.add(PreOp::pitchFlatten, PreStage::slice);
    b.step(0).uid = 5;
    const std::vector<PreChain*> chains { &a, &b };

    prelinks::assignUids(chains);
    std::set<int> uids { a.step(0).uid, a.step(1).uid, b.step(0).uid };
    REQUIRE(uids.size() == 3);
    REQUIRE(uids.count(0) == 0);
    REQUIRE(b.step(0).uid == 5);
    REQUIRE(prelinks::newUid(chains) == *uids.rbegin() + 1);
    REQUIRE(prelinks::findUid(chains, 5) == &b.step(0));
    REQUIRE(prelinks::findUid(chains, 0) == nullptr);
}

TEST_CASE("editing a linked step copies its params to the other members only")
{
    PreChain a, b;
    a.add(PreOp::pitchFlatten, PreStage::slice);
    a.add(PreOp::pitchFlatten, PreStage::slice);
    b.add(PreOp::pitchFlatten, PreStage::slice);
    const std::vector<PreChain*> chains { &a, &b };
    prelinks::assignUids(chains);
    a.step(0).link = 1;
    b.step(0).link = 1;
    REQUIRE(prelinks::linkCount(chains, 1) == 2);
    REQUIRE(prelinks::linkCount(chains, 0) == 0);
    REQUIRE(prelinks::newLink(chains) == 2);

    a.step(0).params = juce::Array<juce::var> { 0.3 };
    prelinks::syncFrom(chains, a.step(0));
    REQUIRE(b.step(0).params == a.step(0).params);
    REQUIRE(a.step(1).params.isVoid());
}

TEST_CASE("a link with one member left is dropped")
{
    PreChain a;
    for (int i = 0; i < 3; ++i)
        a.add(PreOp::normalize, PreStage::source);
    a.step(0).link = 1;
    a.step(1).link = 1;
    a.step(2).link = 2;
    prelinks::dropLonely({ &a });
    REQUIRE(a.step(0).link == 1);
    REQUIRE(a.step(1).link == 1);
    REQUIRE(a.step(2).link == 0);
}

TEST_CASE("pasting linked joins the source, or a shared orphan link when the source is gone")
{
    PreChain a;
    a.add(PreOp::normalize, PreStage::source);
    a.step(0).uid = 4;
    const std::vector<PreChain*> chains { &a };

    PreClipboard clip;
    clip.has = true;
    clip.step = a.step(0);
    clip.sourceUid = 4;
    const int link = prelinks::linkForPaste(chains, clip);
    REQUIRE(link != 0);
    REQUIRE(a.step(0).link == link);
    REQUIRE(prelinks::linkForPaste(chains, clip) == link);

    PreClipboard gone;
    gone.has = true;
    gone.sourceUid = 99;
    const int orphan = prelinks::linkForPaste(chains, gone);
    REQUIRE(orphan != 0);
    REQUIRE(orphan != link);
    REQUIRE(gone.orphanLink == orphan);
    REQUIRE(prelinks::linkForPaste(chains, gone) == orphan);
}
