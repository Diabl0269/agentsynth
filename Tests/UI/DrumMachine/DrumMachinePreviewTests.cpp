// Play clip and the buttons that open the drum machine: the grid's loop control (button, Space, every way it ends), the
// panel's wiring to the app's host, and opening the grid on a Drum Kit track (the clip under the playhead, else the
// empty grid at the end of this file).

#include "../PianoRoll/PianoRollTestHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/DrumMachine/DrumRowLabels.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <cmath>

using synth::ui::DrumMachineComponent;

namespace {

// A host the grid's Play clip is wired to, recording what it was asked and answering with a beat the test controls.
struct PreviewLog {
    std::vector<std::pair<double, double>> starts;
    int stops = 0;
    bool accept = true;
    double beat = std::nan("");
    std::vector<bool> changes;

    void wire(DrumMachineComponent& grid) {
        grid.onStartClipPreview = [this](double start, double end) {
            starts.emplace_back(start, end);
            return accept;
        };
        grid.onStopClipPreview = [this] { ++stops; };
        grid.clipPreviewBeat = [this] { return beat; };
        grid.onClipPreviewChanged = [this](bool on) { changes.push_back(on); };
    }
};

struct PlayFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    DrumMachineComponent grid;
    PreviewLog log;
    synth::TrackId track;
    ClipId clip;

    explicit PlayFixture(double clipStart = 16.0, double clipLength = 4.0) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        track = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(track, clipStart, clipLength, "Beat 1");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 320);
        log.wire(grid);
        grid.openClip(clip);
    }

    void clickPlayClip() {
        auto& button = grid.getPlayClipButton();
        button.onClick();
    }
};

} // namespace

TEST(DrumMachinePlayClipTest, ClickingThePlayClipButtonStartsTheLoopOnTheClipsAbsoluteRange) {
    PlayFixture f;
    f.log.beat = 16.0;
    f.clickPlayClip();
    ASSERT_EQ(f.log.starts.size(), 1u);
    EXPECT_EQ(f.log.starts[0], std::make_pair(16.0, 20.0)) << "the clip's own start and end, not clip-relative beats";
    EXPECT_TRUE(f.grid.isClipPreviewing());
    EXPECT_EQ(f.log.changes, (std::vector<bool>{true}));
}

TEST(DrumMachinePlayClipTest, WhileLoopingTheButtonReadsStopClipAndIsLitAndAClickStopsIt) {
    PlayFixture f;
    auto& button = f.grid.getPlayClipButton();
    EXPECT_EQ(button.getTitle(), "Play clip");
    EXPECT_FALSE(button.getToggleState());
    f.log.beat = 16.0;
    f.clickPlayClip();
    EXPECT_EQ(button.getTitle(), "Stop clip");
    EXPECT_EQ(button.getButtonText(), "Stop clip");
    EXPECT_TRUE(button.getToggleState()) << "the lit (accent) state";

    f.clickPlayClip();
    EXPECT_FALSE(f.grid.isClipPreviewing());
    EXPECT_EQ(f.log.stops, 1);
    EXPECT_EQ(button.getTitle(), "Play clip");
    EXPECT_FALSE(button.getToggleState());
    EXPECT_EQ(f.log.changes, (std::vector<bool>{true, false}));
}

TEST(DrumMachinePlayClipTest, TheButtonIsATabStopWithATooltipNamingTheShortcut) {
    PlayFixture f;
    auto& button = f.grid.getPlayClipButton();
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    EXPECT_TRUE(button.isVisible());
    EXPECT_TRUE(button.getTooltip().contains("Space")) << button.getTooltip();

    ShortcutManager manager;
    manager.setBinding("drumMachinePlayClip", juce::KeyPress('p'));
    f.grid.setShortcutManager(&manager);
    EXPECT_TRUE(f.grid.getPlayClipButton().getTooltip().contains("p")) << "the tooltip follows a rebind";
    EXPECT_FALSE(f.grid.getPlayClipButton().getTooltip().contains("Space"));
}

TEST(DrumMachinePlayClipTest, ShiftSpaceTogglesPlayClipPlainSpaceIsLeftToTheTransportAndReturnStillTogglesAHit) {
    PlayFixture f;
    f.log.beat = 16.0;
    f.grid.setFocusCell({f.grid.rowOfPitch(38), 3});

    const juce::KeyPress shiftSpace(juce::KeyPress::spaceKey, juce::ModifierKeys(juce::ModifierKeys::shiftModifier), 0);
    EXPECT_FALSE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "plain Space bubbles to the transport";
    EXPECT_FALSE(f.grid.isClipPreviewing());
    EXPECT_TRUE(f.grid.keyPressed(shiftSpace));
    EXPECT_TRUE(f.grid.isClipPreviewing());
    EXPECT_TRUE(f.doc.getClip(f.clip)->notes.empty()) << "Space no longer toggles a hit";
    EXPECT_TRUE(f.grid.keyPressed(shiftSpace));
    EXPECT_FALSE(f.grid.isClipPreviewing());

    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(f.doc.getClip(f.clip)->notes.size(), 1u);
    EXPECT_FALSE(f.grid.isClipPreviewing());
}

