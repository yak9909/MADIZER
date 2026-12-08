#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "gui/SampleModel.h"

using namespace madizer::gui;
using Catch::Matchers::WithinAbs;

TEST_CASE("slicing with None makes one region over the whole sample (normal sampler, 04 section 3.2)")
{
    SampleModel model;
    model.reslice(SampleModel::none);
    REQUIRE(model.size() == 1);
    REQUIRE(model.isWhole());
    REQUIRE_THAT(model.region(0).start, WithinAbs(0.0, 1e-6));
    REQUIRE_THAT(model.region(0).end, WithinAbs(1.0, 1e-6));
    REQUIRE(model.getSelected() == 0);
}

TEST_CASE("equal slicing gives contiguous regions")
{
    SampleModel model;
    model.reslice(SampleModel::equal);
    REQUIRE(model.size() == 8);
    REQUIRE_FALSE(model.isWhole());
    for (int i = 0; i + 1 < model.size(); ++i)
        REQUIRE_THAT(model.region(i).end, WithinAbs(model.region(i + 1).start, 1e-6));
    REQUIRE_THAT(model.region(7).end, WithinAbs(1.0, 1e-6));
}

TEST_CASE("the play start cursor stays inside its region (Q-419)")
{
    SampleModel model;
    model.reslice(SampleModel::equal);
    const auto& r = model.region(2);
    model.setPlayStart(2, 0.0f);
    REQUIRE_THAT(model.region(2).playStart, WithinAbs(r.start, 1e-6));
    model.setPlayStart(2, 0.99f);
    REQUIRE(model.region(2).playStart < r.end);
    model.setPlayStart(2, (r.start + r.end) * 0.5f);
    REQUIRE_THAT(model.region(2).playStart, WithinAbs((r.start + r.end) * 0.5f, 1e-6));
}

TEST_CASE("dragging a loop orders and clamps it and makes the loop manual (04 section 3.2.5)")
{
    SampleModel model;
    model.reslice(SampleModel::none);
    model.setLoop(0, 0.8f, 0.3f);   // 右から左へドラッグしても順に並べる
    REQUIRE_THAT(model.region(0).settings.loopStart, WithinAbs(0.3, 1e-6));
    REQUIRE_THAT(model.region(0).settings.loopEnd, WithinAbs(0.8, 1e-6));
    REQUIRE(model.region(0).settings.loop == SliceSettings::loopManual);

    model.reslice(SampleModel::equal);
    model.setLoop(1, -1.0f, 5.0f);  // 範囲の外は範囲の端にそろえる
    REQUIRE_THAT(model.region(1).settings.loopStart, WithinAbs(model.region(1).start, 1e-6));
    REQUIRE_THAT(model.region(1).settings.loopEnd, WithinAbs(model.region(1).end, 1e-6));
}

TEST_CASE("loop candidates are whole numbers of cycles inside the region, best first (04 section 3.2.5.1)")
{
    SampleModel model;
    for (int i = 0; i < model.size(); ++i)
    {
        const auto list = model.loopCandidates(i);
        REQUIRE(list.size() >= 4);
        for (size_t k = 0; k < list.size(); ++k)
        {
            const auto& c = list[k];
            INFO(i << " " << k);
            REQUIRE(c.start >= model.region(i).start);
            REQUIRE(c.end <= model.region(i).end);
            REQUIRE_THAT(c.end - c.start, WithinAbs((float) c.cycles * SampleModel::period, 1e-5));
            if (k > 0)
                REQUIRE(c.score < list[k - 1].score);
        }
    }
}

TEST_CASE("slicing picks the best candidate, stepping makes the loop manual, drawing by hand clears it")
{
    SampleModel model;
    auto& s = model.region(2).settings;
    REQUIRE(s.loop == SliceSettings::loopAuto);
    REQUIRE(s.candidate == 0);
    REQUIRE_THAT(s.loopStart, WithinAbs(model.loopCandidates(2)[0].start, 1e-6));

    model.useCandidate(2, 3, SliceSettings::loopManual);
    REQUIRE(s.candidate == 3);
    REQUIRE(s.loop == SliceSettings::loopManual);
    REQUIRE_THAT(s.loopEnd, WithinAbs(model.loopCandidates(2)[3].end, 1e-6));

    model.setLoop(2, model.region(2).start, model.region(2).end);
    REQUIRE(s.candidate == -1);
}

TEST_CASE("candidates come only from the search range the user draws (D-067)")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start + (r.end - r.start) * 0.3f, b = r.start + (r.end - r.start) * 0.6f;
    model.setSearchRange(2, b, a);   // 右から左へ引いても順に並べる

    const auto& s = model.region(2).settings;
    REQUIRE_THAT(s.searchStart, WithinAbs(a, 1e-6));
    REQUIRE_THAT(s.searchEnd, WithinAbs(b, 1e-6));
    const auto list = model.loopCandidates(2);
    REQUIRE_FALSE(list.empty());
    for (auto& c : list)
    {
        REQUIRE(c.start >= a - 1e-6f);
        REQUIRE(c.end <= b + 1e-6f);
    }
    // 引き直すと一番よい候補を使う
    REQUIRE(s.loop == SliceSettings::loopAuto);
    REQUIRE(s.candidate == 0);
    REQUIRE_THAT(s.loopStart, WithinAbs(list[0].start, 1e-6));
}

