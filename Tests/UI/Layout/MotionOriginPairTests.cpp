// MotionOriginPairTests.cpp: the origin rule (docs/layout/animation.md "Motion rules", Origin) on the surfaces that
// grow things in and shrink them away through the shared exit/enter plans: each grow is centred where its reverse
// shrinks to. The rest of the guard sits with each surface's tests: the Sections strip and the clips under its blocks
// (SectionMotionOriginsTests.cpp), automation lane blocks (AutomationLanesBlockMotionTests.cpp), module cards
// (CablesAfterTheirCardTests.cpp) and drum hits (DrumMachineStrokeTests.cpp). Piano-roll notes have no enter or exit
// motion, so there is no pair to hold. Known mismatch, not asserted: a clip with no section block grows from its left
// edge and shrinks toward its middle (TimelineClipLaneSectionGlide.cpp). A new surface adds its pair.

#include "UI/Layout/ExitEnterList/ExitEnterListPlan.h"
#include "UI/Layout/ExitEnterRowSlots.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

using synth::ui::ExitEnterListPlan;
using synth::ui::ExitEnterTimeline;

namespace {

ExitEnterTimeline::Frame frameAt(float exit, float gap, float grow) {
    ExitEnterTimeline::Frame frame;
    frame.exit = exit;
    frame.gap = gap;
    frame.grow = grow;
    return frame;
}

const ExitEnterListPlan::Item& itemFor(const std::vector<ExitEnterListPlan::Item>& items, const juce::String& key) {
    for (const auto& item : items)
        if (item.key == key)
            return item;
    ADD_FAILURE() << "no item " << key;
    return items.front();
}

float centreOfSlice(const ExitEnterListPlan::Drawn& drawn) { return drawn.start + drawn.extent * 0.5f; }

// Three rows of 40 and the same three without "b": the track list's rows (vertical) and the mixer's columns.
const std::vector<ExitEnterListPlan::Row> kThree{{"a", 0.0f, 40.0f}, {"b", 40.0f, 40.0f}, {"c", 80.0f, 40.0f}};
const std::vector<ExitEnterListPlan::Row> kTwo{{"a", 0.0f, 40.0f}, {"c", 40.0f, 40.0f}};

} // namespace

TEST(MotionOriginPairs, ADeletedTrackRowOrMixerStripShrinksAndReturnsAboutTheSamePoint) {
    const auto remove = ExitEnterListPlan::forRemoval(kThree, kTwo, 120.0f);
    const auto insert = ExitEnterListPlan::forInsertion(kThree, {"b"}, 120.0f);
    const auto leaving = ExitEnterListPlan::drawnAt(itemFor(remove, "b"), frameAt(0.5f, 0.0f, 0.0f), false);
    const auto coming = ExitEnterListPlan::drawnAt(itemFor(insert, "b"), frameAt(1.0f, 1.0f, 0.5f), false);
    ASSERT_TRUE(leaving && coming);
    EXPECT_FLOAT_EQ(centreOfSlice(*leaving), centreOfSlice(*coming));
    EXPECT_FLOAT_EQ(leaving->scale, coming->scale) << "half gone and half back are the same picture";
}

TEST(MotionOriginPairs, ANewRowGrowingWithItsSpaceShrinksBackTheSameWay) {
    auto remove = ExitEnterListPlan::forRemoval(kThree, kTwo, 120.0f);
    auto insert = ExitEnterListPlan::forInsertion(kThree, {"b"}, 120.0f);
    ASSERT_TRUE(ExitEnterListPlan::moveWithSpace(remove, {"b"}));
    ASSERT_TRUE(ExitEnterListPlan::moveWithSpace(insert, {"b"}));
    // One movement: exit, gap and grow read one progress, so a quarter leaving is three quarters arrived.
    const auto leaving = ExitEnterListPlan::drawnAt(itemFor(remove, "b"), frameAt(0.25f, 0.25f, 0.25f), false);
    const auto coming = ExitEnterListPlan::drawnAt(itemFor(insert, "b"), frameAt(0.75f, 0.75f, 0.75f), false);
    ASSERT_TRUE(leaving && coming);
    EXPECT_FLOAT_EQ(leaving->start, coming->start);
    EXPECT_FLOAT_EQ(leaving->extent, coming->extent);
}

TEST(MotionOriginPairs, ADuplicateGoesBackIntoTheRowItCameOutOf) {
    const ExitEnterListPlan::SourceOf sources{{"b", "a"}};
    std::vector<ExitEnterListPlan::Item> remove, insert;
    ASSERT_TRUE(ExitEnterListPlan::forRemovalIntoSource(kThree, kTwo, sources, 120.0f, remove));
    ASSERT_TRUE(ExitEnterListPlan::forInsertionFromSource(kThree, {"b"}, sources, 120.0f, insert));
    EXPECT_FLOAT_EQ(itemFor(remove, "b").originStart, itemFor(insert, "b").originStart);
    const auto leaving = ExitEnterListPlan::drawnAt(itemFor(remove, "b"), frameAt(0.25f, 0.25f, 0.25f), false);
    const auto coming = ExitEnterListPlan::drawnAt(itemFor(insert, "b"), frameAt(0.75f, 0.75f, 0.75f), false);
    ASSERT_TRUE(leaving && coming);
    EXPECT_FLOAT_EQ(leaving->start, coming->start);
    EXPECT_FLOAT_EQ(leaving->scale, coming->scale);
}

// The mod dot's source rows and the port panel's connection rows.
TEST(MotionOriginPairs, APopoverRowShrinksAndReturnsAboutItsOwnMiddle) {
    juce::Component row;
    synth::ui::ExitEnterSlot slot;
    slot.current = 24.0f;
    for (const float scale : {0.3f, 0.7f}) {
        slot.scale = scale;
        synth::ui::exit_enter_slots::place(row, slot, 48, 200);
        const auto drawn = row.getBounds().toFloat().transformedBy(row.getTransform());
        EXPECT_NEAR(drawn.getCentreX(), 100.0f, 1.0e-3f);
        EXPECT_NEAR(drawn.getCentreY(), 60.0f, 1.0e-3f);
    }
}