TEST(DrumMachinePlayClipTest, ShiftSpaceFollowsTheRebindableAction) {
    PlayFixture f;
    f.log.beat = 16.0;
    ShortcutManager manager;
    f.grid.setShortcutManager(&manager);
    const juce::KeyPress shiftSpace(juce::KeyPress::spaceKey, juce::ModifierKeys(juce::ModifierKeys::shiftModifier), 0);
    EXPECT_TRUE(f.grid.keyPressed(shiftSpace)) << "Shift+Space is the default binding";
    EXPECT_TRUE(f.grid.isClipPreviewing());
    f.grid.stopClipPreview();

    manager.setBinding("drumMachinePlayClip", juce::KeyPress('p'));
    EXPECT_FALSE(f.grid.keyPressed(shiftSpace));
    EXPECT_FALSE(f.grid.isClipPreviewing());
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress('p')));
    EXPECT_TRUE(f.grid.isClipPreviewing());
}

TEST(DrumMachinePlayClipTest, AHostThatCannotPlayTheClipLeavesTheButtonAlone) {
    PlayFixture f;
    f.log.accept = false;
    f.clickPlayClip();
    EXPECT_FALSE(f.grid.isClipPreviewing());
    EXPECT_EQ(f.grid.getPlayClipButton().getTitle(), "Play clip");
    EXPECT_TRUE(f.log.changes.empty());
}

TEST(DrumMachinePlayClipTest, ClosingTheGridOpeningAnotherClipOrTheTransportPlayingStopsTheLoop) {
    {
        PlayFixture f;
        f.log.beat = 16.0;
        f.clickPlayClip();
        f.grid.closeGrid();
        EXPECT_FALSE(f.grid.isClipPreviewing());
        EXPECT_EQ(f.log.stops, 1);
    }
    {
        PlayFixture f;
        f.log.beat = 16.0;
        f.clickPlayClip();
        f.grid.openClip(f.doc.addClip(f.track, 0.0, 4.0, "Beat 2"));
        EXPECT_FALSE(f.grid.isClipPreviewing()) << "a loop belongs to the clip it was started on";
        EXPECT_EQ(f.log.stops, 1);
    }
    {
        PlayFixture f;
        f.log.beat = 16.0;
        f.clickPlayClip();
        f.grid.setTransportPlaying(false);
        EXPECT_TRUE(f.grid.isClipPreviewing()) << "a stopped song leaves the loop alone";
        f.grid.setTransportPlaying(true);
        EXPECT_FALSE(f.grid.isClipPreviewing()) << "the song takes over";
        EXPECT_EQ(f.log.stops, 1);
    }
}

TEST(DrumMachinePlayClipTest, DeletingTheClipStopsTheLoop) {
    PlayFixture f;
    f.log.beat = 16.0;
    f.clickPlayClip();
    ASSERT_TRUE(f.doc.removeClip(f.clip));
    f.grid.refreshFromDoc();
    EXPECT_FALSE(f.grid.isOpen());
    EXPECT_FALSE(f.grid.isClipPreviewing());
    EXPECT_EQ(f.log.stops, 1);
}

TEST(DrumMachinePlayClipTest, MovingOrResizingTheClipWhileLoopingLoopsTheNewRange) {
    PlayFixture f;
    f.log.beat = 16.0;
    f.clickPlayClip();
    ASSERT_TRUE(f.doc.moveClip(f.clip, 24.0));
    f.grid.refreshFromDoc();
    ASSERT_EQ(f.log.starts.size(), 2u);
    EXPECT_EQ(f.log.starts[1], std::make_pair(24.0, 28.0));
    EXPECT_TRUE(f.grid.isClipPreviewing());

    f.grid.refreshFromDoc();
    EXPECT_EQ(f.log.starts.size(), 2u) << "an unchanged clip is not restarted";
}

TEST(DrumMachinePlayClipTest, ALoopThatEndedByItselfIsNoticedFromThePlayheadFrame) {
    PlayFixture f;
    f.log.beat = 17.0;
    f.clickPlayClip();
    f.grid.setPlayheadBeat(0.0);
    EXPECT_TRUE(f.grid.isClipPreviewing());
    f.log.beat = std::nan(""); // the module ended it: the song started, or the track went
    f.grid.setPlayheadBeat(0.0);
    EXPECT_FALSE(f.grid.isClipPreviewing());
    EXPECT_EQ(f.log.changes, (std::vector<bool>{true, false}));
}

