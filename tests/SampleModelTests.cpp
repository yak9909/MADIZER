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
        REQUIRE(model.loopCandidates(i).empty());   // 範囲を引くまでは候補がない（D-067）
        model.setSearchRange(i, model.region(i).start, model.region(i).end);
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

TEST_CASE("slicing leaves loops off; drawing a range picks the best candidate, stepping makes it manual")
{
    SampleModel model;
    auto& s = model.region(2).settings;
    REQUIRE(s.loop == SliceSettings::loopOff);   // 最初から解析した候補を入れない（2026-12-11 の指摘）
    REQUIRE_FALSE(s.hasSearchRange());
    model.setSearchRange(2, model.region(2).start, model.region(2).end);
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

TEST_CASE("the loop candidate arrows walk to the nearest candidate by its middle (the blue dot), not by rank (2026-12-15)")
{
    SampleModel model;
    model.setSearchRange(2, model.region(2).start, model.region(2).end);
    const auto list = model.loopCandidates(2);
    REQUIRE(list.size() >= 4);
    auto& s = model.region(2).settings;
    // 並べる基準は候補の真ん中（波形の下の青い点）。真ん中が同じなら短い方が先（2026-12-15 の指摘「範囲の中間（青い丸）を基準に近い部分を」。
    // 前は開始の位置で並べていて、長さの違う候補が混ざると点の並びと順が食い違った）
    const auto order = [](const LoopCandidate& a, const LoopCandidate& b) {
        const float ma = a.start + a.end, mb = b.start + b.end;
        return ma < mb || (ma == mb && a.end - a.start < b.end - b.start);
    };
    // 真ん中の順と開始の順が食い違う候補が入っていること（マルチサイクル）：そうでないと前の形と見分けられない
    bool differs = false;
    for (const auto& a : list)
        for (const auto& b : list)
            differs = differs || (a.start < b.start && a.start + a.end > b.start + b.end);
    REQUIRE(differs);
    // ▶ を押し続けると、位置の順に 1 つずつ右へ進み、右の端で止まる
    int steps = 0;
    for (int next = model.neighbourCandidate(2, +1); next >= 0; next = model.neighbourCandidate(2, +1), ++steps)
    {
        const LoopCandidate was { s.loopStart, s.loopEnd };
        model.useCandidate(2, next, SliceSettings::loopManual);
        REQUIRE(order(was, list[(size_t) next]));
        // 今の位置と選んだ候補の間に、ほかの候補はない（一番近い）
        for (const auto& c : list)
            REQUIRE_FALSE((order(was, c) && order(c, list[(size_t) next])));
        REQUIRE(steps < (int) list.size());
    }
    // 一番右の候補にいる
    for (const auto& c : list)
        REQUIRE_FALSE(order(list[(size_t) s.candidate], c));
    // ◀ で左の端まで戻る。数は ▶ と同じ
    int back = 0;
    for (int next = model.neighbourCandidate(2, -1); next >= 0; next = model.neighbourCandidate(2, -1), ++back)
        model.useCandidate(2, next, next == 0 ? SliceSettings::loopAuto : SliceSettings::loopManual);
    for (const auto& c : list)
        REQUIRE_FALSE(order(c, list[(size_t) s.candidate]));
    REQUIRE(back == (int) list.size() - 1);

    // 手で動かしたループからも、その位置の隣の候補へ動く
    const float middle = 0.5f * (model.region(2).start + model.region(2).end);
    model.setLoop(2, middle, middle + SampleModel::period);
    REQUIRE(s.candidate == -1);
    const int right = model.neighbourCandidate(2, +1);
    if (right >= 0)
        REQUIRE(list[(size_t) right].start + list[(size_t) right].end >= 2.0f * middle + SampleModel::period);
}

TEST_CASE("CYCLES narrows the loop candidates to single-cycle or multi-cycle loops (2026-12-13)")
{
    SampleModel model;
    model.setSearchRange(2, model.region(2).start, model.region(2).end);
    const auto all = model.loopCandidates(2);
    auto& s = model.region(2).settings;
    for (int group = 1; group <= 5; ++group)
    {
        model.setCycleGroup(2, group);
        const auto list = model.loopCandidates(2);
        for (const auto& c : list)
            REQUIRE(SliceSettings::inCycleGroup(c.cycles, group));
        if (! list.empty())
        {
            // その組の一番よい候補を自動で使う
            REQUIRE(s.loop == SliceSettings::loopAuto);
            REQUIRE(s.candidate == 0);
            REQUIRE_THAT(s.loopStart, WithinAbs(list[0].start, 1e-6));
        }
    }
    model.setCycleGroup(2, 0);
    REQUIRE(model.loopCandidates(2).size() == all.size());
    // 保存して戻す
    model.setCycleGroup(2, 5);
    SampleModel copy;
    copy.fromVar(model.toVar());
    REQUIRE(copy.region(2).settings.cycleGroup == 5);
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
    REQUIRE(model.region(0).settings.loop == SliceSettings::loopOff);
    REQUIRE_FALSE(model.region(0).settings.hasSearchRange());
    REQUIRE_THAT(model.region(0).playStart, WithinAbs(0.0, 1e-6));
}

// ---- 伸び縮みの印（素材全体で持ち、うしろを押す。2026-12-09-stretch-push-design.md） ----
TEST_CASE("adding stretch markers changes nothing until one is moved")
{
    SampleModel model;
    model.addStretchMarkers(0.6f, 0.2f);   // 逆向きでも順に並ぶ
    const auto& list = model.getStretchMarkers();
    REQUIRE(list.size() == 2);
    REQUIRE(list[0].source < list[1].source);
    for (auto& m : list)
        REQUIRE_THAT(m.position, WithinAbs(m.source, 1e-6));
    for (int k = 0; k <= 2; ++k)
        REQUIRE_THAT(model.stretchRate(k), WithinAbs(1.0f, 1e-5));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(1.0f, 1e-6));
    // 近すぎる位置・素材の端には付けない。スライスの区切りの上には付けられる（区切りとは関係しない）
    REQUIRE(model.addStretchMarker(0.2f + 0.0005f) == -1);
    REQUIRE(model.addStretchMarker(0.0f) == -1);
    REQUIRE(model.addStretchMarker(1.0f) == -1);
    REQUIRE(model.addStretchMarker(model.region(2).start) >= 0);
}

