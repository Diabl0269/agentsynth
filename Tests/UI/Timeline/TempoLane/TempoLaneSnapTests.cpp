// Tempo points in the lane follow the timeline's Snap: real events on the panel's own curve, with the song's tempo
// read back after each one.
// Regression test for FRO3486: every point jumped to a bar line.

#include "../../Layout/PointEditing/DoubleClickSequence.h"
#include "../AutomationLanes/AutomationLanesTestFixture.h"
#include "AppUndoManager.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

using namespace automation_lanes_test;
using Snap = synth::ui::TimelineViewState::Snap;
using synth::TempoPosition;

namespace {
constexpr double kTick = 1.0 / synth::kTempoTicksPerBeat;

struct SnapLane {
    synth::TransportService transport;
    AppUndoManager undo;
    synth::ui::TimelinePanelComponent panel;
    synth::ui::TempoLane& lane = panel.getTempoLane();
    synth::ui::AutomationLaneEditor& editor = lane.curveEditor();
    synth::TransportDoc committed;
    int edits = 0;
    juce::String message;

    explicit SnapLane(std::initializer_list<synth::TempoChange> items = {}) {
        transport.prepare(48000.0, 512);
        synth::TempoChangeList changes;
        for (const auto& item : items)
            changes.put(item);
        transport.setTempoChanges(changes);
        panel.setTransport(&transport);
        panel.setSize(1200, 420);
        panel.getViewState().pixelsPerBeat = 24.0;
        panel.getViewState().firstVisibleBeat = 0.0;
        lane.setOpen(true, false);
        lane.sync();
        committed = transport.getDocumentState();
        lane.onEdit = [this](const synth::TransportDoc& doc) {
            ++edits;
            const auto before = committed;
            transport.applyDocumentState(doc);
            undo.recordTransportChange([this](const synth::TransportDoc& d) { transport.applyDocumentState(d); },
                                       before, doc);
            committed = doc;
        };
        panel.onShowMessage = [this](const juce::String& text) { message = text; };
    }

    juce::Point<float> at(double beat, double bpm) {
        return {(float)panel.getViewState().beatToX(beat), (float)editor.valueToY(bpm)};
    }
    // The Snap key; no paint follows, so the lane has to see the new setting by itself.
    void snapOff() {
        panel.keyPressed(juce::KeyPress('j', juce::ModifierKeys(), 'j'));
        ASSERT_FALSE(panel.getViewState().snapEnabled);
    }
    void add(double beat, double bpm) {
        synth::ui::test::sendDoubleClick(editor, at(beat, bpm));
        lane.sync(); // the reload the lane runs once the gesture has unwound
    }
    void drag(juce::Point<float> from, juce::Point<float> to) {
        dragAcross(editor, from, to);
        lane.sync();
    }
    bool key(int code, int mods) {
        const bool used = editor.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0));
        lane.sync();
        return used;
    }
    const synth::TempoChangeList& changes() const { return transport.getDocumentState().changes; }
    double beatOf(int index) const { return transport.getTempoMap().beatOf(changes().items[(size_t)index].position()); }
};
} // namespace

TEST(TempoLaneSnapTest, WithSnapOnAQuarterAPointAddedOnBeatThreeStaysThereAndTheTempoChangesThere) {
    SnapLane f;
    f.panel.setSnapValue(Snap::Quarter);
    f.add(6.2, 80.0);
    ASSERT_EQ(f.changes().count, 1);
    EXPECT_EQ(f.changes().items[0].position(), TempoPosition(1, 2.0));
    const auto& map = f.transport.getTempoMap();
    EXPECT_DOUBLE_EQ(map.bpmAtBeat(5.99), 120.0);
    EXPECT_NEAR(map.bpmAtBeat(6.0), 80.0, 4.0);
    ASSERT_EQ(f.lane.shownPointsForTest().size(), 2u);
    EXPECT_DOUBLE_EQ(f.lane.shownPointsForTest()[1].beat, 6.0);
}

// The Snap picker, its keys and the switch all count for the very next gesture, with no paint between.
TEST(TempoLaneSnapTest, EverySnapSettingHoldsForTheNextPointWithNoPaintBetween) {
    struct Case {
        Snap snap;
        double pressed, lands;
    };
    for (const auto& c : {Case{Snap::Bar, 6.6, 8.0}, Case{Snap::Quarter, 6.6, 7.0},
                          Case{Snap::QuarterTriplet, 6.6, 20.0 / 3.0}, Case{Snap::QuarterDotted, 7.0, 7.5}}) {
        SnapLane f;
        f.panel.setSnapValue(Snap::Whole);
        f.panel.setSnapValue(c.snap);
        f.add(c.pressed, 80.0);
        ASSERT_EQ(f.changes().count, 1);
        EXPECT_NEAR(f.beatOf(0), c.lands, 1e-9) << (int)c.snap;
    }
    SnapLane f;
    f.panel.setSnapValue(Snap::Bar);
    f.snapOff();
    f.add(6.6, 80.0);
    ASSERT_EQ(f.changes().count, 1);
    EXPECT_NEAR(f.beatOf(0), 6.6, 0.5 / 24.0 + kTick) << "free: where the pixel is";
}