TEST(DrumMachinePlayClipTest, WhileLoopingThePlayheadLineFollowsTheLoopNotTheStoppedSong) {
    PlayFixture f;
    f.log.beat = 18.0;
    f.clickPlayClip();
    f.grid.setPlayheadBeat(0.0); // the overlay hands over the (stopped) song's position

    const auto render = [&f] {
        juce::Image image(juce::Image::ARGB, f.grid.getWidth(), f.grid.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        f.grid.paintEntireComponent(g, false);
        return image;
    };
    const auto looping = render();
    f.log.beat = 17.0;
    f.grid.setPlayheadBeat(0.0);
    const auto moved = render();
    const int y = f.grid.gridRegion().getCentreY();
    const int x = (int)std::lround(f.grid.beatToX(18.0));
    const int elsewhere = (int)std::lround(f.grid.beatToX(16.5));
    EXPECT_GT(rgbDistance(looping.getPixelAt(x, y), moved.getPixelAt(x, y)), 20.0) << "the line left beat 18 for 17";
    EXPECT_LT(rgbDistance(looping.getPixelAt(elsewhere, y), moved.getPixelAt(elsewhere, y)), 1.0);
}

//==============================================================================
// Wired into the panel, with a host that records the app-side calls.

namespace {

struct LoopHost : AuditionRecordingHost {
    synth::TrackId drumTrack;
    struct Start {
        synth::TrackId track;
        double start, end;
    };
    std::vector<Start> starts;
    std::vector<synth::TrackId> stops;
    double beat = std::nan("");
    bool drumKitRows(synth::TrackId t, synth::ui::KitRows*) const override { return t == drumTrack; }
    bool startClipPreview(synth::TrackId t, double a, double b) override {
        starts.push_back({t, a, b});
        return true;
    }
    void stopClipPreview(synth::TrackId t) override { stops.push_back(t); }
    double clipPreviewBeat(synth::TrackId) override { return beat; }
};

struct LoopPanel {
    TimelineDoc doc;
    AppUndoManager undo;
    LoopHost host;
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId drums;
    ClipId clip;

    LoopPanel() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        panel.setSize(1200, 360);
        panel.getViewState().pixelsPerBeat = 40.0;
        transport.prepare(48000.0, 512);
        panel.setTransport(&transport);
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        panel.setTrackHeaderHost(&host);
        drums = doc.addTrack(TrackKind::Midi, "Drums");
        host.drumTrack = drums;
        panel.resized();
    }
    ~LoopPanel() { panel.setTrackHeaderHost(nullptr); }

    void locate(double beat) {
        transport.locateBeat(beat);
        transport.tick(512);
    }
    void clickPlayClip() {
        auto& button = panel.getDrumMachine().getPlayClipButton();
        button.onClick();
    }
    int clipCount() { return (int)doc.getTrack(drums)->clips.size(); }
};

} // namespace

TEST(DrumMachinePanelPlayClipTest, PlayClipAsksTheHostToLoopTheClipOnItsTrackAndStopsWhenTheGridCloses) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 8.0, 4.0, "Beat 1");
    f.panel.openDrumMachine(f.clip);
    f.host.beat = 8.0;
    f.clickPlayClip();
    ASSERT_EQ(f.host.starts.size(), 1u);
    EXPECT_EQ(f.host.starts[0].track, f.drums);
    EXPECT_DOUBLE_EQ(f.host.starts[0].start, 8.0);
    EXPECT_DOUBLE_EQ(f.host.starts[0].end, 12.0);

    f.panel.closeDrumMachine();
    ASSERT_EQ(f.host.stops.size(), 1u);
    EXPECT_EQ(f.host.stops[0], f.drums);
}

TEST(DrumMachinePanelPlayClipTest, SwitchingToThePianoRollStopsTheLoop) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 0.0, 4.0, "Beat 1");
    f.panel.openDrumMachine(f.clip);
    f.host.beat = 0.0;
    f.clickPlayClip();
    f.panel.getDrumMachine().onPianoRollRequested(f.clip);
    EXPECT_EQ(f.host.stops.size(), 1u);
    EXPECT_TRUE(f.panel.isPianoRollOpen());
}

TEST(DrumMachinePanelPlayClipTest, TheTransportPlayingStopsTheLoopAtTheHost) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 0.0, 4.0, "Beat 1");
    f.panel.openDrumMachine(f.clip);
    f.host.beat = 0.0;
    f.clickPlayClip();
    ASSERT_TRUE(f.panel.getDrumMachine().isClipPreviewing());

    auto snapshot = f.transport.getPositionSnapshot();
    snapshot.playing = true;
    f.panel.updateFromTransport(snapshot, 0.0);
    EXPECT_FALSE(f.panel.getDrumMachine().isClipPreviewing());
    EXPECT_EQ(f.host.stops.size(), 1u);
}

TEST(DrumMachinePanelPlayClipTest, DeletingTheClipStopsTheLoopOnTheTrackItStartedOn) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 0.0, 4.0, "Beat 1");
    f.panel.openDrumMachine(f.clip);
    f.host.beat = 0.0;
    f.clickPlayClip();
    ASSERT_TRUE(f.doc.removeClip(f.clip));
    f.panel.getDrumMachine().refreshFromDoc();
    ASSERT_EQ(f.host.stops.size(), 1u);
    EXPECT_EQ(f.host.stops[0], f.drums) << "the track was latched at the start: the clip no longer says which";
}

