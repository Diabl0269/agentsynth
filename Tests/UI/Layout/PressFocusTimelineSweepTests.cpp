// PressFocusTimelineSweepTests.cpp -- the timeline's rows of the press-focus table (PressFocusSweep.h): track headers,
// automation lane headers, their chips and points, modulator rows, take lanes and the piano roll's notes. Also what a
// right press may not do there: change a selection the pressed item is already in, or edit anything.
#include "../Timeline/AutomationLanes/AutomationLanesModulatorHost.h"
#include "../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "PressFocusSweep.h"
#include "Timeline/TakeComp.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneControlChip.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneControlStrip.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"

namespace {

using synth::test::press_focus::centreOf;
using synth::test::press_focus::leftClick;
using synth::test::press_focus::Press;
using synth::test::press_focus::Spot;
using synth::testmode::Button;

bool holdsKeys(juce::Component* c) { return c != nullptr && c->hasKeyboardFocus(false); }

int focusedOf(juce::Component* first, juce::Component* second) {
    return holdsKeys(first) ? 0 : holdsKeys(second) ? 1 : -1;
}

// A point of `c` where a press lands on `c` itself.
Spot bareSpot(juce::Component* c) {
    if (c != nullptr)
        for (int y = 3; y < c->getHeight(); y += 2)
            for (int x = 3; x < c->getWidth(); x += 2)
                if (c->getComponentAt(x, y) == c)
                    return {c, {x, y}};
    return {};
}

class PressFocusTimelineSweep : public synth::test::press_focus::PressFocusWindow {
protected:
    void SetUp() override {
        PressFocusWindow::SetUp();
        if (IsSkipped())
            return;
        rig_ = std::make_unique<modulator_rows_test::HostedLanes>();
        bass_ = doc().addTrack(synth::TrackKind::Midi, "Bass");
        lead_ = doc().addTrack(synth::TrackKind::Midi, "Lead");
        show(panel());
    }
    void TearDown() override {
        PressFocusWindow::TearDown();
        rig_.reset();
    }
    synth::TimelineDoc& doc() { return rig_->f.doc; }
    synth::ui::TimelinePanelComponent& panel() { return rig_->f.panel; }

    std::unique_ptr<modulator_rows_test::HostedLanes> rig_;
    synth::TrackId bass_, lead_;
};

} // namespace

TEST_F(PressFocusTimelineSweep, TheTrackHeaders) {
    sweep({"track header", [&](int i) { return bareSpot(panel().getTrackHeaderAt(i)); },
           [&] {
               const int row = panel().getFocusedTrackIndexForTest();
               return holdsKeys(panel().getTrackHeaderAt(row)) ? row : -1;
           }});
}

// A right press on a part of the row (its name, a button) does what one on the row's background does.
TEST_F(PressFocusTimelineSweep, ARightPressOnATracksNameMovesTheKeysToItsRow) {
    ASSERT_TRUE(synth::test::real_keys::takeFocus(helper_));
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    leftClick(bareSpot(panel().getTrackHeaderAt(0)));
    auto* header = panel().getTrackHeaderAt(1);
    juce::Label* name = nullptr;
    for (auto* child : header->getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->getText() == "Lead")
            name = label;
    ASSERT_NE(name, nullptr);
    Press press(centreOf(name), Button::right);
    EXPECT_EQ(panel().getFocusedTrackIndexForTest(), 1);
    EXPECT_TRUE(holdsKeys(panel().getTrackHeaderAt(1)));
    EXPECT_TRUE(synth::ui::focusMarksShown());
}

TEST_F(PressFocusTimelineSweep, ARightPressInsideASelectionOfTracksKeepsIt) {
    ASSERT_TRUE(synth::test::real_keys::takeFocus(helper_));
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    panel().selectTracks({bass_, lead_}, bass_);
    Press(bareSpot(panel().getTrackHeaderAt(1)), Button::right).release();
    EXPECT_EQ(panel().getFocusedTrackIndexForTest(), 1);
    EXPECT_TRUE(panel().getTrackHeaderAt(0)->isSelected()) << "the other selected track stays selected";
    EXPECT_TRUE(panel().getTrackHeaderAt(1)->isSelected());
}

