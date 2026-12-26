// TimelineClipLaneRowParityTests.cpp -- a take lane is a row of clips like a track's own: every gesture and key runs on
// both, and the two must end up the same. A gesture that means something else on a lane is listed with its reason, so
// a new difference cannot slip in unnoticed (docs/timeline/take-comping.md).
#include "TimelineClipLaneTestFixture.h"

#include "Timeline/TakeComp.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/TimelineRowLayout.h"
#include <functional>
#include <map>

using synth::ClipRow;
using synth::TakeLaneId;
using synth::TrackId;
using synth::ui::EditTool;
using synth::ui::LaneSlot;
using synth::ui::RowRef;

namespace {

// Clip a at beats 0 to 4 and clip b at 8 to 12 on the row under test: a track's own, or its first take lane. A second
// audio track lies below.
struct RowRig : ClipLaneFixture {
    bool onLane;
    TrackId track, below;
    TakeLaneId takeLane;
    ClipId a, b;

    explicit RowRig(bool lanes)
        : onLane(lanes) {
        track = doc.addTrack(TrackKind::Audio, "Vox");
        below = doc.addTrack(TrackKind::Audio, "Gtr");
        takeLane = doc.addTakeLane(track);
        lane.setTakeLaneHeights({{LaneSlot(lane.getRowHeight()), LaneSlot(lane.getRowHeight())}, {}});
        a = add(0.0, "Audio/a.wav");
        b = add(8.0, "Audio/b.wav");
    }

    ClipRow docRow() const { return onLane ? ClipRow{track, takeLane} : ClipRow(track); }
    RowRef row() const { return onLane ? RowRef(0, 0) : RowRef(0); }
    ClipId add(double start, const char* ref) {
        const auto id = doc.addClip(docRow(), start, 4.0, ref);
        doc.setClipAsset(id, ref, 0.0);
        return id;
    }
    juce::Point<float> at(double beat, RowRef where, float depth = 0.7f) const {
        const auto layout = lane.getRowLayout();
        return {(float)state.beatToX(beat), (float)layout.rowTop(where) + (float)layout.rowHeight(where) * depth};
    }
    juce::Point<float> at(double beat) const { return at(beat, row()); }
    void click(juce::Point<float> pos, int flags = 0) {
        lane.mouseDown(leftClick(lane, pos, flags));
        lane.mouseUp(leftClick(lane, pos, flags));
    }
    void drag(juce::Point<float> from, juce::Point<float> to, int flags = 0) {
        lane.mouseDown(leftClick(lane, from, flags));
        lane.mouseDrag(leftDrag(lane, (from + to) / 2.0f, from, flags));
        lane.mouseDrag(leftDrag(lane, to, from, flags));
        lane.mouseUp(leftDrag(lane, to, from, flags));
    }
    bool press(int code, int mods = 0) { return lane.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }

    // The clips on the row under test and what is selected, in words two rigs can be compared by.
    juce::String describe() const {
        juce::String text;
        if (const auto* clips = doc.getRowClips(docRow()))
            for (const auto& clip : *clips)
                text << clip.assetRef << " " << juce::String(clip.startBeat, 2) << "+"
                     << juce::String(clip.lengthBeats, 2) << " from " << juce::String(clip.sourceStartSeconds, 2)
                     << (clip.muted ? " muted" : "") << (selection.contains(clip.id) ? " selected" : "") << "; ";
        for (const auto& clip : doc.getTrack(below)->clips)
            text << "below: " << clip.assetRef << " " << juce::String(clip.startBeat, 2) << "; ";
        return text;
    }
};

struct Gesture {
    const char* name;
    std::function<void(RowRig&)> run;
    bool changesDoc = true;
};

constexpr int kShift = juce::ModifierKeys::shiftModifier, kCmd = juce::ModifierKeys::commandModifier,
              kAlt = juce::ModifierKeys::altModifier;

std::vector<Gesture> gestures() {
    const auto selectBoth = [](RowRig& r) {
        r.click(r.at(2));
        r.click(r.at(10), kShift);
    };
    return {
        {"click selects one", [](RowRig& r) { r.click(r.at(2)); }, false},
        {"shift-click adds one", selectBoth, false},
        {"marquee from empty space", [](RowRig& r) { r.drag(r.at(14, r.row(), 0.2f), r.at(9, r.row(), 0.8f)); }, false},
        {"drag moves", [](RowRig& r) { r.drag(r.at(2), r.at(5)); }},
        {"drag moves every selected clip",
         [=](RowRig& r) {
             selectBoth(r);
             r.drag(r.at(2), r.at(4));
         }},
        {"Option-drag copies", [](RowRig& r) { r.drag(r.at(2), r.at(18), kAlt); }},
        {"drag to another track", [](RowRig& r) { r.drag(r.at(2), r.at(2, RowRef(1))); }},
        {"drag the right edge",
         [](RowRig& r) { r.drag(r.at(4).translated(-3.0f, 0.0f), r.at(6).translated(-3.0f, 0.0f)); }},
        {"drag the left edge",
         [](RowRig& r) { r.drag(r.at(8).translated(3.0f, 0.0f), r.at(10).translated(3.0f, 0.0f)); }},
        {"Backspace deletes",
         [=](RowRig& r) {
             selectBoth(r);
             r.press(juce::KeyPress::backspaceKey);
         }},
        {"Cmd+D duplicates",
         [](RowRig& r) {
             r.click(r.at(2));
             r.press('d', kCmd);
         }},
        {"Option+Right moves by a step",
         [](RowRig& r) {
             r.click(r.at(2));
             r.press(juce::KeyPress::rightKey, kAlt);
         }},
        {"Right walks to the next clip",
         [](RowRig& r) {
             r.click(r.at(2));
             r.press(juce::KeyPress::rightKey);
         },
         false},
        {"Split tool",
         [](RowRig& r) {
             r.lane.setActiveTool(EditTool::Split);
             r.click(r.at(2));
         }},
        {"Glue tool",
         [](RowRig& r) {
             r.lane.setActiveTool(EditTool::Split);
             r.click(r.at(2));
             r.lane.setActiveTool(EditTool::Glue);
             r.click(r.at(1));
         }},
        {"Erase tool",
         [](RowRig& r) {
             r.lane.setActiveTool(EditTool::Erase);
             r.click(r.at(2));
         }},
        {"Mute tool",
         [](RowRig& r) {
             r.lane.setActiveTool(EditTool::Mute);
             r.click(r.at(2));
         }},
        {"Draw tool",
         [](RowRig& r) {
             r.lane.setActiveTool(EditTool::Draw);
             r.drag(r.at(14), r.at(18));
         },
         false},
        {"Range then Backspace",
         [](RowRig& r) {
             r.lane.setActiveTool(EditTool::Range);
             r.drag(r.at(2), r.at(10));
             r.press(juce::KeyPress::backspaceKey);
         }},
    };
}

} // namespace

TEST(TimelineClipLaneRowParityTests, EveryGestureDoesOnATakeLaneWhatItDoesOnATrack) {
    for (const auto& gesture : gestures()) {
        SCOPED_TRACE(gesture.name);
        RowRig onTrack(false), onLane(true);
        const auto start = onTrack.describe();
        ASSERT_EQ(start, onLane.describe());
        gesture.run(onTrack);
        gesture.run(onLane);
        EXPECT_EQ(onLane.describe(), onTrack.describe());
        if (gesture.changesDoc) {
            EXPECT_NE(onTrack.describe(), start) << "the gesture must do something, or it proves nothing";
        }
    }
}

// What a lane does differently, each on purpose.
TEST(TimelineClipLaneRowParityTests, RangeOnALaneAlsoMakesThatStretchThePlayingTake) {
    RowRig r(true);
    r.lane.setActiveTool(EditTool::Range);
    r.drag(r.at(1), r.at(3));
    const auto& played = r.doc.getTrack(r.track)->clips;
    ASSERT_EQ(played.size(), 1u);
    EXPECT_EQ(played[0].assetRef, "Audio/a.wav");
    EXPECT_DOUBLE_EQ(played[0].startBeat, 1.0);
    EXPECT_DOUBLE_EQ(played[0].lengthBeats, 2.0);
    EXPECT_TRUE(r.lane.getRangeSelection().hasWidth()) << "the stretch stays selected for copy and delete";
    ASSERT_TRUE(r.undo.undo());
    EXPECT_TRUE(r.doc.getTrack(r.track)->clips.empty()) << "one undo step";
}