TEST(DrumMachinePanelPlayClipTest, SwitchingProjectStopsTheLoop) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 0.0, 4.0, "Beat 1");
    f.panel.openDrumMachine(f.clip);
    f.host.beat = 0.0;
    f.clickPlayClip();
    TimelineDoc other;
    f.panel.setTimelineDoc(&other);
    EXPECT_FALSE(f.panel.getDrumMachine().isClipPreviewing());
    EXPECT_EQ(f.host.stops.size(), 1u);
    f.panel.setTimelineDoc(&f.doc);
}

TEST(DrumMachinePanelPlayClipTest, TheLoopKeepsThePlayheadFramesRunningWithTheTransportStopped) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 0.0, 4.0, "Beat 1");
    f.panel.openDrumMachine(f.clip);
    auto& playhead = f.panel.getPlayhead();
    EXPECT_FALSE(playhead.isPlayheadFrameRunning());
    f.host.beat = 0.0;
    f.clickPlayClip();
    EXPECT_TRUE(playhead.isPlayheadFrameRunning()) << "the same display frames the song uses, for the loop's beat";
    f.panel.getDrumMachine().stopClipPreview();
    EXPECT_FALSE(playhead.isPlayheadFrameRunning()) << "and they stop with it";
}

//==============================================================================
// "Drum machine" on a Drum Kit track.

// The audio thread's signature arrives a tick after the document's: the grid must be right at once and stay right.
TEST(DrumMachineOpenTest, TheSongsFirstTimeSignatureMovesTheOpenGridAtOnceAndThePollKeepsIt) {
    LoopPanel f;
    const auto clip = f.doc.addClip(f.drums, 0.0, 12.0, "Beat 1");
    f.panel.openDrumMachine(clip);
    f.panel.updateFromTransport(f.transport.getPositionSnapshot(), 0.0);
    f.doc.addNote(clip, makeNote(3.0, 36, 0.25));
    auto& grid = f.panel.getDrumMachine();
    f.transport.onTimeSignatureChanged = [&f] { f.panel.timeSignatureChanged(); };

    ASSERT_TRUE(f.transport.setTimeSignature(3, 4));
    const double step = f.doc.getClip(clip)->stepBeats(3.0);
    const auto expectCellsOfTheNewBar = [&](const char* when) {
        EXPECT_NEAR(grid.getStepBeats(), step, 1.0e-9) << when;
        EXPECT_EQ(grid.getStepCount(), (int)std::lround(12.0 / step)) << when;
        EXPECT_GT(grid.getCellVelocity(grid.rowOfPitch(36), (int)std::lround(3.0 / step)), 0) << when;
    };
    expectCellsOfTheNewBar("before the audio thread has it");
    f.panel.updateFromTransport(f.transport.getPositionSnapshot(), 0.0);
    f.transport.tick(512);
    f.panel.updateFromTransport(f.transport.getPositionSnapshot(), 0.0);
    expectCellsOfTheNewBar("after the poll");
}

TEST(DrumMachineOpenTest, WithAClipUnderThePlayheadItOpensThatClipAndAddsNothing) {
    LoopPanel f;
    f.clip = f.doc.addClip(f.drums, 8.0, 8.0, "Groove");
    f.doc.addClip(f.drums, 0.0, 4.0, "Intro");
    f.locate(10.0);
    f.undo.clearUndoHistory();
    ASSERT_TRUE(f.panel.openDrumMachineOnTrack(f.drums));
    EXPECT_EQ(f.clipCount(), 2);
    EXPECT_EQ(f.panel.getDrumMachine().getClipId(), f.clip);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineOpenTest, TheTrackHeaderButtonIsOnDrumKitTracksOnlyAndOpensTheGrid) {
    LoopPanel f;
    const auto keys = f.doc.addTrack(TrackKind::Midi, "Keys");
    f.panel.resized();
    synth::ui::TimelineTrackHeaderComponent *drumHeader = nullptr, *keysHeader = nullptr;
    for (int i = 0; i < f.panel.getTrackHeaderCount(); ++i) {
        auto* header = f.panel.getTrackHeaderAt(i);
        (header->getTrackId() == f.drums ? drumHeader : keysHeader) = header;
    }
    ASSERT_NE(drumHeader, nullptr);
    ASSERT_NE(keysHeader, nullptr);
    EXPECT_TRUE(drumHeader->getDrumMachineButton().isShowing() || drumHeader->getDrumMachineButton().isVisible());
    EXPECT_FALSE(keysHeader->getDrumMachineButton().isVisible()) << "a track that is not a Drum Kit has no button";
    EXPECT_EQ(keysHeader->getTrackId(), keys);

    auto& button = drumHeader->getDrumMachineButton();
    EXPECT_EQ(button.getTitle(), "Drum machine");
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    EXPECT_FALSE(button.getTooltip().isEmpty());
    button.onClick();
    EXPECT_TRUE(f.panel.getDrumMachine().isOpen());
    EXPECT_EQ(f.clipCount(), 0) << "an empty track gets no clip until a hit is made";
    EXPECT_TRUE(f.panel.getDrumMachine().isDraft());
}