TEST_F(PressFocusTimelineSweep, TheAutomationLaneHeadersTheirChipsAndTheModulatorRows) {
    rig_->host.modulators = {modulator_rows_test::lfoInfo("1"), modulator_rows_test::lfoInfo("2")};
    const auto cutoff = rig_->f.addLane(bass_, "cutoff");
    const auto resonance = rig_->f.addLane(bass_, "resonance");
    panel().setTrackAutomationExpanded(bass_, true);
    synth::test::flushMessageQueue();
    const auto header = [&](int i) { return panel().laneHeaderForTest(i == 0 ? cutoff : resonance); };
    ASSERT_TRUE(header(0) != nullptr && header(1) != nullptr);
    sweep({"automation lane header", [&](int i) { return bareSpot(header(i)); },
           [&] { return focusedOf(header(0), header(1)); }});

    const auto chip = [&](int i) -> juce::Component* {
        for (auto* child : header(i)->getControlStrip().getChildren())
            if (child->isShowing() && dynamic_cast<synth::ui::LaneControlChip*>(child) != nullptr)
                return child;
        return nullptr;
    };
    sweep({"automation lane chip", [&](int i) { return centreOf(chip(i)); },
           [&] { return focusedOf(chip(0), chip(1)); }});

    const auto row = [&](int i) { return panel().modulatorRowForTest(cutoff, i); };
    ASSERT_TRUE(row(0) != nullptr && row(1) != nullptr);
    sweep({"modulator row", [&](int i) { return bareSpot(row(i)); }, [&] { return focusedOf(row(0), row(1)); }});

    // The names are part of the row for a press: the keys go to the row, not to the place they were.
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    ASSERT_TRUE(synth::test::real_keys::takeFocus(helper_));
    Press(Spot{header(1), header(1)->getNameButton().getBounds().getCentre()}, Button::right).release();
    EXPECT_TRUE(holdsKeys(header(1))) << "a right press on a lane's name";
    Press(Spot{row(1), row(1)->getNameButton().getBounds().getCentre()}, Button::right).release();
    EXPECT_TRUE(holdsKeys(row(1))) << "a right press on a modulator's name";
}

TEST_F(PressFocusTimelineSweep, TheAutomationLanePoints) {
    const auto lane = rig_->f.addLane(bass_, "cutoff");
    for (const double beat : {1.0, 3.0, 5.0})
        ASSERT_TRUE(doc().addBreakpoint(lane, beat, 50.0));
    panel().setTrackAutomationExpanded(bass_, true);
    synth::test::flushMessageQueue();
    auto* editor = panel().laneEditorForTest(lane);
    ASSERT_NE(editor, nullptr);
    const auto point = [&](double beat) { return Spot{editor, editor->getHandleRectForTest(beat).getCentre()}; };
    sweep({"automation lane point", [&](int i) { return point(i == 0 ? 1.0 : 3.0); },
           [&] {
               const auto cursor = editor->getPointSelection().getCursor();
               return cursor == 1.0 ? 0 : cursor == 3.0 ? 1 : -1;
           }});

    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    editor->getPointSelection().setSelection({1.0, 3.0, 5.0});
    Press(point(5.0), Button::right).release();
    EXPECT_EQ(editor->getPointSelection().size(), 3) << "a right press on a selected point keeps the selection";
    EXPECT_EQ(editor->getPointSelection().getCursor(), 5.0);
}

TEST_F(PressFocusTimelineSweep, TheTakeHeaders) {
    std::vector<synth::Take> takes;
    for (int i = 0; i < 3; ++i)
        takes.push_back({"Audio/take-" + juce::String(i + 1) + ".wav", 0.0, 0.0, 8.0, {}});
    const auto audio = doc().addTrack(synth::TrackKind::Audio, "Voice");
    ASSERT_TRUE(synth::addTakes(doc(), audio, takes, {0.5}));
    auto& lanes = panel().takeLanes();
    lanes.setExpanded(audio, true);
    lanes.landMotionForTest();
    synth::test::flushMessageQueue();
    const auto header = [&](int i) { return lanes.headerFor({audio, doc().getTrack(audio)->takeLanes[(size_t)i].id}); };
    ASSERT_TRUE(header(0) != nullptr && header(1) != nullptr);
    sweep({"take header", [&](int i) { return bareSpot(header(i)); }, [&] { return focusedOf(header(0), header(1)); }});
}

TEST_F(PressFocusTimelineSweep, ThePianoRollNotes) {
    const auto clip = doc().addClip(bass_, 0.0, 8.0, "Clip");
    std::vector<synth::NoteId> notes;
    for (int i = 0; i < 3; ++i) {
        synth::MidiNote note;
        note.startBeat = 2.0 * i;
        note.pitch = 60 + i;
        note.lengthBeats = 1.0;
        notes.push_back(doc().addNote(clip, note));
    }
    panel().openPianoRoll(clip);
    synth::test::flushMessageQueue();
    auto& roll = panel().getPianoRoll();
    ASSERT_TRUE(roll.isShowing());
    const auto spot = [&](int i) {
        const auto geometry = roll.getShownGeometryForTest(notes[(size_t)i]);
        const int y = (roll.yForPitch(geometry.pitch) + roll.yForPitch(geometry.pitch - 1)) / 2;
        return Spot{&roll, {juce::roundToInt(roll.beatToX(geometry.startBeat + 0.5)), y}};
    };
    auto& selection = roll.getSelectionForTest();
    sweep({"piano roll note", spot, [&] {
               const auto selected = selection.getSelected();
               return selected.size() != 1 ? -1 : selected[0] == notes[0] ? 0 : selected[0] == notes[1] ? 1 : -1;
           }});

    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    selection.setSelection(notes);
    Press(spot(2), Button::right).release();
    EXPECT_EQ(selection.getSelected(), notes) << "a right press on a selected note keeps the selection";
}
