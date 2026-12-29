// Concern: the transport (tempo, time signature, loop) is part of the saved project and its edits are
// debounced undo steps that mark the document unsaved.
#include "../../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponentTestFixture.h"
#include "ProjectBundle.h"
#include "Transport/TransportDoc.h"

namespace {

constexpr juce::uint32 kStart = 1000;
constexpr juce::uint32 kHeld = 400; // past the 300 ms debounce

synth::TransportDoc editedTransport() {
    synth::TransportDoc t;
    t.bpm = 96.0;
    t.timeSigNumerator = 3;
    t.timeSigDenominator = 4;
    t.loopStartBeat = 4.0;
    t.loopEndBeat = 16.0;
    t.loopEnabled = true;
    return t;
}

void applyEdited(MainComponent& mc) {
    auto& transport = mc.getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setBpm(96.0));
    ASSERT_TRUE(transport.setTimeSignature(3, 4));
    ASSERT_TRUE(transport.setLoop(4.0, 16.0, true));
}

} // namespace

TEST_F(MainComponentTest, TransportSurvivesSaveAndReopenAndTheLoadLeavesTheDocumentClean) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    applyEdited(mc);

    const auto bundleDir = tempRoot.getChildFile("Transport.agsproj");
    ASSERT_TRUE(mc.saveProjectForTest(bundleDir));

    MainComponent reloaded(std::make_unique<MockProvider>());
    reloaded.setSize(1600, 900);
    reloaded.getAudioEngine().suspendDeviceCallback();
    ASSERT_EQ(reloaded.getAudioEngine().getTransport().getDocumentState(), synth::TransportDoc{});

    ASSERT_TRUE(reloaded.openProjectForTest(bundleDir));
    EXPECT_EQ(reloaded.getAudioEngine().getTransport().getDocumentState(), editedTransport());

    // The load itself is not an edit: however often the poll runs, it must not record a step.
    reloaded.pollTransportEditsForTest(kStart);
    reloaded.pollTransportEditsForTest(kStart + kHeld);
    reloaded.pollTransportEditsForTest(kStart + 2 * kHeld);
    synth::test::flushMessageQueue();
    EXPECT_FALSE(reloaded.getUndoManager().canUndo());
    EXPECT_FALSE(reloaded.isProjectDirty());
}

TEST_F(MainComponentTest, ReopeningInTheSameWindowRestoresTheSavedTransport) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    applyEdited(mc);
    const auto bundleDir = tempRoot.getChildFile("SameWindow.agsproj");
    ASSERT_TRUE(mc.saveProjectForTest(bundleDir));

    ASSERT_TRUE(mc.getAudioEngine().getTransport().setBpm(150.0));
    mc.pollTransportEditsForTest(kStart);
    mc.pollTransportEditsForTest(kStart + kHeld);

    ASSERT_TRUE(mc.openProjectForTest(bundleDir));
    EXPECT_EQ(mc.getAudioEngine().getTransport().getDocumentState(), editedTransport());
    mc.pollTransportEditsForTest(kStart + 2 * kHeld);
    mc.pollTransportEditsForTest(kStart + 3 * kHeld);
    synth::test::flushMessageQueue();
    EXPECT_FALSE(mc.isProjectDirty());
}

TEST_F(MainComponentTest, HeldTransportEditMarksTheDocumentUnsavedAndUndoRestoresIt) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    auto& transport = mc.getAudioEngine().getTransport();
    ASSERT_FALSE(mc.isProjectDirty());

    ASSERT_TRUE(transport.setBpm(96.0));
    mc.pollTransportEditsForTest(kStart);         // first sight of the new value
    mc.pollTransportEditsForTest(kStart + kHeld); // held long enough
    synth::test::waitUntil([&] { return mc.isProjectDirty(); });

    EXPECT_TRUE(mc.isProjectDirty());
    ASSERT_TRUE(mc.getUndoManager().canUndo());

    // More polls with the same value add nothing.
    mc.pollTransportEditsForTest(kStart + 2 * kHeld);
    mc.pollTransportEditsForTest(kStart + 3 * kHeld);

    mc.getUndoManager().undo();
    synth::test::flushMessageQueue();
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0);
    EXPECT_FALSE(mc.getUndoManager().canUndo()) << "the edit was exactly one undo step";
    // The edit serial counts undos too, so undoing back to the saved state still reads as unsaved.
    EXPECT_TRUE(mc.isProjectDirty());

    // The undo is not re-recorded as a fresh edit.
    const int serialAfterUndo = mc.getUndoManager().getEditSerial();
    mc.pollTransportEditsForTest(kStart + 4 * kHeld);
    mc.pollTransportEditsForTest(kStart + 5 * kHeld);
    synth::test::flushMessageQueue();
    EXPECT_FALSE(mc.getUndoManager().canUndo());
    EXPECT_EQ(mc.getUndoManager().getEditSerial(), serialAfterUndo);

    mc.getUndoManager().redo();
    synth::test::flushMessageQueue();
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 96.0);
    EXPECT_TRUE(mc.isProjectDirty());
}

