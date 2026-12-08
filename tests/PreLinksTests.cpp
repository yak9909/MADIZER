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

    int next = 1;
    prelinks::assignUids(chains, next);
    std::set<int> uids { a.step(0).uid, a.step(1).uid, b.step(0).uid };
    REQUIRE(uids.size() == 3);
    REQUIRE(uids.count(0) == 0);
    REQUIRE(b.step(0).uid == 5);
    REQUIRE(prelinks::newUid(chains) == *uids.rbegin() + 1);
    REQUIRE(prelinks::findUid(chains, 5) == &b.step(0));
    REQUIRE(prelinks::findUid(chains, 0) == nullptr);

    // 番号は戻らない：最大の処理を消してから足しても、消した番号は使わない
    const int removed = b.step(0).uid;
    b.remove(0);
    b.add(PreOp::fade, PreStage::slice);
    prelinks::assignUids(chains, next);
    REQUIRE(b.step(0).uid > removed);
}

TEST_CASE("editing a linked step copies its params to the other members only")
{
    PreChain a, b;
    a.add(PreOp::pitchFlatten, PreStage::slice);
    a.add(PreOp::pitchFlatten, PreStage::slice);
    b.add(PreOp::pitchFlatten, PreStage::slice);
    const std::vector<PreChain*> chains { &a, &b };
    int next = 1;
    prelinks::assignUids(chains, next);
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

TEST_CASE("pasting linked joins the source only when it is still there and the same process")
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

    PreClipboard gone = clip;
    gone.sourceUid = 99;
    REQUIRE(prelinks::linkForPaste(chains, gone) == 0);

    PreClipboard otherOp = clip;
    otherOp.step.op = PreOp::fade;   // 同じ番号でも別の処理なら元とみなさない
    REQUIRE(prelinks::pasteSource(chains, otherOp) == nullptr);
    REQUIRE(prelinks::linkForPaste(chains, otherOp) == 0);
}
