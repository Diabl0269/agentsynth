// TimelinePanelAuthoringGestureTests.cpp
//
// Authoring gestures reaching the panel: a double-click on empty MIDI lane space creates a
// clip and opens the piano roll on it; panel-scoped keys (J snap toggle, L loop toggle, P loop
// the selection) and the ruler's piano-roll mapping override; and removing clips: a clip removed by any editing path
// shrinks away instead of popping out, and an undo grows it back (docs/layout/animation.md "Delete and undo
// animation"). Every delete path runs on a MIDI and an audio clip, and what must not leave a picture behind (a glue, a
// split, a trim, a removed track, a load) is here too.

#include "AI/AIProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "ProjectBundle.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelinePanelTestEvents.h"
#include "Transport/TransportService.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/EdgeAutoScroll.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TrackColour.h"
#include "UserSettings.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <set>

// ============================================================================
// 6. Authoring gestures reaching the panel. The lane-area half of the gesture (snapping, length,
//    one undo step) lives in Tests/UI/Timeline/TimelineClipLane/TimelineClipLaneAuthoringTests.cpp; the import half in
//    Tests/Project/AssetManagerTests.cpp.
// ============================================================================

// The panel's onClipDoubleClicked -> openPianoRoll wiring has to cover the clip a double-click on
// EMPTY MIDI lane space just created, not only an existing one being reopened.
TEST(TimelinePanelComponentTest, DoubleClickOnEmptyMidiLaneCreatesAClipAndOpensThePianoRoll) {
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    panel.setTimelineDoc(&doc);
    panel.setSize(1200, 320);
    panel.getViewState().pixelsPerBeat = 40.0;
    panel.getViewState().firstVisibleBeat = 0.0;
    panel.getViewState().snap = synth::ui::TimelineViewState::Snap::Bar;

    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    ASSERT_TRUE(trackId.isValid());
    ASSERT_FALSE(panel.isPianoRollOpen());

    auto& lane = panel.getClipLaneArea();
    lane.mouseDoubleClick(makeClickEvent(lane, {200.0f, (float)(lane.getRowHeight() / 2)}));

    ASSERT_NE(doc.getTrack(trackId), nullptr);
    ASSERT_EQ(doc.getTrack(trackId)->clips.size(), 1u);
    const auto& clip = doc.getTrack(trackId)->clips[0];
    EXPECT_DOUBLE_EQ(clip.startBeat, 4.0) << "x = 200 px -> beat 5.0, floored onto the bar grid";
    EXPECT_DOUBLE_EQ(clip.lengthBeats, 4.0);
    ASSERT_TRUE(panel.isPianoRollOpen()) << "the user lands in the note editor, ready to draw";
    EXPECT_EQ(panel.getPianoRoll().getClipId(), clip.id);
    EXPECT_FALSE(lane.isVisible()) << "the piano roll replaced the lanes, same as reopening a clip";
}

// ============================================================================
// Panel-scoped keys (J = snap toggle, L = loop toggle, P = loop the selection) and the ruler's
// piano-roll mapping override.
// ============================================================================

// J, Cubase's snap key. Q used to do this and now belongs to the roll's quantise, so a bare Q must
// no longer reach the snap switch at all.
TEST(TimelinePanelComponentTest, JKeyTogglesSnapEnabledAndQNoLongerDoes) {
    synth::ui::TimelinePanelComponent panel;
    panel.setSize(1000, 300);
    ASSERT_TRUE(panel.getViewState().snapEnabled);

    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('j')));
    EXPECT_FALSE(panel.getViewState().snapEnabled);
    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('j')));
    EXPECT_TRUE(panel.getViewState().snapEnabled);

    EXPECT_FALSE(panel.keyPressed(juce::KeyPress('q'))) << "Q is the roll's quantise now, not snap";
    EXPECT_TRUE(panel.getViewState().snapEnabled) << "and it left the switch alone";
}