TEST_F(MainComponentTest, ContinuouslyChangingTransportRecordsNoStepUntilItSettles) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    // The poll is driven by hand with a fake clock below; a real 10 Hz tick landing while the queue is flushed would
    // compare the wall clock against that fake one and record the step early.
    mc.stopTimer();
    auto& transport = mc.getAudioEngine().getTransport();

    // A drag: the value differs on every poll, so it never holds for the debounce interval.
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(transport.setBpm(100.0 + i));
        mc.pollTransportEditsForTest(kStart + static_cast<juce::uint32>(i) * 200);
    }
    synth::test::flushMessageQueue();
    EXPECT_FALSE(mc.getUndoManager().canUndo());
    EXPECT_FALSE(mc.isProjectDirty());

    // Once it stops, the whole drag is one step.
    mc.pollTransportEditsForTest(kStart + 2000);
    mc.pollTransportEditsForTest(kStart + 2000 + kHeld);
    synth::test::waitUntil([&] { return mc.isProjectDirty(); });
    EXPECT_TRUE(mc.isProjectDirty());
    mc.getUndoManager().undo();
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0);
    EXPECT_FALSE(mc.getUndoManager().canUndo());
}

// Regression test for FRO1012: swing used the bar length of the last publish, so a time-signature change left the
// swung notes where the old bar put them until the next timeline edit.
TEST_F(MainComponentTest, ATimeSignatureChangeRepublishesTheTimelineSoSwingFollowsTheBarLength) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    auto& doc = mc.getTimelineDoc();
    const auto clip = doc.addClip(doc.addTrack(synth::TrackKind::Midi, "Drums"), 0.0, 4.0, "Beat");
    synth::MidiNote note;
    note.startBeat = 0.1875; // step 1 of 16 in a 3/4 bar, off the 4/4 grid
    note.lengthBeats = 0.1;
    note.pitch = 42;
    note.velocity = 100;
    doc.addNote(clip, note);
    ASSERT_TRUE(doc.setClipSwing(clip, 0.75));
    const auto publishedStart = [&] {
        const auto& snapshot = mc.getAudioEngine().getTimelineSnapshots().beginAudioBlock();
        return snapshot.notes.empty() ? -1.0 : snapshot.notes.front().startBeat;
    };
    EXPECT_NEAR(publishedStart(), 0.1875, 1e-9) << "off the 4/4 grid: untouched";

    ASSERT_TRUE(mc.getAudioEngine().getTransport().setTimeSignature(3, 4));
    EXPECT_NEAR(publishedStart(), 0.1875 + 0.1875 * 0.5, 1e-9) << "no timeline edit in between";
}

// A tap series is one undo step although each tap is recorded on its own; an edit that is not a tap stays its own step.
TEST_F(MainComponentTest, ATapSeriesIsOneUndoStepAndALaterLoopSwitchIsItsOwn) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    auto& transport = mc.getAudioEngine().getTransport();
    auto& bar = mc.getTimelinePanel().getTransportBar();
    double nowMs = 10000.0;
    juce::uint32 pollMs = kStart;
    bar.setTapClockForTest([&nowMs] { return nowMs; });
    const auto commit = [&] {
        mc.pollTransportEditsForTest(pollMs);
        mc.pollTransportEditsForTest(pollMs + kHeld);
        pollMs += 2 * kHeld;
    };
    ASSERT_TRUE(transport.setBpm(90.0));
    commit();

    bar.tapTempo();
    for (const double gap : {600.0, 500.0, 400.0}) {
        nowMs += gap;
        bar.tapTempo();
        commit();
    }
    ASSERT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0);
    ASSERT_TRUE(transport.setLoop(0.0, 8.0, true));
    commit();

    mc.getUndoManager().undo();
    EXPECT_FALSE(transport.getDocumentState().loopEnabled);
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0) << "the loop switch joined nothing";
    mc.getUndoManager().undo();
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 90.0) << "one undo takes back the whole series";
}