TEST_CASE("stretching a segment pushes everything after it and lengthens the sample")
{
    SampleModel model;
    model.addStretchMarkers(0.2f, 0.4f);
    model.addStretchMarker(0.7f);
    model.moveStretchMarker(1, 0.6f);   // 0.2〜0.4 を 0.2〜0.6 に（2 倍）
    REQUIRE_THAT(model.stretchRate(1), WithinAbs(2.0f, 1e-4));
    // うしろの区間の速さは変わらず、うしろの印と素材の終わりが 0.2 押される
    REQUIRE_THAT(model.stretchRate(2), WithinAbs(1.0f, 1e-4));
    REQUIRE_THAT(model.getStretchMarkers()[2].position, WithinAbs(0.9f, 1e-5));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(1.2f, 1e-5));
    // スライスの区切り（素材の位置）も伸び縮みのあとの時間で動く
    const float sliceStart = model.region(4).start;   // 0.60
    REQUIRE_THAT(model.warp(sliceStart), WithinAbs(sliceStart + 0.2f, 1e-5));
    REQUIRE_THAT(model.unwarp(model.warp(sliceStart)), WithinAbs(sliceStart, 1e-5));
    REQUIRE_THAT(model.warp(0.1f), WithinAbs(0.1f, 1e-6));   // 前は動かない
    // 縮めると、うしろが引かれて素材が短くなる
    model.moveStretchMarker(1, 0.3f);
    REQUIRE_THAT(model.stretchRate(1), WithinAbs(0.5f, 1e-4));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(0.9f, 1e-5));
}

TEST_CASE("a stretch marker keeps its left segment at x0.25 or more, with no upper limit")
{
    SampleModel model;
    const int k = model.addStretchMarker(0.5f);
    model.moveStretchMarker(k, 100.0f);   // 上限はない（2026-12-10 の指摘）
    REQUIRE_THAT(model.stretchRate(0), WithinAbs(200.0f, 1e-2));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(100.5f, 1e-3));
    model.moveStretchMarker(k, -1.0f);
    REQUIRE_THAT(model.stretchRate(0), WithinAbs(SampleModel::minRate, 1e-4));
    // 行き来すると元に戻り、順は入れ替わらない
    model.addStretchMarker(0.8f);
    for (int s = 0; s <= 20; ++s)
    {
        const float t = (float) s / 20.0f;
        REQUIRE_THAT(model.unwarp(model.warp(t)), WithinAbs(t, 1e-5));
        if (s > 0)
            REQUIRE(model.warp(t) > model.warp((float) (s - 1) / 20.0f));
    }
}

TEST_CASE("stretching the segment between two markers keeps what is before it and pushes what is after")
{
    SampleModel model;
    model.addStretchMarkers(0.2f, 0.4f);
    model.setSegmentDuration(1, 0.6f);   // 0.2〜0.4 を 3 倍に
    REQUIRE_THAT(model.stretchRate(0), WithinAbs(1.0f, 1e-5));
    REQUIRE_THAT(model.stretchRate(1), WithinAbs(3.0f, 1e-4));
    REQUIRE_THAT(model.segmentDuration(1), WithinAbs(0.6f, 1e-5));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(1.4f, 1e-5));
    model.setSegmentDuration(1, 0.0f);   // 下限は 0.25 倍
    REQUIRE_THAT(model.stretchRate(1), WithinAbs(SampleModel::minRate, 1e-4));
    model.setSegmentDuration(2, 5.0f);   // 最後の印のうしろは変えられない
    REQUIRE_THAT(model.stretchRate(2), WithinAbs(1.0f, 1e-5));
}