TEST_CASE("a search range shorter than one cycle becomes the loop itself")
{
    SampleModel model;
    const float a = model.region(2).start + 0.01f;
    model.setSearchRange(2, a, a + SampleModel::period * 0.5f);
    const auto& s = model.region(2).settings;
    REQUIRE(model.loopCandidates(2).empty());
    REQUIRE(s.loop == SliceSettings::loopManual);
    REQUIRE(s.candidate == -1);
    REQUIRE_THAT(s.loopStart, WithinAbs(a, 1e-6));
}

TEST_CASE("the model survives a round trip through var (A/B)")
{
    SampleModel model;
    model.reslice(SampleModel::equal);
    model.select(5);
    model.setPlayStart(5, model.region(5).start + 0.01f);
    model.setSearchRange(5, model.region(5).start + 0.02f, model.region(5).end - 0.02f);
    model.useCandidate(5, 2, SliceSettings::loopManual);

    SampleModel copy;
    copy.fromVar(model.toVar());
    REQUIRE(copy.size() == 8);
    REQUIRE(copy.getMethod() == SampleModel::equal);
    REQUIRE(copy.getSelected() == 5);
    REQUIRE(copy.region(5).settings.candidate == 2);
    REQUIRE_THAT(copy.region(5).settings.searchStart, WithinAbs(model.region(5).start + 0.02f, 1e-6));
    REQUIRE_THAT(copy.region(5).playStart, WithinAbs(model.region(5).playStart, 1e-6));
}

TEST_CASE("re-slicing drops manual edits (D-024)")
{
    SampleModel model;
    model.reslice(SampleModel::none);
    model.setLoop(0, 0.1f, 0.2f);
    model.setPlayStart(0, 0.5f);
    model.reslice(SampleModel::none);
    REQUIRE(model.region(0).settings.loop == SliceSettings::loopAuto);
    REQUIRE_THAT(model.region(0).playStart, WithinAbs(0.0, 1e-6));
}

// ---- 範囲の伸び縮み（ストレッチの区間。2026-12-09 の設計書） ----
TEST_CASE("a stretch replaces the stretches it overlaps")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start, w = r.end - r.start;
    model.addStretch(2, a + w * 0.1f, a + w * 0.3f, 2.0f);
    model.addStretch(2, a + w * 0.5f, a + w * 0.6f, 0.5f);
    REQUIRE(model.region(2).stretches.size() == 2);
    model.addStretch(2, a + w * 0.2f, a + w * 0.4f, 1.5f);   // 1 つ目に重なる
    REQUIRE(model.region(2).stretches.size() == 2);
    REQUIRE_THAT(model.region(2).stretches[0].from, WithinAbs(a + w * 0.2f, 1e-6));
    REQUIRE_THAT(model.region(2).stretches[0].factor, WithinAbs(1.5f, 1e-6));
    REQUIRE(model.stretchAt(2, a + w * 0.55f) == 1);
    REQUIRE(model.stretchAt(2, a + w * 0.9f) == -1);
    model.addStretch(2, r.start - 1.0f, r.start - 0.5f, 2.0f);   // リージョンの外：幅 0 になるので何もしない
    REQUIRE(model.region(2).stretches.size() == 2);
    model.removeStretches(2, a, a + w * 0.45f);
    REQUIRE(model.region(2).stretches.size() == 1);
}

TEST_CASE("stretch factors stay between x0.25 and x4")
{
    SampleModel model;
    const auto& r = model.region(1);
    model.addStretch(1, r.start, r.end, 9.0f);
    REQUIRE_THAT(model.region(1).stretches[0].factor, WithinAbs(SampleModel::maxStretch, 1e-6));
    model.setStretchFactor(1, 0, 0.01f);
    REQUIRE_THAT(model.region(1).stretches[0].factor, WithinAbs(SampleModel::minStretch, 1e-6));
}

TEST_CASE("the stretched length adds each segment's extra time")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start, w = r.end - r.start;
    REQUIRE_THAT(model.stretchedLength(2), WithinAbs(1.0f, 1e-6));
    model.addStretch(2, a, a + w * 0.25f, 3.0f);         // +0.5
    model.addStretch(2, a + w * 0.5f, a + w, 0.5f);      // -0.25
    REQUIRE_THAT(model.stretchedLength(2), WithinAbs(1.25f, 1e-5));
}

TEST_CASE("stretches survive A/B and are cleared by re-slicing")
{
    SampleModel model;
    const auto& r = model.region(2);
    model.addStretch(2, r.start, (r.start + r.end) * 0.5f, 2.0f);
    SampleModel copy;
    copy.fromVar(model.toVar());
    REQUIRE(copy.region(2).stretches.size() == 1);
    REQUIRE_THAT(copy.region(2).stretches[0].factor, WithinAbs(2.0f, 1e-6));
    model.reslice(SampleModel::transient);
    REQUIRE(model.region(2).stretches.empty());
}