// The transport bar's own Snap button flips the same shared switch and mirrors its state — including
// when the flip came from somewhere else (the J key here).
TEST(TimelinePanelComponentTest, SnapToggleButtonFlipsAndMirrorsSnapEnabled) {
    synth::ui::TimelinePanelComponent panel;
    panel.setSize(1000, 300);
    auto& button = panel.getSnapToggleButton();
    ASSERT_TRUE(panel.getViewState().snapEnabled);
    EXPECT_TRUE(button.getToggleState());

    button.onClick();
    EXPECT_FALSE(panel.getViewState().snapEnabled);
    EXPECT_FALSE(button.getToggleState());

    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('j')));
    EXPECT_TRUE(button.getToggleState()) << "a J-key flip re-lights the button";
}

TEST(TimelinePanelComponentTest, PickingADivisionReEnablesSnap) {
    synth::ui::TimelinePanelComponent panel;
    panel.getViewState().snapEnabled = false;
    panel.getSnapCombo().setSelectedId(4, juce::sendNotificationSync); // "1/2"
    EXPECT_TRUE(panel.getViewState().snapEnabled) << "choosing a grid size means 'snap to THIS'";
    EXPECT_EQ(panel.getViewState().snap, synth::ui::TimelineViewState::Snap::Half);
}

// Bare L is the global transportToggleLoop command (MainComponent dispatches it from every region), so the panel lets
// it bubble up instead of handling it itself; GlobalLoopKeyTests.cpp proves the key toggles the loop.
TEST(TimelinePanelComponentTest, BareLIsNotThePanelsOwnKeyAndBubblesToTheApp) {
    synth::ui::TimelinePanelComponent panel;
    synth::TransportService transport;
    transport.prepare(48000.0, 512);
    ASSERT_TRUE(transport.setLoop(2.0, 6.0, false));
    transport.tick(512);
    panel.setTransport(&transport);

    EXPECT_FALSE(panel.keyPressed(juce::KeyPress('l')));
    transport.tick(512);
    EXPECT_FALSE(transport.getPositionSnapshot().looping);
}

TEST(TimelinePanelComponentTest, PKeyLoopsTheSelectedClipsFromPanelScope) {
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    synth::TransportService transport;
    transport.prepare(48000.0, 512);
    panel.setTransport(&transport);
    panel.setTimelineDoc(&doc);

    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    const auto clipA = doc.addClip(trackId, 4.0, 4.0, "A");
    const auto clipB = doc.addClip(trackId, 12.0, 2.0, "B");
    ASSERT_TRUE(clipA.isValid());
    ASSERT_TRUE(clipB.isValid());

    EXPECT_FALSE(panel.keyPressed(juce::KeyPress('p'))) << "no selection -> the key falls through";

    panel.getClipSelection().setSelection({clipA, clipB});
    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('p')));
    transport.tick(512);
    const auto snap = transport.getPositionSnapshot();
    EXPECT_TRUE(snap.looping);
    EXPECT_DOUBLE_EQ(snap.loopStartPpq, 4.0);
    EXPECT_DOUBLE_EQ(snap.loopEndPpq, 14.0) << "the span covers the whole multi-clip selection";
}

// With the "timelineLoopSelectionArms" preference off, P places the locators but leaves the loop
// switch exactly as it was (Cubase's reading); L is then what arms it.
TEST(TimelinePanelComponentTest, PKeyRespectsTheLoopSelectionArmsPreference) {
    juce::PropertiesFile::Options opts;
    opts.applicationName = "Agent Synth Timeline LoopArms Test";
    opts.folderName = "Agent Synth Timeline LoopArms Test";
    opts.filenameSuffix = "settings";
    opts.osxLibrarySubFolder = "Application Support";
    opts.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::ApplicationProperties props;
    props.setStorageParameters(opts);
    if (auto* s = props.getUserSettings())
        s->setValue("timelineLoopSelectionArms", "0");

    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    synth::TransportService transport;
    transport.prepare(48000.0, 512);
    panel.setTransport(&transport);
    panel.setTimelineDoc(&doc);
    panel.setApplicationProperties(&props);

    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    const auto clipId = doc.addClip(trackId, 4.0, 4.0, "A");
    ASSERT_TRUE(clipId.isValid());
    panel.getClipSelection().setSelection({clipId});

    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('p')));
    transport.tick(512);
    auto snap = transport.getPositionSnapshot();
    EXPECT_FALSE(snap.looping) << "preference off: locators only, looping untouched";
    EXPECT_DOUBLE_EQ(snap.loopStartPpq, 4.0);
    EXPECT_DOUBLE_EQ(snap.loopEndPpq, 8.0);

    // Already-armed looping stays armed — the preference suppresses the ARM, it never disarms.
    ASSERT_TRUE(transport.setLoop(0.0, 2.0, true));
    transport.tick(512);
    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('p')));
    transport.tick(512);
    snap = transport.getPositionSnapshot();
    EXPECT_TRUE(snap.looping);
    EXPECT_DOUBLE_EQ(snap.loopStartPpq, 4.0);

    if (auto* s = props.getUserSettings())
        s->getFile().deleteFile();
}