TEST(TimelineClipLaneRowParityTests, ARangeOnATrackNeverTouchesItsLanes) {
    RowRig r(true);
    const auto before = r.describe();
    r.lane.setActiveTool(EditTool::Range);
    r.drag(r.at(1, RowRef(0)), r.at(10, RowRef(0)));
    r.press(juce::KeyPress::backspaceKey);
    EXPECT_EQ(r.describe(), before);
}

TEST(TimelineClipLaneRowParityTests, DraggingBetweenLanesTracksAndTheEmptyLaneIsOneStepEach) {
    RowRig r(true);
    r.drag(r.at(2), r.at(2, RowRef(0, 1))); // the empty lane becomes a real one
    ASSERT_EQ(r.doc.getTrack(r.track)->takeLanes.size(), 2u);
    EXPECT_EQ(r.doc.getRowForClip(r.a).lane, r.doc.getTrack(r.track)->takeLanes[1].id);
    ASSERT_TRUE(r.undo.undo());
    EXPECT_EQ(r.doc.getTrack(r.track)->takeLanes.size(), 1u) << "the lane it made goes with the move";
    EXPECT_EQ(r.doc.getRowForClip(r.a).lane, r.takeLane);

    r.drag(r.at(2), r.at(2, RowRef(0)));
    EXPECT_EQ(r.doc.getRowForClip(r.a), ClipRow(r.track));
    r.drag(r.at(2, RowRef(0)), r.at(2, RowRef(0, 0)));
    EXPECT_EQ(r.doc.getRowForClip(r.a).lane, r.takeLane) << "and back";
}

TEST(TimelineClipLaneRowParityTests, OptionUpAndDownMoveTheSelectionARowAtATime) {
    RowRig r(true);
    r.click(r.at(2));
    ASSERT_TRUE(r.press(juce::KeyPress::upKey, kAlt));
    EXPECT_EQ(r.doc.getRowForClip(r.a), ClipRow(r.track));
    ASSERT_TRUE(r.press(juce::KeyPress::downKey, kAlt));
    EXPECT_EQ(r.doc.getRowForClip(r.a).lane, r.takeLane);
    EXPECT_TRUE(r.selection.contains(r.a));
}

TEST(TimelineClipLaneRowParityTests, AMarqueeReachesTheLanesItCrosses) {
    RowRig r(true);
    const auto top = r.add(8.0, "Audio/b.wav");
    ASSERT_TRUE(r.doc.moveClipToTrack(top, r.track, 8.0));
    r.drag(r.at(14, RowRef(0), 0.2f), r.at(1, r.row(), 0.8f));
    EXPECT_TRUE(r.selection.contains(top));
    EXPECT_TRUE(r.selection.contains(r.a));
    EXPECT_TRUE(r.selection.contains(r.b));
}

TEST(TimelineClipLaneRowParityTests, TheRangeKeysPickABarStretchItAndPlayItOnReturn) {
    RowRig r(true);
    r.lane.setActiveTool(EditTool::Range);
    const auto key = [&](int code, int mods = 0) {
        return r.lane.handleLaneRangeKey(juce::KeyPress(code, juce::ModifierKeys(mods), 0), r.docRow());
    };
    ASSERT_TRUE(key(juce::KeyPress::rightKey));
    EXPECT_DOUBLE_EQ(r.lane.getRangeSelection().getStartBeat(), 0.0) << "the bar under the playhead first";
    EXPECT_DOUBLE_EQ(r.lane.getRangeSelection().getEndBeat(), 4.0);
    ASSERT_TRUE(key(juce::KeyPress::rightKey, kShift));
    EXPECT_DOUBLE_EQ(r.lane.getRangeSelection().getEndBeat(), 8.0);
    EXPECT_TRUE(r.doc.getTrack(r.track)->clips.empty()) << "picking plays nothing yet";
    ASSERT_TRUE(key(juce::KeyPress::returnKey));
    EXPECT_EQ(r.doc.getTrack(r.track)->clips.size(), 1u);
    ASSERT_TRUE(key(juce::KeyPress::escapeKey));
    EXPECT_FALSE(r.lane.getRangeSelection().hasWidth());
    r.lane.setActiveTool(EditTool::Select);
    EXPECT_FALSE(key(juce::KeyPress::rightKey)) << "with any other tool the arrows walk the clips";
}
