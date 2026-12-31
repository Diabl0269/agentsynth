// AutomationLanesPatchSectionTests.cpp -- the Patch section's headings: what they head, how they fold, and how a lane
// glides when its home changes. The sections are a stub derived from the doc, so no graph is needed.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AutomationLanesTestFixture.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchHeadingRow.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <map>

using namespace automation_lanes_test;
using synth::TrackKind;
using synth::ui::PatchSection;

namespace {

// "Bass" (open, with one lane) above a Patch section: `heads` says which heading each parameter sits under.
struct PatchScene : LanesPanel {
    std::map<juce::String, juce::String> heads; // parameter -> voice name
    synth::TrackId bass, patch;
    synth::LaneId own, cutoff, delay;

    PatchScene() {
        panel.setSize(1200, 900);
        heads = {{"cutoff", "Acid"}, {"delay", "Zap"}};
        lanes().patchSectionsSource = [this] { return derive(); };
        bass = doc.addTrack(TrackKind::Midi, "Bass");
        own = addLane(bass, "volume");
        panel.setTrackAutomationExpanded(bass, true);
        patch = doc.addTrack(TrackKind::Automation, "Automation");
        cutoff = addLane(patch, "cutoff");
        delay = addLane(patch, "delay");
    }

    synth::ui::TimelineAutomationLanes& lanes() { return panel.getAutomationLanes(); }

    std::vector<PatchSection> derive() const {
        std::map<juce::String, PatchSection> byName;
        for (const auto& track : doc.getTracks())
            if (track.kind == TrackKind::Automation)
                for (const auto& lane : track.lanes)
                    if (const auto head = heads.find(lane.paramId); head != heads.end()) {
                        auto& section = byName[head->second];
                        section.key = "voice:" + head->second;
                        section.name = head->second;
                        section.lanes.push_back(lane.id);
                    }
        std::vector<PatchSection> sections;
        for (auto& [name, section] : byName)
            sections.push_back(section);
        return sections;
    }

    int extra(synth::TrackId track) { return panel.getClipLaneArea().getRowLayout().trackExtraHeight(indexOf(track)); }
    int laneY(synth::LaneId lane) { return panel.laneHeaderForTest(lane)->getY(); }
    int laneHeight(synth::LaneId lane) { return lanes().laneRowHeight(lane); }
};

} // namespace

TEST(AutomationLanesPatchSectionTest, EachVoiceHeadsItsOwnLanesAndTheSectionCountsThem) {
    PatchScene f;
    auto* first = f.lanes().headingRow(0);
    auto* second = f.lanes().headingRow(1);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(first->getShownName(), "Acid");
    EXPECT_EQ(second->getShownName(), "Zap");
    EXPECT_EQ(f.lanes().voiceCountOf(f.patch), 2);
    EXPECT_EQ(f.lanes().voiceCountOf(f.bass), 0);
    EXPECT_GE(f.laneY(f.cutoff), first->getBottom());
    EXPECT_GE(second->getY(), f.laneY(f.cutoff) + f.laneHeight(f.cutoff));
    EXPECT_GE(f.laneY(f.delay), second->getBottom());
}

TEST(AutomationLanesPatchSectionTest, FoldingHeadingsHidesTheirLanesAndNothingOverlaps) {
    PatchScene f;
    const int open = f.extra(f.patch);
    f.lanes().setSectionCollapsed("voice:Acid", true);
    EXPECT_EQ(f.panel.laneHeaderForTest(f.cutoff), nullptr);
    EXPECT_EQ(f.panel.laneEditorForTest(f.cutoff), nullptr);
    EXPECT_NE(f.panel.laneHeaderForTest(f.delay), nullptr);
    EXPECT_EQ(f.extra(f.patch), open - f.laneHeight(f.delay));

    f.lanes().setSectionCollapsed("voice:Zap", true);
    auto* first = f.lanes().headingRow(0);
    auto* second = f.lanes().headingRow(1);
    ASSERT_NE(second, nullptr);
    EXPECT_GE(second->getY(), first->getBottom());
    if (auto* add = f.lanes().addRowFor(f.patch)) {
        EXPECT_GE(add->getY(), second->getBottom()) << "the add row sits under the last heading";
    }

    f.lanes().setSectionCollapsed("voice:Acid", false);
    EXPECT_NE(f.panel.laneHeaderForTest(f.cutoff), nullptr);
}

