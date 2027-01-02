// Recording by playing (docs/timeline/punch.md#recording-by-playing): with punch on and a track armed, Play records the
// range on its own. Driven end to end with a fake input device and the 10 Hz poll between blocks.

#include "../../UI/Layout/NativeWindowTestGuard.h"
#include "MainComponentAudioTakesRig.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Layout/IconButton.h"
#include <gtest/gtest.h>

namespace {

class PunchRecordTest : public AudioTakesFlowTest {
protected:
    void SetUp() override {
        AudioTakesFlowTest::SetUp();
        ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
        buildInputPatch();
        startDevice(2);
    }

    synth::TransportService& transport() { return mc->getAudioEngine().getTransport(); }
    synth::ui::TimelineTransportBar& bar() { return mc->getTimelinePanel().getTransportBar(); }
    double beat() { return transport().getPositionSnapshot().ppq; }

    void setPunch(double in, double out) { transport().setPunch(in, out, true); }
    void setLoop(double start, double end) {
        transport().setLoop(start, end, true);
        driveBlocks(1);
    }
    void locate(double to) {
        transport().locateBeat(to);
        driveBlocks(1);
        mc->timerCallback();
    }
    void pressPlay() { bar().getPlayStopButton().onClick(); }

    // One poll's worth of playing, about 100 ms. The blocks run faster than real time, so a take longer than the
    // capture ring (2.7 s with its lead-in) could overrun it: keep the ranges here short.
    void oneTick() {
        driveBlocks((int)std::lround(0.1 * kRate / kBlock));
        mc->timerCallback();
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i)
            oneTick();
    }
    void playTo(double target) {
        for (int i = 0; i < 400 && beat() < target; ++i)
            oneTick();
        ASSERT_GE(beat(), target);
    }

    synth::TrackId armedMidiTrack() {
        auto& doc = mc->getTimelineDoc();
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Keys");
        EXPECT_TRUE(doc.setTrackArmed(track, true));
        return track;
    }
    void strike(int pitch) {
        auto& engine = mc->getAudioEngine();
        engine.handleIncomingMidiMessageFromSource("test-keys", juce::MidiMessage::noteOn(1, pitch, (juce::uint8)100));
        driveBlocks(8);
        engine.handleIncomingMidiMessageFromSource("test-keys", juce::MidiMessage::noteOff(1, pitch));
        driveBlocks(2);
        mc->timerCallback();
    }

    const std::vector<synth::Clip>& clipsOf(synth::TrackId track) {
        return mc->getTimelineDoc().getTrack(track)->clips;
    }
    int takeFiles() const {
        return bundleDir.getChildFile("Audio").getNumberOfChildFiles(juce::File::findFiles, "*.wav");
    }
    bool statusBarWaits() {
        return dynamic_cast<synth::ui::IconButton&>(mc->getStatusBar().getRecordButton()).isWaiting();
    }
    bool canUndo() { return mc->getUndoManager().canUndo(); }

    void expectRange(const synth::Clip& clip, double in, double out, double within = 0.01) {
        EXPECT_NEAR(clip.startBeat, in, within);
        EXPECT_NEAR(clip.startBeat + clip.lengthBeats, out, within);
    }
};

} // namespace

TEST_F(PunchRecordTest, PlayingThroughTheRangeRecordsExactlyItAndTheTransportRollsOn) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(8.0, 9.0);
    mc->getUndoManager().clearUndoHistory();

    pressPlay();
    EXPECT_TRUE(bar().isRecordingWaiting());
    EXPECT_FALSE(mc->isRecordingActiveForTest()) << "far before the range nothing is captured yet";
    playTo(7.0);
    EXPECT_TRUE(bar().isRecordingWaiting());
    EXPECT_TRUE(mc->isRecordingActiveForTest()) << "the capture starts before In so its first instant is in it";
    playTo(8.3);
    EXPECT_FALSE(bar().isRecordingWaiting());
    EXPECT_TRUE(bar().getRecordButton().getToggleState());
    playTo(9.5);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    EXPECT_FALSE(mc->isRecordingActiveForTest());
    EXPECT_TRUE(transport().getPositionSnapshot().playing);

    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], 8.0, 9.0);
    EXPECT_GT(clipsOf(vox)[0].sourceStartSeconds, 1.0) << "cut from a file that began before In";
    mc->simulateUndoClick();
    EXPECT_TRUE(clipsOf(vox).empty());
    EXPECT_FALSE(canUndo()) << "one take, one step";
}