TEST(TimelinePanelComponentTest, PKeyWithThePianoRollOpenLoopsTheEditedClip) {
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    synth::TransportService transport;
    transport.prepare(48000.0, 512);
    panel.setTransport(&transport);
    panel.setTimelineDoc(&doc);
    panel.setSize(1200, 320);

    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    const auto clipId = doc.addClip(trackId, 8.0, 4.0, "Clip");
    ASSERT_TRUE(clipId.isValid());
    panel.openPianoRoll(clipId);
    ASSERT_TRUE(panel.isPianoRollOpen());

    EXPECT_TRUE(panel.keyPressed(juce::KeyPress('p')));
    transport.tick(512);
    const auto snap = transport.getPositionSnapshot();
    EXPECT_TRUE(snap.looping);
    EXPECT_DOUBLE_EQ(snap.loopStartPpq, 8.0);
    EXPECT_DOUBLE_EQ(snap.loopEndPpq, 12.0);
}

// While the roll is open the ruler mirrors the ROLL's mapping (offset by the keys gutter), so its
// bar numbers show the edited clip's real timeline position; closing restores the shared mapping.
TEST(TimelinePanelComponentTest, PianoRollOpenInstallsTheRulerMappingOverride) {
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    panel.setTimelineDoc(&doc);
    panel.setSize(1200, 320);

    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    const auto clipId = doc.addClip(trackId, 20.0, 4.0, "Clip"); // bar 6 in 4/4
    ASSERT_TRUE(clipId.isValid());
    ASSERT_FALSE(panel.getRuler().hasMappingOverrideForTest());

    panel.openPianoRoll(clipId);
    ASSERT_TRUE(panel.isPianoRollOpen());
    EXPECT_TRUE(panel.getRuler().hasMappingOverrideForTest());
    // The roll framed the clip with its start at the keys gutter's right edge — beat 20, i.e. the
    // ruler above now starts labelling from bar 6, not bar 1.
    EXPECT_DOUBLE_EQ(panel.getPianoRoll().getFirstVisibleBeat(), 20.0);

    panel.closePianoRoll();
    EXPECT_FALSE(panel.getRuler().hasMappingOverrideForTest());
}