//==============================================================================
// The empty grid: "Drum machine" where no clip is under the playhead adds nothing until the first hit, which makes the
// clip and the hit in one undo step; undo returns to the empty grid and redo brings the clip back into it.

namespace {

// The real panel, so the document listener and the header button's path are the app's own.
struct EmptyGrid {
    TimelineDoc doc;
    AppUndoManager undo;
    AuditionRecordingHost host; // no kit: the grid shows the default drum rows
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId drums;

    EmptyGrid() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        panel.setSize(1200, 360);
        panel.getViewState().pixelsPerBeat = 40.0;
        transport.prepare(48000.0, 512);
        panel.setTransport(&transport);
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        panel.setTrackHeaderHost(&host);
        drums = doc.addTrack(TrackKind::Midi, "Drums");
        panel.resized();
        undo.clearUndoHistory();
    }
    ~EmptyGrid() { panel.setTrackHeaderHost(nullptr); }

    DrumMachineComponent& grid() { return panel.getDrumMachine(); }
    bool open(double playhead = 0.0) {
        transport.locateBeat(playhead);
        transport.tick(512);
        return panel.openDrumMachineOnTrack(drums);
    }
    juce::Point<float> centre(int pitch, int step) {
        const int row = grid().rowOfPitch(pitch);
        EXPECT_GE(row, 0) << "pitch " << pitch << " has a row";
        return centreOf(grid().cellBounds(row, step));
    }
    void click(int pitch, int step) {
        const auto p = centre(pitch, step);
        grid().mouseDown(leftClick(grid(), p));
        grid().mouseUp(leftClick(grid(), p));
    }
    bool press(int keyCode) { return grid().keyPressed(juce::KeyPress(keyCode)); }
    const std::vector<synth::Clip>& clips() { return doc.getTrack(drums)->clips; }
    juce::String documentText() { return juce::JSON::toString(doc.toVar()); }

    void expectDraft(const char* when) {
        EXPECT_TRUE(grid().isDraft()) << when;
        EXPECT_TRUE(grid().isOpen()) << when;
        EXPECT_FALSE(grid().getClipId().isValid()) << when;
        EXPECT_EQ(grid().getTrackId(), drums) << when;
    }
    // One undo step holds the clip and its hits: undo returns to the open empty grid, redo brings both back.
    void expectOneStep(size_t hits) {
        ASSERT_EQ(clips().size(), 1u);
        EXPECT_EQ(clips()[0].name, "Beat 1");
        EXPECT_EQ(clips()[0].notes.size(), hits);
        EXPECT_EQ(grid().getClipId(), clips()[0].id);
        EXPECT_FALSE(grid().isDraft());
        for (int round = 0; round < 2; ++round) {
            ASSERT_TRUE(undo.undo());
            EXPECT_TRUE(clips().empty()) << "one undo takes the clip and the hits, round " << round;
            EXPECT_FALSE(undo.canUndo());
            expectDraft("after undo");
            ASSERT_TRUE(undo.redo());
            ASSERT_EQ(clips().size(), 1u);
            EXPECT_EQ(clips()[0].notes.size(), hits);
            EXPECT_EQ(grid().getClipId(), clips()[0].id) << "redo rebinds, round " << round;
            EXPECT_FALSE(grid().isDraft());
        }
    }
};

} // namespace

TEST(DrumMachineEmptyGridTest, OpeningAndClosingLeavesTheDocumentAndTheUndoStackUntouched) {
    EmptyGrid f;
    const auto before = f.documentText();
    const auto revision = f.doc.getRevision();
    ASSERT_TRUE(f.open(5.5));
    f.expectDraft("opened");
    ASSERT_NE(f.grid().draftClip(), nullptr);
    EXPECT_DOUBLE_EQ(f.grid().draftClip()->startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.grid().draftClip()->lengthBeats, 4.0);
    EXPECT_FLOAT_EQ(f.grid().draftOutlineAmount(), 1.0f);
    EXPECT_TRUE(f.grid().getAccessibilityValueText().contains("No clip yet, add a hit to make one"));
    EXPECT_TRUE(f.press(juce::KeyPress::escapeKey));
    EXPECT_FALSE(f.grid().isOpen());
    EXPECT_TRUE(f.clips().empty());
    EXPECT_FALSE(f.undo.canUndo());
    EXPECT_EQ(f.doc.getRevision(), revision);
    EXPECT_EQ(f.documentText(), before);
}