TEST(TempoLaneSnapTest, WithSnapOffADragLandsAnywhereAsOneUndoStepAndKeepsThePointSelected) {
    SnapLane f({{1, 80.0, 0, 0, false, 2.0}});
    f.snapOff();
    f.drag(f.at(6.0, 80.0), f.at(6.0, 80.0) + juce::Point<float>(17.0f, 0.0f));
    EXPECT_EQ(f.edits, 1);
    ASSERT_EQ(f.changes().count, 1);
    const double moved = 6.0 + 17.0 / 24.0;
    EXPECT_NEAR(f.beatOf(0), moved, kTick);
    EXPECT_FALSE(f.changes().items[0].position().onBarLine());
    EXPECT_EQ(f.editor.getPointSelection().size(), 1) << "the reload keeps the moved point selected";

    ASSERT_TRUE(f.undo.undo());
    f.lane.sync();
    EXPECT_DOUBLE_EQ(f.beatOf(0), 6.0) << "one undo puts it back";
    ASSERT_TRUE(f.undo.redo());
    EXPECT_NEAR(f.beatOf(0), moved, kTick);
}

TEST(TempoLaneSnapTest, AltArrowsStepByTheGridAndFinelyWithSnapOffPressAfterPress) {
    SnapLane f({{1, 80.0, 0, 0, false, 2.0}});
    f.panel.setSnapValue(Snap::Eighth);
    f.editor.getPointSelection().setSelection({6.0});
    f.editor.getPointSelection().setCursor(6.0);
    EXPECT_TRUE(f.key(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier));
    EXPECT_DOUBLE_EQ(f.beatOf(0), 6.5);
    f.snapOff();
    const double nudge = 4.0 / 24.0; // four pixels
    EXPECT_TRUE(f.key(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier));
    EXPECT_NEAR(f.beatOf(0), 6.5 + nudge, kTick);
    EXPECT_TRUE(f.key(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier));
    EXPECT_NEAR(f.beatOf(0), 6.5 + 2 * nudge, 2 * kTick) << "the second press still has its point";
    EXPECT_EQ(f.edits, 3) << "one step each";
}

// Dragging bar 1's tempo down wanders sideways: rounding to bars used to absorb it.
TEST(TempoLaneSnapTest, DraggingTheFirstPointChangesBarOnesTempoAndLeavesNoSecondPoint) {
    SnapLane f;
    f.snapOff();
    const auto from = f.at(0.0, 120.0) + juce::Point<float>(1.0f, 0.0f);
    f.editor.mouseDown(makeClickEvent(f.editor, from, leftButton()));
    const auto to = juce::Point<float>(from.x + 30.0f, (float)f.editor.valueToY(80.0));
    f.editor.mouseDrag(makeDragEvent(f.editor, to, from, leftButton()));
    ASSERT_EQ(f.editor.getDragMovedPointsForTest().size(), 1u);
    EXPECT_EQ(f.editor.getDragMovedPointsForTest()[0].beat, 0.0) << "it never leaves the song's start on the way";
    f.editor.mouseUp(makeDragEvent(f.editor, to, from, leftButton()));
    f.lane.sync();
    EXPECT_NEAR(f.transport.getDocumentState().bpm, 80.0, 4.0);
    EXPECT_EQ(f.changes().count, 0);
    ASSERT_EQ(f.lane.shownPointsForTest().size(), 1u);
    EXPECT_EQ(f.lane.shownPointsForTest()[0].beat, 0.0);
    EXPECT_EQ(f.editor.getPointSelection().size(), 1);
}

TEST(TempoLaneSnapTest, AFullSongSaysWhyAStrokeIsRefusedAndKeepsItsPoints) {
    SnapLane f;
    synth::TempoChangeList full;
    for (int bar = 1; bar <= synth::kMaxTempoChanges; ++bar)
        ASSERT_TRUE(full.put({bar, 100.0 + bar, 0, 0}));
    ASSERT_TRUE(f.transport.setTempoChanges(full));
    f.lane.sync();
    f.panel.setSnapValue(Snap::Quarter);
    f.add(6.0, 80.0);
    EXPECT_EQ(f.message, "The song has no room for more changes");
    EXPECT_EQ(f.edits, 0);
    EXPECT_EQ(f.changes(), full);
    EXPECT_EQ(f.lane.shownPointsForTest().size(), 1u + synth::kMaxTempoChanges) << "the lane shows the song again";
}

TEST(TempoLaneSnapTest, TheTooltipNoLongerPromisesBars) {
    SnapLane f;
    EXPECT_FALSE(f.editor.getTooltip().contains("snap to bars"));
    EXPECT_TRUE(f.editor.getTooltip().contains("follow Snap"));
}