// The override's OFFSET (not just its presence) has to track the scale-assist panel's width: the
// roll's grid starts at leftGutterWidth(), which grows by kScalePanelWidth while that panel is
// open, and PianoRollComponent::setScalePanelVisible's onHorizontalViewChanged fire (relayed by
// TimelinePanelComponent's wiring) is what keeps the ruler's ticks/scrub hit-testing from sitting
// 170px left of the grid whenever the panel is toggled open while the roll is already showing.
TEST(TimelinePanelComponentTest, PianoRollOpenTracksTheScalePanelWidthInTheRulerOverride) {
    synth::TimelineDoc doc;
    synth::ui::TimelinePanelComponent panel;
    panel.setTimelineDoc(&doc);
    panel.setSize(1200, 320);

    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    const auto clipId = doc.addClip(trackId, 20.0, 4.0, "Clip");
    ASSERT_TRUE(clipId.isValid());

    panel.openPianoRoll(clipId);
    ASSERT_TRUE(panel.isPianoRollOpen());
    ASSERT_TRUE(panel.getRuler().hasMappingOverrideForTest());
    EXPECT_EQ(panel.getRuler().getMappingOverrideOffsetForTest(), synth::ui::PianoRollComponent::kKeysColumnWidth)
        << "panel closed: the offset is the keys gutter alone";

    auto& roll = panel.getPianoRoll();
    ASSERT_FALSE(roll.getScaleAssistPanel().isVisible()) << "closed by default";
    const juce::Point<float> scaleButtonCentre((float)roll.getScaleButtonBounds().getCentreX(),
                                               (float)roll.getScaleButtonBounds().getCentreY());

    // The roll's mouseDown ignores anything but a left-button press, so the synthetic click has to
    // carry the button modifier (unlike the ruler, which takes any press).
    const juce::ModifierKeys leftButton(juce::ModifierKeys::leftButtonModifier);
    roll.mouseDown(makeClickEvent(roll, scaleButtonCentre, leftButton)); // toggle the scale panel ON
    ASSERT_TRUE(roll.getScaleAssistPanel().isVisible());
    EXPECT_EQ(panel.getRuler().getMappingOverrideOffsetForTest(),
              synth::ui::PianoRollComponent::kKeysColumnWidth + synth::ui::PianoRollComponent::kScalePanelWidth)
        << "panel open: the offset grows by kScalePanelWidth";

    roll.mouseDown(makeClickEvent(roll, scaleButtonCentre, leftButton)); // toggle it back OFF
    ASSERT_FALSE(roll.getScaleAssistPanel().isVisible());
    EXPECT_EQ(panel.getRuler().getMappingOverrideOffsetForTest(), synth::ui::PianoRollComponent::kKeysColumnWidth)
        << "closing the panel must restore the narrower offset";
}

// ============================================================================
// Removing clips: the picture each delete path leaves behind.
// ============================================================================
using synth::ClipId;
using synth::TimelineDoc;
using synth::TrackId;
using synth::TrackKind;
using synth::ui::AnimationMode;
using synth::ui::TimelineClipLaneArea;

namespace {

constexpr double kSpb = 0.5;

struct ModeGuard {
    explicit ModeGuard(AnimationMode mode) { synth::ui::setAnimationMode(mode); }
    ~ModeGuard() { synth::ui::setAnimationMode(AnimationMode::followSystem); }
};

// One track with a clip over [0,4) and one over [8,12).
struct DeleteRig {
    TimelineDoc doc;
    AppUndoManager undo;
    std::unique_ptr<synth::ui::TimelinePanelComponent> panel;
    TrackId track;
    ClipId first, second;