TEST(DrumMachineEmptyGridTest, TheFirstClickMakesTheClipAndTheHitAsOneUndoStep) {
    EmptyGrid f;
    ASSERT_TRUE(f.open(5.5));
    f.click(38, 4);
    EXPECT_FLOAT_EQ(f.grid().draftOutlineAmount(), 0.0f);
    ASSERT_EQ(f.clips().size(), 1u);
    EXPECT_DOUBLE_EQ(f.clips()[0].startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.clips()[0].lengthBeats, 4.0);
    f.expectOneStep(1);
}

TEST(DrumMachineEmptyGridTest, ReturnOnTheFocusedCellMakesTheClip) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    ASSERT_TRUE(f.press(juce::KeyPress::returnKey));
    f.expectOneStep(1);
}

TEST(DrumMachineEmptyGridTest, AStrokeMakesTheClipAndAllItsHitsAsOneUndoStep) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    auto& grid = f.grid();
    grid.mouseDown(leftClick(grid, f.centre(42, 0)));
    for (int step = 1; step < 4; ++step)
        grid.mouseDrag(leftDrag(grid, f.centre(42, step), f.centre(42, 0)));
    f.expectDraft("nothing is written while the stroke is live");
    grid.mouseUp(leftDrag(grid, f.centre(42, 3), f.centre(42, 0)));
    f.expectOneStep(4);
}

TEST(DrumMachineEmptyGridTest, APasteMakesTheClipAndItsHitsAsOneUndoStep) {
    EmptyGrid f;
    const auto other = f.doc.addClip(f.drums, 64.0, 4.0, "Source");
    f.doc.addNote(other, makeNote(0.0, 36, 0.25));
    f.doc.addNote(other, makeNote(1.0, 38, 0.25));
    f.panel.openDrumMachine(other);
    ASSERT_TRUE(f.grid().selectAllCells());
    ASSERT_TRUE(f.grid().copySelection());
    f.undo.clearUndoHistory();
    ASSERT_TRUE(f.open(0.0));
    f.expectDraft("on an empty bar");
    ASSERT_TRUE(f.grid().pasteSelection());
    ASSERT_EQ(f.clips().size(), 2u);
    EXPECT_EQ(f.clips()[0].notes.size(), 2u);
    EXPECT_EQ(f.clips()[0].name, "Beat 1");
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.clips().size(), 1u);
    EXPECT_FALSE(f.undo.canUndo());
    f.expectDraft("after undo");
}

TEST(DrumMachineEmptyGridTest, AStarterMakesTheClipAndItsHitsAsOneUndoStep) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    f.grid().fillWithStarter(synth::ui::drumideas::Style::House);
    ASSERT_EQ(f.clips().size(), 1u);
    ASSERT_FALSE(f.clips()[0].notes.empty());
    f.expectOneStep(f.clips()[0].notes.size());
}

TEST(DrumMachineEmptyGridTest, AFillMakesTheClipAndItsHitsAsOneUndoStep) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    f.grid().addFill(synth::ui::drumideas::Fill::SnareRoll, false);
    ASSERT_EQ(f.clips().size(), 1u);
    ASSERT_FALSE(f.clips()[0].notes.empty());
    f.expectOneStep(f.clips()[0].notes.size());
}

TEST(DrumMachineEmptyGridTest, ATakeMakesTheClipAndItsHitsAsOneUndoStepAndAnEmptyOneMakesNothing) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    f.grid().pickTake({}, 0);
    EXPECT_TRUE(f.clips().empty());
    EXPECT_FALSE(f.undo.canUndo());
    f.grid().pickTake({makeNote(0.0, 36, 0.25), makeNote(2.0, 38, 0.25)}, 1);
    f.expectOneStep(2);
}

TEST(DrumMachineEmptyGridTest, ANewClipAfterAnUndoneOneStillRebindsOnRedo) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    f.click(38, 4);
    ASSERT_TRUE(f.undo.undo());
    f.click(36, 0); // a second clip, on the redo branch the first one left
    f.expectOneStep(1);
    EXPECT_EQ(f.clips()[0].notes[0].pitch, 36);
}

TEST(DrumMachineEmptyGridTest, TheNewClipTakesTheNextFreeBeatNameAndIsSelected) {
    EmptyGrid f;
    f.doc.addClip(f.drums, 64.0, 4.0, "Beat 1");
    f.doc.addClip(f.drums, 72.0, 4.0, "Beat 2");
    ASSERT_TRUE(f.open());
    f.click(36, 0);
    ASSERT_EQ(f.clips().size(), 3u);
    EXPECT_EQ(f.clips()[0].name, "Beat 3");
    EXPECT_TRUE(f.panel.getClipSelection().contains(f.clips()[0].id));
}

TEST(DrumMachineEmptyGridTest, TheBarIsTheRealOneAfterATimeSignatureChange) {
    EmptyGrid f;
    synth::TempoChangeList changes;
    changes.put({1, 0.0, 7, 8});
    ASSERT_TRUE(f.transport.setTempoChanges(changes));
    ASSERT_TRUE(f.open(8.0)); // bars start at 0, 4 and 7.5
    ASSERT_NE(f.grid().draftClip(), nullptr);
    EXPECT_DOUBLE_EQ(f.grid().draftClip()->startBeat, 7.5);
    EXPECT_DOUBLE_EQ(f.grid().draftClip()->lengthBeats, 3.5);
}