TEST_CASE("removing a stretch marker merges its two segments")
{
    SampleModel model;
    model.addStretchMarkers(0.2f, 0.4f);
    model.moveStretchMarker(1, 0.6f);
    model.removeStretchMarker(0);   // 消した印が端の区間は 1 倍に戻る（2026-12-10 の指摘「消すとその範囲の伸縮は RESET」）
    REQUIRE(model.getStretchMarkers().size() == 1);
    REQUIRE_THAT(model.stretchRate(0), WithinAbs(1.0f, 1e-5));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(1.0f, 1e-5));
    REQUIRE_THAT(model.getStretchMarkers()[0].position, WithinAbs(0.4f, 1e-5));
    // ほかの範囲の伸びは残る
    model.addStretchMarkers(0.6f, 0.8f);
    model.moveStretchMarker(2, model.getStretchMarkers()[2].position + 0.2f);   // 0.6〜0.8 を 2 倍に
    model.removeStretchMarker(0);
    REQUIRE_THAT(model.stretchRate(1), WithinAbs(2.0f, 1e-4));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(1.2f, 1e-5));
}

TEST_CASE("stretch markers pair up from the left: odd ones use the right neighbour, even ones the left")
{
    SampleModel model;
    model.addStretchMarker(0.5f);
    REQUIRE(model.stretchSegmentFor(0) == -1);   // 1 つなら印が動くだけ
    model.moveLoneStretchMarker(0.3f);
    REQUIRE_THAT(model.getStretchMarkers()[0].source, WithinAbs(0.3f, 1e-6));
    REQUIRE_THAT(model.stretchedLength(), WithinAbs(1.0f, 1e-6));
    model.addStretchMarker(0.4f);
    model.addStretchMarker(0.6f);
    model.addStretchMarker(0.7f);
    // 1・2 番目、3・4 番目が組（区間の番号：印 k の左は k、右は k + 1）
    REQUIRE(model.stretchSegmentFor(0) == 1);
    REQUIRE(model.stretchSegmentFor(1) == 1);
    REQUIRE(model.stretchSegmentFor(2) == 3);
    REQUIRE(model.stretchSegmentFor(3) == 3);
    // 奇数個：一番右の印（5 番目）は左隣との間
    model.addStretchMarker(0.9f);
    REQUIRE(model.stretchSegmentFor(4) == 4);
}

TEST_CASE("stretch markers survive A/B and re-slicing")
{
    SampleModel model;
    const int k = model.addStretchMarker(0.5f);
    model.moveStretchMarker(k, 0.6f);
    SampleModel copy;
    copy.fromVar(model.toVar());
    REQUIRE(copy.getStretchMarkers().size() == 1);
    REQUIRE_THAT(copy.stretchedLength(), WithinAbs(model.stretchedLength(), 1e-5));
    model.reslice(SampleModel::equal);   // 素材の印なので、分け直しても残る
    REQUIRE(model.getStretchMarkers().size() == 1);
}

// ---- 手で区切る（M1） ----
TEST_CASE("slices can be split, joined and their boundaries moved by hand")
{
    SampleModel model;
    model.reslice(SampleModel::none);
    REQUIRE(model.size() == 1);
    const int generation = model.getSliceGeneration();
    REQUIRE(model.addSplit(0.5f));
    REQUIRE(model.getMethod() == SampleModel::manual);   // 分けないときに足すと、手で分ける
    REQUIRE(model.size() == 2);
    REQUIRE(model.getSliceGeneration() == generation + 1);
    REQUIRE_THAT(model.region(0).end, WithinAbs(0.5, 1e-6));
    REQUIRE_THAT(model.region(1).start, WithinAbs(0.5, 1e-6));
    REQUIRE(model.region(1).settings.key == 1);
    REQUIRE_FALSE(model.addSplit(0.5005f));   // 短すぎるスライスは作らない

    REQUIRE(model.addSplit(0.25f));
    REQUIRE(model.region(2).settings.key == 2);   // 番号がずれたらキーも振り直す
    REQUIRE(model.boundaryNear(0.251f, 0.002f) == 1);
    REQUIRE(model.boundaryNear(0.3f, 0.002f) == -1);

    model.moveBoundary(1, 0.3f);
    REQUIRE_THAT(model.region(0).end, WithinAbs(0.3, 1e-6));
    REQUIRE_THAT(model.region(1).start, WithinAbs(0.3, 1e-6));
    model.moveBoundary(1, 0.9f);   // 次のスライスを越えない
    REQUIRE(model.region(1).start < model.region(1).end);

    REQUIRE(model.removeBoundary(1));
    REQUIRE(model.size() == 2);
    REQUIRE_THAT(model.region(0).end, WithinAbs(0.5, 1e-6));
}