    explicit DeleteRig(bool audio = false) {
        track = doc.addTrack(audio ? TrackKind::Audio : TrackKind::Midi, "A");
        first = addClip(0.0, audio);
        second = addClip(8.0, audio);
        panel = std::make_unique<synth::ui::TimelinePanelComponent>();
        panel->setSize(1400, 500);
        panel->setUndoManager(&undo);
        panel->setTimelineDoc(&doc);
        lane().refreshFromDoc();
        lane().getClipGlideForTest().forceAnimateForTest(true);
        exits().forceAnimateForTest(true);
    }
    ~DeleteRig() {
        panel.reset();
        undo.clearUndoHistory();
    }
    ClipId addClip(double start, bool audio = false) {
        const auto id = doc.addClip(track, start, 4.0, "clip");
        if (audio)
            EXPECT_TRUE(doc.setClipAsset(id, "Audio/take.wav", 0.0));
        return id;
    }
    TimelineClipLaneArea& lane() { return panel->getClipLaneArea(); }
    synth::ui::ClipLaneEnterExit& exits() { return lane().getEnterExitForTest(); }
    std::set<std::int64_t> ghostIds() {
        std::set<std::int64_t> ids;
        for (const auto& ghost : exits().ghosts())
            ids.insert(ghost.clip.id.value);
        return ids;
    }
    void select(std::vector<ClipId> ids) { panel->getClipSelection().setSelection(ids); }
    juce::Point<float> centre(ClipId id) { return lane().getClipRect(id).getCentre().toFloat(); }
    void edit(const std::function<void()>& mutation) { undo.recordTimelineChange(doc, mutation); }
};

enum class Path { DeleteKey, Backspace, PanelKey, ContextMenu, EraseTool, Cut, Range, RangeCloseGap, ClearBars };

void removeFirst(DeleteRig& r, Path path) {
    const juce::KeyPress del(juce::KeyPress::deleteKey);
    switch (path) {
    case Path::DeleteKey:
        r.select({r.first});
        EXPECT_TRUE(r.lane().keyPressed(del));
        break;
    case Path::Backspace:
        r.select({r.first});
        EXPECT_TRUE(r.lane().keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey)));
        break;
    case Path::PanelKey:
        r.select({r.first});
        EXPECT_TRUE(r.panel->keyPressed(del));
        break;
    case Path::ContextMenu:
        r.lane().applyClipContextChoice(r.first, TimelineClipLaneArea::ClipContextChoice::Delete, 0.0);
        break;
    case Path::EraseTool: {
        r.panel->setActiveTool(synth::ui::EditTool::Erase);
        const auto at = r.centre(r.first);
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        r.lane().mouseDown(makeClickEvent(r.lane(), at, left));
        r.lane().mouseUp(makeClickEvent(r.lane(), at, left));
        break;
    }
    case Path::Cut:
        r.select({r.first});
        EXPECT_TRUE(r.panel->cutSelectedClips());
        break;
    case Path::Range:
    case Path::RangeCloseGap:
        r.lane().setRange(r.track, 0.0, r.track, 4.0);
        EXPECT_TRUE(r.lane().keyPressed(juce::KeyPress(
            juce::KeyPress::deleteKey,
            path == Path::RangeCloseGap ? juce::ModifierKeys::shiftModifier : juce::ModifierKeys::noModifiers, 0)));
        break;
    case Path::ClearBars: // the assistant's "clear bars": the same range delete, straight on the doc
        r.edit([&] { r.doc.deleteRange({r.track}, 0.0, 4.0, false, kSpb); });
        break;
    }
}

struct DeletePathCase {
    Path path;
    const char* name;
    bool audio;
};

class ClipDeletePaths : public ::testing::TestWithParam<DeletePathCase> {};

std::vector<DeletePathCase> deletePathCases() {
    std::vector<DeletePathCase> cases;
    const std::pair<Path, const char*> paths[] = {
        {Path::DeleteKey, "DeleteKey"}, {Path::Backspace, "Backspace"},
        {Path::PanelKey, "PanelKey"},   {Path::ContextMenu, "Menu"},
        {Path::EraseTool, "Erase"},     {Path::Cut, "Cut"},
        {Path::Range, "Range"},         {Path::RangeCloseGap, "RangeCloseGap"},
        {Path::ClearBars, "ClearBars"}};
    for (const auto& [path, name] : paths)
        for (const bool audio : {false, true})
            cases.push_back({path, name, audio});
    return cases;
}

} // namespace

// Regression test for FRO3429: a deleted clip was gone on the next frame; only its undo moved.
TEST_P(ClipDeletePaths, TheClipShrinksAwayAndUndoGrowsItBack) {
    ModeGuard full(AnimationMode::full);
    DeleteRig r(GetParam().audio);
    const auto resting = r.lane().getClipRect(r.first);
    ASSERT_FALSE(resting.isEmpty());

    if (GetParam().path == Path::PanelKey) { // the root forwards Delete only while the keys are on it
        r.panel->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        r.panel->setVisible(true);
        r.panel->grabKeyboardFocus();
        if (!r.panel->hasKeyboardFocus(false))
            GTEST_SKIP() << "no keyboard focus without a window server";
    }

    removeFirst(r, GetParam().path);

    ASSERT_EQ(r.doc.getClip(r.first), nullptr);
    EXPECT_EQ(r.ghostIds(), std::set<std::int64_t>{r.first.value});
    ASSERT_TRUE(r.exits().isExitingForTest()) << "running on the first frame after the delete";
    EXPECT_EQ(r.exits().ghosts().front().rect, resting) << "it leaves from where it rested";
    const auto path = GetParam().path;
    const bool wasSelected =
        path == Path::DeleteKey || path == Path::Backspace || path == Path::PanelKey || path == Path::Cut;
    EXPECT_EQ(r.exits().ghosts().front().selected, wasSelected) << "it keeps the look it had";
    EXPECT_FLOAT_EQ(r.exits().scale(), 1.0f);
    r.exits().stepForTest(90.0);
    EXPECT_GT(r.exits().scale(), 0.0f);
    EXPECT_LT(r.exits().scale(), 1.0f);

    ASSERT_TRUE(r.undo.undo());
    ASSERT_NE(r.doc.getClip(r.first), nullptr);
    EXPECT_TRUE(r.exits().ghosts().empty()) << "an undo mid-exit takes the picture back";
    EXPECT_FALSE(r.exits().isExitingForTest());
    EXPECT_TRUE(r.lane().getClipGlideForTest().isAnimating()) << "and the clip grows back";
    EXPECT_LT(r.lane().getDrawnClipRectForTest(r.first).getWidth(), resting.getWidth());
}