TEST(DrumMachineEmptyGridTest, ALaterClipInTheBarEndsTheNewOneAndAnEarlierOneStartsIt) {
    {
        EmptyGrid f;
        f.doc.addClip(f.drums, 3.0, 4.0, "Later");
        ASSERT_TRUE(f.open(1.0));
        ASSERT_NE(f.grid().draftClip(), nullptr);
        EXPECT_DOUBLE_EQ(f.grid().draftClip()->startBeat, 0.0);
        EXPECT_DOUBLE_EQ(f.grid().draftClip()->lengthBeats, 3.0);
        f.click(36, 0);
        ASSERT_EQ(f.clips().size(), 2u);
        EXPECT_DOUBLE_EQ(f.clips()[0].lengthBeats, 3.0);
    }
    {
        EmptyGrid f;
        f.doc.addClip(f.drums, 2.0, 3.0, "Earlier"); // covers the start of bar 2
        ASSERT_TRUE(f.open(6.0));
        ASSERT_NE(f.grid().draftClip(), nullptr);
        EXPECT_DOUBLE_EQ(f.grid().draftClip()->startBeat, 5.0);
        EXPECT_DOUBLE_EQ(f.grid().draftClip()->lengthBeats, 3.0);
    }
}

TEST(DrumMachineEmptyGridTest, TheBoundsFollowClipsAddedWhileItIsOpenAndItClosesWhenNoRoomIsLeft) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    f.doc.addClip(f.drums, 2.0, 2.0, "Later");
    ASSERT_NE(f.grid().draftClip(), nullptr);
    EXPECT_DOUBLE_EQ(f.grid().draftClip()->lengthBeats, 2.0);
    f.doc.addClip(f.drums, 0.0, 2.0, "Rest");
    EXPECT_FALSE(f.grid().isOpen());
}

TEST(DrumMachineEmptyGridTest, ItClosesWhenItsTrackGoesOrAnotherProjectArrives) {
    {
        EmptyGrid f;
        ASSERT_TRUE(f.open());
        ASSERT_TRUE(f.doc.removeTrack(f.drums));
        EXPECT_FALSE(f.grid().isOpen());
    }
    {
        EmptyGrid f;
        ASSERT_TRUE(f.open());
        TimelineDoc other;
        f.panel.setTimelineDoc(&other);
        EXPECT_FALSE(f.grid().isOpen());
        f.panel.setTimelineDoc(&f.doc);
    }
    {
        EmptyGrid f;
        ASSERT_TRUE(f.open());
        ASSERT_TRUE(f.doc.fromVar(f.doc.toVar())); // a load, not an undo
        EXPECT_FALSE(f.grid().isOpen());
    }
    {
        EmptyGrid f;
        ASSERT_TRUE(f.open());
        synth::TrackFreeze freeze;
        freeze.assetRef = "Audio/freeze-1.wav";
        freeze.stripUuid = "strip";
        freeze.lengthBeats = 10.0;
        freeze.bpm = 120.0;
        ASSERT_TRUE(f.doc.setTrackFreeze(f.drums, freeze));
        EXPECT_FALSE(f.grid().isOpen()) << "a frozen track's grid closes";
    }
}

TEST(DrumMachineEmptyGridTest, AClipEmptiedOfItsHitsStaysAClipAndADeletedClipCloses) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    f.click(38, 4);
    f.click(38, 4);
    ASSERT_EQ(f.clips().size(), 1u);
    EXPECT_TRUE(f.clips()[0].notes.empty());
    EXPECT_FALSE(f.grid().isDraft());
    ASSERT_TRUE(f.doc.removeClip(f.clips()[0].id));
    EXPECT_FALSE(f.grid().isOpen()) << "an ordinary delete is not an undo";
}

TEST(DrumMachineEmptyGridTest, MuteSoloAndGridStayOffTheDocumentAndAreCarriedIntoTheClip) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    const auto revision = f.doc.getRevision();
    auto& grid = f.grid();
    grid.getStepsCombo().setCurrentName("1/16T", juce::sendNotificationSync);
    const auto press = [](juce::Button* button) {
        ASSERT_NE(button, nullptr);
        button->setToggleState(true, juce::dontSendNotification);
        button->onClick();
    };
    press(grid.getRowLabels().getMuteButton(36));
    press(grid.getRowLabels().getSoloButton(38));
    grid.setRowLength(42, 6);
    EXPECT_EQ(f.doc.getRevision(), revision);
    EXPECT_FALSE(f.undo.canUndo());
    ASSERT_NE(grid.draftClip(), nullptr);
    EXPECT_EQ(grid.draftClip()->mutedPitches, (std::vector<int>{36}));
    f.click(38, 0);
    ASSERT_EQ(f.clips().size(), 1u);
    const auto& clip = f.clips()[0];
    EXPECT_EQ(clip.drumStep.name(), "1/16T");
    EXPECT_EQ(clip.mutedPitches, (std::vector<int>{36}));
    EXPECT_EQ(clip.soloPitches, (std::vector<int>{38}));
    ASSERT_EQ(clip.drumRows.size(), 1u);
    EXPECT_EQ(clip.drumRows[0].pitch, 42);
    EXPECT_EQ(clip.drumRows[0].lengthSteps, 6);
    ASSERT_TRUE(f.undo.undo());
    f.expectDraft("after undo");
    EXPECT_EQ(grid.draftClip()->mutedPitches, (std::vector<int>{36})) << "the empty grid keeps its settings";
}

