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