INSTANTIATE_TEST_SUITE_P(EveryDeletePath, ClipDeletePaths, ::testing::ValuesIn(deletePathCases()),
                         [](const ::testing::TestParamInfo<DeletePathCase>& info) {
                             return std::string(info.param.name) + (info.param.audio ? "Audio" : "Midi");
                         });

TEST(ClipDeleteExit, EveryClipOfAMultiSelectionShrinksAwayByKeyAndByCut) {
    ModeGuard full(AnimationMode::full);
    for (const bool cut : {false, true}) {
        DeleteRig r;
        r.select({r.first, r.second});
        if (cut)
            ASSERT_TRUE(r.panel->cutSelectedClips());
        else
            ASSERT_TRUE(r.lane().keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        EXPECT_EQ(r.ghostIds(), (std::set<std::int64_t>{r.first.value, r.second.value})) << (cut ? "cut" : "delete");
    }
}

TEST(ClipDeleteExit, ASecondDeleteMidExitLetsTheFirstCarryOnFromWhereItIs) {
    ModeGuard full(AnimationMode::full);
    DeleteRig r;
    removeFirst(r, Path::ContextMenu);
    r.exits().stepForTest(90.0);
    const float half = r.exits().scale();

    r.lane().applyClipContextChoice(r.second, TimelineClipLaneArea::ClipContextChoice::Delete, 8.0);

    ASSERT_EQ(r.ghostIds(), (std::set<std::int64_t>{r.first.value, r.second.value}));
    for (const auto& ghost : r.exits().ghosts())
        EXPECT_FLOAT_EQ(r.exits().scaleOf(ghost), ghost.clip.id == r.first ? half : 1.0f) << "no jump";
}

TEST(ClipDeleteExit, ClosingTheGapGlidesTheLaterClipIntoTheHoleAsTheDeletedOneShrinks) {
    ModeGuard full(AnimationMode::full);
    DeleteRig r;
    const auto from = r.lane().getClipRect(r.second);
    removeFirst(r, Path::RangeCloseGap);
    ASSERT_LT(r.lane().getClipRect(r.second).getX(), from.getX());
    EXPECT_EQ(r.lane().getDrawnClipRectForTest(r.second), from) << "it starts where it was";
    EXPECT_EQ(r.ghostIds(), std::set<std::int64_t>{r.first.value});
}

// The audio clip editor's "delete selection": two splits, then the middle piece is removed, each its own notification.
TEST(ClipDeleteExit, RemovingThePieceASplitMadeShowsThatPieceAndNotTheSplitsOldPicture) {
    ModeGuard full(AnimationMode::full);
    DeleteRig r(true);
    ClipId middle;
    r.edit([&] {
        middle = r.doc.splitClipAtTempo(r.first, 1.0, kSpb).second;
        r.doc.splitClipAtTempo(middle, 1.0, kSpb);
        r.doc.removeClip(middle);
    });
    EXPECT_EQ(r.ghostIds(), std::set<std::int64_t>{middle.value});
    EXPECT_FALSE(r.exits().ghosts().front().cover);
}

TEST(ClipDeleteExit, AGlueASplitATrimARemovedTrackAShutLaneARewriteAndALoadLeaveNoPicture) {
    ModeGuard full(AnimationMode::full);
    {
        DeleteRig r;
        ASSERT_TRUE(r.doc.joinClips(r.first, r.second));
        EXPECT_TRUE(r.exits().ghosts().empty()) << "glue: the survivor grew over the clip it took in";
    }
    {
        DeleteRig r;
        ASSERT_TRUE(r.doc.splitClip(r.first, 2.0).second.isValid());
        for (const auto& ghost : r.exits().ghosts())
            EXPECT_TRUE(ghost.cover) << "split: only the old picture fading off its halves";
    }
    {
        DeleteRig r;
        ASSERT_TRUE(r.doc.resizeClip(r.first, 2.0));
        EXPECT_TRUE(r.exits().ghosts().empty()) << "trim";
    }
    {
        DeleteRig r;
        ASSERT_TRUE(r.doc.removeTrack(r.track));
        EXPECT_TRUE(r.exits().ghosts().empty()) << "the clips go with their row";
    }
    {
        DeleteRig r(true); // only an audio track has take lanes
        const auto lane = r.doc.addTakeLane(r.track);
        ASSERT_TRUE(lane.isValid());
        const auto take = r.doc.addClip(synth::ClipRow{r.track, lane}, 0.0, 4.0, "take");
        ASSERT_TRUE(r.doc.removeClip(take));
        EXPECT_TRUE(r.exits().ghosts().empty()) << "a clip nobody could see";
    }
    {
        DeleteRig r; // a recording or a generated part writing over a clip
        {
            const TimelineDoc::NotificationBatch oneRefresh(r.doc);
            r.doc.removeClip(r.first);
            r.addClip(0.0);
        }
        EXPECT_TRUE(r.exits().ghosts().empty()) << "the new clip lies where the old one was";
    }
    {
        DeleteRig r(true); // closing a take lane hides its clips, it removes none
        const auto lane = r.doc.addTakeLane(r.track);
        ASSERT_TRUE(lane.isValid());
        ASSERT_TRUE(r.doc.addClip(synth::ClipRow{r.track, lane}, 0.0, 4.0, "take").isValid());
        r.panel->takeLanes().setExpanded(r.track, true);
        r.panel->takeLanes().setExpanded(r.track, false);
        r.lane().refreshFromDoc();
        EXPECT_TRUE(r.exits().ghosts().empty()) << "a shut lane";
    }
    {
        DeleteRig r;
        TimelineDoc other;
        other.addTrack(TrackKind::Midi, "Other");
        ASSERT_TRUE(r.doc.fromVar(other.toVar()));
        EXPECT_TRUE(r.exits().ghosts().empty()) << "a load";
    }
}

TEST(ClipDeleteExit, ADeleteInsideARepeatedSectionShrinksAway) {
    ModeGuard full(AnimationMode::full);
    DeleteRig r;
    const auto verse = r.doc.makeSection(0.0, 4.0, "Verse", 0, kSpb);
    ASSERT_TRUE(r.doc.placeSection(verse, 16.0, synth::SectionDropMode::MakeRoom, kSpb).isValid());
    r.lane().getClipGlideForTest().stepForTest(600.0);
    r.exits().stepForTest(600.0);

    r.lane().applyClipContextChoice(r.first, TimelineClipLaneArea::ClipContextChoice::Delete, 0.0);

    ASSERT_EQ(r.doc.getClip(r.first), nullptr);
    EXPECT_EQ(r.ghostIds().count(r.first.value), 1u);
}

TEST(ClipDeleteExit, UnderReduceMotionADeletedClipFadesAndWithAnimationsOffItIsSimplyGone) {
    {
        ModeGuard reduced(AnimationMode::reduced);
        DeleteRig r;
        removeFirst(r, Path::DeleteKey);
        ASSERT_TRUE(r.exits().isExitingForTest());
        r.exits().stepForTest(40.0);
        EXPECT_FLOAT_EQ(r.exits().scale(), 1.0f);
        EXPECT_LT(r.exits().alpha(), 1.0f);
    }
    ModeGuard off(AnimationMode::off);
    DeleteRig r;
    removeFirst(r, Path::DeleteKey);
    EXPECT_FALSE(r.exits().isExitingForTest());
    EXPECT_TRUE(r.exits().ghosts().empty());
}