TEST(DrumMachineEmptyGridTest, TheControlsThatNeedAClipAreGreyedAndSayWhy) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    auto& grid = f.grid();
    auto& play = grid.getPlayClipButton();
    EXPECT_FALSE(play.isEnabled());
    EXPECT_EQ(play.getTooltip(), "Add a hit first");
    EXPECT_FALSE(grid.getViewSwitch().isSegmentEnabled(1));
    EXPECT_TRUE(grid.keyPressed(
        juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys(juce::ModifierKeys::shiftModifier), 0)));
    EXPECT_FALSE(grid.isClipPreviewing());
    EXPECT_EQ(grid.getLastAnnouncement(), "Add a hit first");
    const auto revision = f.doc.getRevision();
    grid.setSwing(0.6);
    grid.setHumanise(0.5);
    EXPECT_EQ(f.doc.getRevision(), revision);
    EXPECT_FALSE(f.undo.canUndo());

    f.click(36, 0);
    EXPECT_TRUE(play.isEnabled());
    EXPECT_NE(play.getTooltip(), "Add a hit first");
    EXPECT_TRUE(grid.getViewSwitch().isSegmentEnabled(1));
    ASSERT_TRUE(f.undo.undo());
    EXPECT_FALSE(play.isEnabled()) << "undo greys them again";
}

// The empty grid's header is a clip's header: at every editor width the same controls sit in the same places, none
// overlapping, and "No clip yet" has the room a clip's name would have.
TEST(DrumMachineEmptyGridTest, TheHeaderLaysOutLikeAClipsAtEveryWidth) {
    EmptyGrid f;
    ASSERT_TRUE(f.open());
    const int trackColumn = f.panel.getWidth() - f.grid().getWidth();
    const auto parts = [&f] {
        auto& grid = f.grid();
        std::vector<juce::Rectangle<int>> out;
        for (const juce::Component* c : {static_cast<juce::Component*>(&grid.getViewSwitch()),
                                         static_cast<juce::Component*>(&grid.getStepsCombo()),
                                         static_cast<juce::Component*>(&grid.getSwingField()),
                                         static_cast<juce::Component*>(&grid.getHumaniseField()),
                                         static_cast<juce::Component*>(&grid.getIdeasButton())})
            if (!c->getBounds().isEmpty())
                out.push_back(c->getBounds());
        if (grid.getMoreButton().isVisible())
            out.push_back(grid.getMoreButton().getBounds());
        return out;
    };
    for (const int width : {520, 660, 860, 1200}) {
        f.panel.setSize(trackColumn + width, 360);
        ASSERT_EQ(f.grid().getWidth(), width);
        const auto draft = parts();
        for (size_t i = 0; i < draft.size(); ++i) {
            EXPECT_LE(draft[i].getRight(), width) << width << ": part " << i;
            for (size_t j = i + 1; j < draft.size(); ++j)
                EXPECT_FALSE(draft[i].intersects(draft[j])) << width << ": parts " << i << " and " << j;
        }
        const int nameRoom =
            f.grid().getViewSwitch().getX() - synth::ui::clipEditorNameLeft(f.grid().getBackButtonBounds());
        const int textWidth = juce::GlyphArrangement::getStringWidthInt(
            juce::Font(juce::Font::getDefaultMonospacedFontName(), synth::theme::themeOf(f.grid()).type.value + 1.0f,
                       juce::Font::plain),
            "No clip yet");
        if (width >= 1200)
            EXPECT_GE(nameRoom, textWidth) << "the name is laid out in full";
        else
            EXPECT_LT(nameRoom, synth::ui::kClipNameMinWidth)
                << "the header this narrow has no name, a clip's or \"No clip yet\"";
        EmptyGrid real;
        real.panel.setSize(trackColumn + width, 360);
        real.panel.openDrumMachine(real.doc.addClip(real.drums, 0.0, 4.0, "Beat 1"));
        EXPECT_EQ(f.grid().getViewSwitch().getBounds(), real.grid().getViewSwitch().getBounds()) << width;
        EXPECT_EQ(f.grid().getIdeasButton().getBounds(), real.grid().getIdeasButton().getBounds()) << width;
        EXPECT_EQ(f.grid().getStepsCombo().getBounds(), real.grid().getStepsCombo().getBounds()) << width;
    }
}
