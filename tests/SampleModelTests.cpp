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

// ---- 伸び縮みの印（REAPER のストレッチマーカー。2026-12-09-stretch-markers-design.md） ----
TEST_CASE("adding stretch markers changes nothing until one is moved")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start, w = r.end - r.start;
    model.addStretchMarkers(2, a + w * 0.6f, a + w * 0.2f);   // 逆向きでも順に並ぶ
    const auto& list = model.region(2).stretchMarkers;
    REQUIRE(list.size() == 2);
    REQUIRE(list[0].source < list[1].source);
    for (auto& m : list)
        REQUIRE_THAT(m.position, WithinAbs(m.source, 1e-6));
    for (int k = 0; k <= 2; ++k)
        REQUIRE_THAT(model.stretchRate(2, k), WithinAbs(1.0f, 1e-5));
    REQUIRE_THAT(model.warp(a + w * 0.4f), WithinAbs(a + w * 0.4f, 1e-6));
    // 近すぎる位置・リージョンの端・外には付けない
    REQUIRE(model.addStretchMarker(2, a + w * 0.2f + 0.0005f) == -1);
    REQUIRE(model.addStretchMarker(2, a) == -1);
    REQUIRE(model.addStretchMarker(2, r.end + 0.1f) == -1);
    REQUIRE(model.region(2).stretchMarkers.size() == 2);
}

TEST_CASE("moving a stretch marker stretches the left side and squeezes the right side")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start, w = r.end - r.start;
    const int k = model.addStretchMarker(2, a + w * 0.5f);
    REQUIRE(k == 0);
    model.moveStretchMarker(2, k, a + w * 0.75f);
    REQUIRE_THAT(model.stretchRate(2, 0), WithinAbs(1.5f, 1e-4));   // 0.5 → 0.75
    REQUIRE_THAT(model.stretchRate(2, 1), WithinAbs(0.5f, 1e-4));   // 0.5 → 0.25
    // 素材の真ん中は鳴らすときの 3/4 の位置に来る。両端は動かない
    REQUIRE_THAT(model.warp(a + w * 0.5f), WithinAbs(a + w * 0.75f, 1e-5));
    REQUIRE_THAT(model.unwarp(a + w * 0.75f), WithinAbs(a + w * 0.5f, 1e-5));
    REQUIRE_THAT(model.warp(a), WithinAbs(a, 1e-6));
    REQUIRE_THAT(model.warp(r.end), WithinAbs(r.end, 1e-6));
    // ほかのリージョンは変わらない
    const auto& other = model.region(4);
    REQUIRE_THAT(model.warp((other.start + other.end) * 0.5f), WithinAbs((other.start + other.end) * 0.5f, 1e-6));
}

TEST_CASE("a stretch marker cannot push a segment past x0.25 or x4")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start, w = r.end - r.start;
    const int k = model.addStretchMarker(2, a + w * 0.5f);
    model.moveStretchMarker(2, k, r.end + 1.0f);   // 右の区間は 0.25 倍まで
    REQUIRE_THAT(model.stretchRate(2, 1), WithinAbs(SampleModel::minRate, 1e-4));
    model.moveStretchMarker(2, k, a - 1.0f);       // 左の区間は 0.25 倍まで
    REQUIRE_THAT(model.stretchRate(2, 0), WithinAbs(SampleModel::minRate, 1e-4));
    model.removeStretchMarker(2, k);
    REQUIRE(model.region(2).stretchMarkers.empty());
}

TEST_CASE("a middle stretch marker is limited by both of its neighbours")
{
    SampleModel model;
    const auto& r = model.region(2);
    const float a = r.start, w = r.end - r.start;
    model.addStretchMarker(2, a + w * 0.2f);
    const int k = model.addStretchMarker(2, a + w * 0.5f);
    model.addStretchMarker(2, a + w * 0.6f);
    REQUIRE(k == 1);
    // 左へ動かすと、左の区間（左の隣の印から）は 0.25 倍まで。右の区間は 4 倍を超えない
    model.moveStretchMarker(2, k, a);
    REQUIRE_THAT(model.stretchRate(2, 1), WithinAbs(SampleModel::minRate, 1e-3));
    REQUIRE(model.stretchRate(2, 2) <= SampleModel::maxRate + 1e-4f);
    REQUIRE_THAT(model.region(2).stretchMarkers[0].position, WithinAbs(a + w * 0.2f, 1e-6));   // 隣の印は動かない
    // 右へ動かすと、右の区間は 0.25 倍まで
    model.moveStretchMarker(2, k, r.end);
    REQUIRE_THAT(model.stretchRate(2, 2), WithinAbs(SampleModel::minRate, 1e-3));
    REQUIRE(model.stretchRate(2, 1) <= SampleModel::maxRate + 1e-4f);
    // 行き来すると元に戻る
    for (int s = 0; s <= 20; ++s)
    {
        const float t = a + w * (float) s / 20.0f;
        REQUIRE_THAT(model.unwarp(model.warp(t)), WithinAbs(t, 1e-5));
        if (s > 0)
            REQUIRE(model.warp(t) > model.warp(a + w * (float) (s - 1) / 20.0f));   // 順は入れ替わらない
    }
    REQUIRE_FALSE(model.canAddStretchMarker(2, a + w * 0.5f + 0.001f));
    REQUIRE(model.canAddStretchMarker(2, a + w * 0.4f));
}

TEST_CASE("stretch markers survive A/B and are cleared by re-slicing")
{
    SampleModel model;
    const auto& r = model.region(2);
    const int k = model.addStretchMarker(2, (r.start + r.end) * 0.5f);
    model.moveStretchMarker(2, k, r.start + (r.end - r.start) * 0.6f);
    SampleModel copy;
    copy.fromVar(model.toVar());
    REQUIRE(copy.region(2).stretchMarkers.size() == 1);
    REQUIRE_THAT(copy.stretchRate(2, 0), WithinAbs(model.stretchRate(2, 0), 1e-5));
    model.reslice(SampleModel::transient);
    REQUIRE(model.region(2).stretchMarkers.empty());
}