TEST(AutomationLanesPatchSectionTest, AHeadingTakesReturnAndTheArrowsAndLeavesSpaceToTheTransport) {
    PatchScene f;
    auto* row = f.lanes().headingRow(0);
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(row->getWantsKeyboardFocus());

    ASSERT_TRUE(row->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(f.panel.laneHeaderForTest(f.cutoff), nullptr) << "Return folds its lanes";
    EXPECT_FALSE(f.lanes().headingRow(0)->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space plays";
    ASSERT_TRUE(f.lanes().headingRow(0)->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_NE(f.panel.laneHeaderForTest(f.cutoff), nullptr) << "Return opens them again";

    const auto stops = f.lanes().keyboardStopsFor(*f.doc.getTrack(f.patch));
    ASSERT_GE(stops.size(), 3u);
    EXPECT_EQ(stops[0], f.lanes().headingRow(0));
    EXPECT_EQ(stops[1], f.panel.laneHeaderForTest(f.cutoff));
    std::vector<std::pair<juce::Component*, int>> moves;
    f.lanes().onFocusMoveRequested = [&](juce::Component& from, int direction) {
        moves.emplace_back(&from, direction);
    };
    row = f.lanes().headingRow(0);
    row->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    row->keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    EXPECT_EQ(moves, (std::vector<std::pair<juce::Component*, int>>{{row, 1}, {row, -1}}));
}

TEST(AutomationLanesPatchSectionTest, ALaneNoHeadingClaimsIsListedAboveTheFirstHeading) {
    PatchScene f;
    const auto orphan = f.addLane(f.patch, "gone");
    ASSERT_NE(f.lanes().headingRow(0), nullptr);
    EXPECT_LT(f.laneY(orphan), f.lanes().headingRow(0)->getY());
}

TEST(AutomationLanesPatchSectionTest, ALaneMovedToATrackGlidesThereAndUndoGlidesItBack) {
    PatchScene f;
    FadeAnimateGuard animate;
    f.lanes().stepBlockMotionForTest(1.0f);
    const int from = f.laneY(f.cutoff);
    const int bassExtra = f.extra(f.bass);

    ASSERT_TRUE(synth::ui::moveLaneUndoable(f.doc, &f.undo, f.cutoff, f.bass));
    ASSERT_TRUE(f.lanes().isLaneTravelAnimating());
    EXPECT_EQ(f.extra(f.bass), bassExtra) << "the room for it opens with the glide, not at once";
    const auto* header = f.panel.laneHeaderForTest(f.cutoff);
    EXPECT_EQ(header->getY(), from) << "it starts from where it stood";
    EXPECT_EQ(header->getHeight(), f.laneHeight(f.cutoff)) << "and is drawn whole on the way";
    f.lanes().stepBlockMotionForTest(0.5f);
    const int middle = f.laneY(f.cutoff);
    f.lanes().stepBlockMotionForTest(1.0f);
    const int to = f.laneY(f.cutoff);
    EXPECT_LT(to, from);
    EXPECT_GT(middle, to);
    EXPECT_LT(middle, from);

    f.undo.undo();
    ASSERT_TRUE(f.lanes().isLaneTravelAnimating());
    EXPECT_EQ(f.laneY(f.cutoff), to);
    f.lanes().stepBlockMotionForTest(1.0f);
    EXPECT_EQ(f.laneY(f.cutoff), from);
}

TEST(AutomationLanesPatchSectionTest, ASecondMoveMidGlideSetsOffFromWhereTheLaneIsDrawn) {
    PatchScene f;
    FadeAnimateGuard animate;
    f.lanes().stepBlockMotionForTest(1.0f);
    ASSERT_TRUE(synth::ui::moveLaneUndoable(f.doc, &f.undo, f.cutoff, f.bass));
    f.lanes().stepBlockMotionForTest(0.5f);
    const int drawn = f.laneY(f.cutoff);
    ASSERT_TRUE(synth::ui::moveLaneUndoable(f.doc, &f.undo, f.cutoff, f.patch));
    EXPECT_EQ(f.laneY(f.cutoff), drawn);
}

TEST(AutomationLanesPatchSectionTest, AHeadingAddedAboveDisplacesTheOthersWithoutShrinkingThem) {
    PatchScene f;
    FadeAnimateGuard animate;
    f.lanes().stepBlockMotionForTest(1.0f);
    f.heads["pan"] = "Acid";
    f.heads["cutoff"] = "Mid";
    const int from = f.laneY(f.delay);
    f.addLane(f.patch, "pan");
    f.lanes().stepBlockMotionForTest(0.5f);
    EXPECT_EQ(f.panel.laneHeaderForTest(f.delay)->getHeight(), f.laneHeight(f.delay));
    const int middle = f.laneY(f.delay);
    f.lanes().stepBlockMotionForTest(1.0f);
    EXPECT_GT(middle, from);
    EXPECT_LT(middle, f.laneY(f.delay));
}

TEST(AutomationLanesPatchSectionTest, AMoveAfterALoadIsDrawnInPlaceAndOpensNothing) {
    PatchScene f;
    FadeAnimateGuard animate;
    f.lanes().stepBlockMotionForTest(1.0f);
    f.panel.setTrackAutomationExpanded(f.bass, false);
    f.lanes().stepBlockMotionForTest(1.0f);
    f.lanes().forgetPlacedBlocks();
    ASSERT_TRUE(synth::ui::moveLaneUndoable(f.doc, &f.undo, f.cutoff, f.bass));
    EXPECT_FALSE(f.lanes().isLaneTravelAnimating());
    EXPECT_FALSE(f.panel.isTrackAutomationExpandedForTest(f.bass));
}

TEST(AutomationLanesPatchSectionTest, ALaneChangingHomePassesOverTheBlocksItPushesAside) {
    PatchScene f;
    FadeAnimateGuard animate;
    f.heads["delay"] = "Acid";
    f.lanes().sync();
    f.lanes().stepBlockMotionForTest(1.0f);
    f.heads.erase("cutoff"); // the graph edit lands first: the lane is unclaimed, above the heading
    f.lanes().sync();
    ASSERT_TRUE(synth::ui::moveLaneUndoable(f.doc, &f.undo, f.cutoff, f.bass));
    f.lanes().stepBlockMotionForTest(0.5f);

    const auto* moved = f.panel.laneHeaderForTest(f.cutoff);
    const auto* pushed = f.panel.laneHeaderForTest(f.delay);
    auto* list = moved->getParentComponent();
    const int top = list->getIndexOfChildComponent(moved);
    EXPECT_GT(top, list->getIndexOfChildComponent(pushed));
    EXPECT_GT(top, list->getIndexOfChildComponent(f.lanes().headingRow(0)));
}

TEST(AutomationLanesPatchSectionTest, ALaneChangingTrackBlendsItsColourOnTheGlidesClockAndBackOnUndo) {
    PatchScene f;
    FadeAnimateGuard animate;
    const auto header = [&f] { return f.panel.laneHeaderForTest(f.cutoff)->getDrawnColour(); };
    const auto curve = [&f] { return f.panel.laneEditorForTest(f.cutoff)->getResolvedCurveColour(); };
    const auto grey = header();
    const auto greyCurve = curve();
    const auto track = f.panel.laneHeaderForTest(f.own)->getDrawnColour();
    const auto trackCurve = f.panel.laneEditorForTest(f.own)->getResolvedCurveColour();
    ASSERT_NE(grey, track);

    ASSERT_TRUE(synth::ui::moveLaneUndoable(f.doc, &f.undo, f.cutoff, f.bass));
    f.lanes().stepBlockMotionForTest(0.0f);
    EXPECT_EQ(header(), grey) << "no colour change before the lane has moved";
    EXPECT_EQ(curve(), greyCurve);
    f.lanes().stepBlockMotionForTest(0.5f);
    EXPECT_EQ(header(), grey.interpolatedWith(track, 0.5f));
    EXPECT_NE(curve(), greyCurve);
    EXPECT_NE(curve(), trackCurve);
    f.lanes().stepBlockMotionForTest(1.0f);
    EXPECT_EQ(header(), track);
    EXPECT_EQ(curve(), trackCurve);

    ASSERT_TRUE(f.undo.undo());
    f.lanes().stepBlockMotionForTest(0.0f);
    EXPECT_EQ(header(), track) << "undo starts from the colour on screen";
    f.lanes().stepBlockMotionForTest(0.5f);
    EXPECT_EQ(header(), track.interpolatedWith(grey, 0.5f));
    EXPECT_NE(curve(), trackCurve);
    EXPECT_NE(curve(), greyCurve);
    f.lanes().stepBlockMotionForTest(1.0f);
    EXPECT_EQ(header(), grey);
    EXPECT_EQ(curve(), greyCurve);
}