TEST_F(PunchRecordTest, TheRestOfTheOldTakeStaysAsItWas) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    pressRecord();
    playTo(6.0);
    pressRecord();
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    const auto first = clipsOf(vox)[0].assetRef;
    transport().stop();
    oneTick();
    locate(0.0);
    setPunch(2.0, 4.0);
    pressPlay();
    playTo(5.0);
    ASSERT_EQ(clipsOf(vox).size(), 3u);
    for (const auto& clip : clipsOf(vox))
        EXPECT_EQ(clip.assetRef == first, clip.startBeat < 1.9 || clip.startBeat > 3.9) << clip.startBeat;
}

TEST_F(PunchRecordTest, AMidiAndAnAudioTrackPunchTogetherInOneUndoStep) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    const auto keys = armedMidiTrack();
    setPunch(2.0, 4.0);
    mc->getUndoManager().clearUndoHistory();
    pressPlay();
    playTo(1.0);
    strike(50);
    playTo(2.5);
    strike(60);
    playTo(4.5);
    strike(70);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    ASSERT_EQ(clipsOf(keys).size(), 1u);
    expectRange(clipsOf(keys)[0], 2.0, 4.0);
    ASSERT_EQ(clipsOf(keys)[0].notes.size(), 1u) << "the notes before In and after Out are only heard";
    EXPECT_EQ(clipsOf(keys)[0].notes[0].pitch, 60);
    mc->simulateUndoClick();
    EXPECT_TRUE(clipsOf(vox).empty());
    EXPECT_TRUE(clipsOf(keys).empty());
    EXPECT_FALSE(canUndo());
}

TEST_F(PunchRecordTest, PlayFromInsideTheRangeRecordsFromThePlayhead) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(2.0, 6.0);
    locate(4.0);
    const double from = beat();
    pressPlay();
    EXPECT_TRUE(mc->isRecordingActiveForTest());
    oneTick();
    EXPECT_FALSE(bar().isRecordingWaiting());
    EXPECT_TRUE(bar().getRecordButton().getToggleState());
    playTo(6.5);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], from, 6.0);
}

TEST_F(PunchRecordTest, NothingArmedRecordsNothingAndSaysSo) {
    const auto track = mc->getTimelineDoc().addTrack(synth::TrackKind::Audio, "Vox");
    setPunch(1.0, 2.0);
    pressPlay();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(),
              "Punch is on, but no track is armed - nothing will record");
    playTo(3.0);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    EXPECT_TRUE(clipsOf(track).empty());
}

TEST_F(PunchRecordTest, PastTheRangeRecordsNothingAndSaysSo) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(1.0, 2.0);
    locate(4.0);
    pressPlay();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(),
              "Punch is on, but the playhead is past the punch range - nothing will record");
    ticks(5);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    EXPECT_TRUE(clipsOf(vox).empty());
}

TEST_F(PunchRecordTest, PunchOffRecordsNothing) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    transport().setPunch(1.0, 2.0, false);
    pressPlay();
    playTo(3.0);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    EXPECT_TRUE(clipsOf(vox).empty());
}

TEST_F(PunchRecordTest, WhileLoopingOnlyTheFirstPassRecords) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    const auto keys = armedMidiTrack();
    setLoop(0.0, 4.0);
    setPunch(1.0, 3.0);
    pressPlay();
    playTo(1.5);
    strike(60);
    ticks(50); // over two more passes
    strike(61);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], 1.0, 3.0);
    ASSERT_EQ(clipsOf(keys).size(), 1u);
    EXPECT_EQ(clipsOf(keys)[0].notes.size(), 1u);
}

// The range is the whole loop, so Out is the wrap itself and the take is only seen to be over after it.
TEST_F(PunchRecordTest, ARangeThatEndsAtTheLoopEndStopsThere) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    const auto keys = armedMidiTrack();
    setLoop(0.0, 4.0);
    setPunch(2.0, 4.0);
    pressPlay();
    playTo(2.5);
    strike(60);
    ticks(30);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], 2.0, 4.0);
    ASSERT_EQ(clipsOf(keys).size(), 1u);
    expectRange(clipsOf(keys)[0], 2.0, 4.0);
}

// Play from past the range: the loop brings it round, and its In is the loop start, so the capture that catches the
// first instant began in the pass before.
TEST_F(PunchRecordTest, ARangeAtTheLoopStartIsRecordedFromItsFirstInstantAfterTheWrap) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    const auto keys = armedMidiTrack();
    setLoop(0.0, 8.0);
    setPunch(0.0, 2.0);
    locate(6.0);
    pressPlay();
    EXPECT_TRUE(bar().isRecordingWaiting());
    playTo(6.5);
    strike(50);
    EXPECT_TRUE(bar().isRecordingWaiting()) << "still in the pass before the range";
    for (int i = 0; i < 100 && beat() > 4.0; ++i)
        oneTick();
    EXPECT_FALSE(bar().isRecordingWaiting());
    strike(60);
    playTo(3.0);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], 0.0, 2.0);
    EXPECT_GT(clipsOf(vox)[0].sourceStartSeconds, 0.5);
    ASSERT_EQ(clipsOf(keys).size(), 1u);
    expectRange(clipsOf(keys)[0], 0.0, 2.0);
    ASSERT_EQ(clipsOf(keys)[0].notes.size(), 1u);
    EXPECT_EQ(clipsOf(keys)[0].notes[0].pitch, 60);
}

TEST_F(PunchRecordTest, StoppingBeforeTheRangeLeavesNoClipNoStepAndNoFile) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(4.0, 6.0);
    mc->getUndoManager().clearUndoHistory();
    pressPlay();
    playTo(3.0);
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    pressPlay();
    ticks(2);
    EXPECT_FALSE(mc->isRecordingActiveForTest());
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    EXPECT_TRUE(clipsOf(vox).empty());
    EXPECT_FALSE(canUndo());
    EXPECT_EQ(takeFiles(), 0);
}

TEST_F(PunchRecordTest, StoppingInsideTheRangeKeepsWhatWasPlayed) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(1.0, 6.0);
    pressPlay();
    playTo(3.0);
    pressPlay();
    ticks(2);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    EXPECT_NEAR(clipsOf(vox)[0].startBeat, 1.0, 0.01);
    EXPECT_NEAR(clipsOf(vox)[0].startBeat + clipsOf(vox)[0].lengthBeats, 3.0, 0.3);
}

TEST_F(PunchRecordTest, MovingThePlayheadInsideTheRangeEndsTheTakeThereAndANewPassRecordsAgain) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    const auto keys = armedMidiTrack();
    setPunch(2.0, 4.0);
    pressPlay();
    playTo(2.5);
    strike(60);
    playTo(3.3);
    const double left = beat();
    transport().locateBeat(0.0);
    oneTick();
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], 2.0, left, 0.05); // the jump lands one block on, and the block it lands in is kept
    ASSERT_EQ(clipsOf(keys).size(), 1u);
    expectRange(clipsOf(keys)[0], 2.0, left, 0.05);
    EXPECT_TRUE(bar().isRecordingWaiting()) << "the range is ahead again";
    playTo(4.5);
    ASSERT_EQ(clipsOf(vox).size(), 1u) << "the new take replaces the part take";
    expectRange(clipsOf(vox)[0], 2.0, 4.0);
}

TEST_F(PunchRecordTest, MovingTheRangeWhileWaitingMovesTheTake) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(3.0, 4.0);
    pressPlay();
    playTo(2.0);
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    setPunch(5.0, 6.0);
    playTo(4.5);
    EXPECT_TRUE(bar().isRecordingWaiting());
    EXPECT_TRUE(clipsOf(vox).empty());
    playTo(6.5);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    expectRange(clipsOf(vox)[0], 5.0, 6.0);
    EXPECT_EQ(takeFiles(), 1) << "the cancelled lead-in left no file";
}

TEST_F(PunchRecordTest, SwitchingPunchOffInsideTheRangeEndsAndKeepsTheTake) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(1.0, 6.0);
    pressPlay();
    playTo(3.0);
    transport().setPunch(1.0, 6.0, false);
    ticks(2);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    EXPECT_FALSE(mc->isRecordingActiveForTest());
    EXPECT_TRUE(transport().getPositionSnapshot().playing);
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    EXPECT_NEAR(clipsOf(vox)[0].startBeat, 1.0, 0.01);
}

TEST_F(PunchRecordTest, PressingRecordWhileItWaitsCancelsThePunchForThisRoll) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(3.0, 4.0);
    pressPlay();
    playTo(1.0);
    ASSERT_TRUE(bar().isRecordingWaiting());
    pressRecord();
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
    playTo(5.0);
    EXPECT_TRUE(clipsOf(vox).empty());
    EXPECT_EQ(takeFiles(), 0);
}

TEST_F(PunchRecordTest, RecordByHandIsNotJoinedByASecondTake) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(2.0, 4.0);
    pressRecord();
    EXPECT_FALSE(bar().isRecordingWaiting());
    playTo(3.0);
    pressRecord();
    ASSERT_EQ(clipsOf(vox).size(), 1u);
    playTo(5.0);
    EXPECT_EQ(clipsOf(vox).size(), 1u);
    EXPECT_FALSE(bar().getRecordButton().getToggleState());
}

TEST_F(PunchRecordTest, TheStatusBarAndTheSpaceCommandWaitTheSameWay) {
    armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(4.0, 6.0);
    mc->getStatusBar().getTransportButton().onClick();
    EXPECT_TRUE(bar().isRecordingWaiting());
    oneTick();
    EXPECT_TRUE(statusBarWaits());
    EXPECT_TRUE(mc->getStatusBar().getRecordButton().getToggleState());
    mc->getStatusBar().getTransportButton().onClick();
    ticks(2);
    EXPECT_FALSE(bar().isRecordingWaiting());
    EXPECT_FALSE(statusBarWaits());
    mc->getCommandManager().invokeDirectly(AppCommands::transportPlay, false);
    EXPECT_TRUE(bar().isRecordingWaiting());
}

// Regression test for FRO3589: playing with punch on gave no way to punch in, and the button that switches it is lit
// from the song.
TEST_F(PunchRecordTest, ThePunchButtonRunsToggleAndShowsTheSongsPunch) {
    bar().getPunchButton().onClick();
    bar().updateFromTransport(transport().getPositionSnapshot()); // the open panel does this on every frame
    EXPECT_TRUE(transport().getDocumentState().punching());
    EXPECT_TRUE(bar().getPunchButton().getToggleState());
    bar().getPunchButton().onClick();
    bar().updateFromTransport(transport().getPositionSnapshot());
    EXPECT_FALSE(transport().getDocumentState().punching());
    EXPECT_FALSE(bar().getPunchButton().getToggleState());
}

TEST_F(PunchRecordTest, ARenderThatTakesTheTransportEndsTheWait) {
    const auto vox = armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(4.0, 6.0);
    pressPlay();
    ticks(3);
    ASSERT_TRUE(bar().isRecordingWaiting());

    transport().holdDisplaySnapshot(); // what a flatten or a freeze does while it drives the song for itself
    ticks(30);
    EXPECT_GT(beat(), 4.0);
    EXPECT_FALSE(bar().isRecordingWaiting());
    EXPECT_FALSE(mc->isRecordingActiveForTest());
    transport().releaseDisplaySnapshot();
    EXPECT_TRUE(clipsOf(vox).empty());
    EXPECT_EQ(takeFiles(), 0);
}

TEST_F(PunchRecordTest, AScreenReaderHearsThatBothRecordButtonsWait) {
    armedAudioTrack("Vox", deviceInput(0, 1));
    setPunch(8.0, 10.0);
    pressPlay();
    ticks(1);
    auto& other = mc->getStatusBar().getRecordButton();
    EXPECT_TRUE(bar().getRecordButton().getDescription().contains("Waiting"));
    EXPECT_TRUE(other.getDescription().contains("Waiting"));
    playTo(8.3);
    EXPECT_TRUE(bar().getRecordButton().getDescription().isEmpty());
    EXPECT_TRUE(other.getDescription().isEmpty());
}
