// Record with several armed Audio tracks: each records its own input, all at once, and the whole press commits
// as ONE undo step. Driven end to end through MainComponent with a fake 4-input device whose every input carries
// its own constant level, so each committed take can be checked for the channel it names.

#include "../../TestWait.h"
#include "../../UI/Layout/NativeWindowTestGuard.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/QuitRequest.h"
#include "MainComponentAudioTakesRig.h"
#include "Modules/RecordTapModule.h"
#include "ProjectBundle.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/MidiTakeLog.h"
#include "Transport/StemExporter.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

// Regression test for FRO1123: only the first armed audio track recorded, and it recorded the master mix.
TEST_F(AudioTakesFlowTest, TwoArmedTracksRecordTheirOwnInputsInOneUndoStep) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    buildInputPatch(); // no latent module, so the round trip is the device's alone
    startDevice(4);
    auto& doc = mc->getTimelineDoc();
    const auto vox = armedAudioTrack("Vox", deviceInput(1, 1));
    const auto gtr = armedAudioTrack("Gtr", deviceInput(2, 2));
    mc->getUndoManager().clearUndoHistory();

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveBlocks(20);
    pressRecord();
    EXPECT_FALSE(mc->isRecordingActiveForTest());

    ASSERT_EQ(doc.getTrack(vox)->clips.size(), 1u);
    ASSERT_EQ(doc.getTrack(gtr)->clips.size(), 1u);
    const auto& voxClip = doc.getTrack(vox)->clips[0];
    const auto& gtrClip = doc.getTrack(gtr)->clips[0];
    EXPECT_NE(voxClip.assetRef, gtrClip.assetRef) << "two takes of one press never share a take number";
    EXPECT_TRUE(voxClip.assetRef == "Audio/take-1.wav" || voxClip.assetRef == "Audio/take-2.wav");

    // The input take keeps the full round-trip latency: what the player heard went through the graph.
    EXPECT_EQ((int)std::llround(voxClip.sourceStartSeconds * kRate), kRoundTrip);

    const auto voxWav = readTakeWav(bundleDir.getChildFile(voxClip.assetRef));
    ASSERT_TRUE(voxWav.ok);
    ASSERT_EQ(voxWav.numChannels, 1);
    EXPECT_GE(voxWav.lengthInSamples, 19 * kBlock);
    EXPECT_EQ(voxWav.audio.getSample(0, 100), levelOf(1)) << "Vox recorded input 2";
    EXPECT_EQ(voxWav.audio.getMagnitude(0, 0, (int)voxWav.lengthInSamples), levelOf(1));

    const auto gtrWav = readTakeWav(bundleDir.getChildFile(gtrClip.assetRef));
    ASSERT_TRUE(gtrWav.ok);
    ASSERT_EQ(gtrWav.numChannels, 2);
    EXPECT_EQ(gtrWav.audio.getSample(0, 100), levelOf(2)) << "Gtr left is input 3";
    EXPECT_EQ(gtrWav.audio.getSample(1, 100), levelOf(3)) << "Gtr right is input 4";

    mc->simulateUndoClick();
    EXPECT_TRUE(doc.getTrack(vox)->clips.empty()) << "one undo takes back the whole press";
    EXPECT_TRUE(doc.getTrack(gtr)->clips.empty());
}

TEST_F(AudioTakesFlowTest, NoInputRecordsNothingAndSaysWhy) {
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto vox = armedAudioTrack("Vox", {});
    pressRecord();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(), "Vox has no input - pick one in the side pane");
    EXPECT_TRUE(mc->getTimelinePanel().getTransportBar().isRecordingForTest()) << "Record still rolls";
    EXPECT_FALSE(mc->isRecordingActiveForTest()) << "but no take is in flight";
    driveBlocks(4);
    pressRecord();
    EXPECT_TRUE(doc.getTrack(vox)->clips.empty());
}

TEST_F(AudioTakesFlowTest, AnInputTheDeviceDoesNotHaveIsNotConnected) {
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto vox = armedAudioTrack("Vox", deviceInput(3, 1));
    const auto keys = armedAudioTrack("Keys", deviceInput(0, 1));
    pressRecord();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(), "Vox: its input is not connected");
    driveBlocks(4);
    pressRecord();
    EXPECT_TRUE(doc.getTrack(vox)->clips.empty());
    EXPECT_EQ(doc.getTrack(keys)->clips.size(), 1u) << "the connected track still records";
    for (const auto& clip : doc.getTrack(keys)->clips) {
        const auto file = synth::userSettingsRootDirectory().getChildFile(clip.assetRef);
        file.deleteFile();
        file.withFileExtension("agpk").deleteFile();
    }
}

TEST_F(AudioTakesFlowTest, WholeMixStillRecordsTheMasterAndOnlyOnce) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    buildInputPatch();
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto mix = armedAudioTrack("Mix", wholeMix());
    const auto second = armedAudioTrack("Mix 2", wholeMix());
    mc->timerCallback(); // arms input monitoring, so the input reaches the master

    pressRecord();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(),
              "Mix 2: the whole mix is already recording on another track");
    driveBlocks(10);
    pressRecord();

    ASSERT_EQ(doc.getTrack(mix)->clips.size(), 1u);
    EXPECT_TRUE(doc.getTrack(second)->clips.empty());
    const auto wav = readTakeWav(bundleDir.getChildFile(doc.getTrack(mix)->clips[0].assetRef));
    ASSERT_TRUE(wav.ok);
    EXPECT_EQ(wav.numChannels, RecordTapModule::kNumChannels);
    EXPECT_GT(wav.audio.getMagnitude(0, 0, (int)wav.lengthInSamples), 0.0f) << "the tap heard the master";
}

// The committed clip's audio onset in timeline samples: where the clip starts, plus the first loud frame of its
// window. -1 when the take is silent.
static juce::int64 onsetTimelineSample(const synth::Clip& clip, const synth::test::TakeWav& wav) {
    const juce::int64 skip = (juce::int64)std::llround(clip.sourceStartSeconds * kRate);
    for (juce::int64 i = skip; i < wav.lengthInSamples; ++i)
        if (std::abs(wav.audio.getSample(0, (int)i)) > 1.0e-3f)
            return (juce::int64)std::llround(clip.startBeat * 0.5 * kRate) + (i - skip);
    return -1;
}

TEST_F(AudioTakesFlowTest, AnotherTrackRecordsTheInstrumentTracksSoundOnTheBeatItPlayed) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addInstrumentTrackPlayingOnBeatOne();
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto rec = armedAudioTrack("Rec", trackInput(lead));
    mc->timerCallback();

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest()) << mc->getStatusBar().getTransientMessageForTest();
    driveBlocks(80); // 40960 samples: past beat 1 (24000) and the note's first tens of milliseconds
    pressRecord();

    ASSERT_EQ(doc.getTrack(rec)->clips.size(), 1u);
    const auto& clip = doc.getTrack(rec)->clips[0];
    EXPECT_DOUBLE_EQ(clip.sourceStartSeconds, 0.0) << "an internal source has no round-trip latency to shift back";
    const auto wav = readTakeWav(bundleDir.getChildFile(clip.assetRef));
    ASSERT_TRUE(wav.ok);
    ASSERT_EQ(wav.numChannels, 2);
    const auto onset = onsetTimelineSample(clip, wav);
    ASSERT_GE(onset, 0) << "the take is not silent";
    EXPECT_NEAR((double)onset, 1.0 * 0.5 * kRate, 64.0) << "beat 1 at 120 bpm";
    EXPECT_EQ(wav.audio.getMagnitude(0, 0, 20000), 0.0f) << "nothing sounds before the note";
}

TEST_F(AudioTakesFlowTest, ATrackTakeAndADeviceTakeCommitInOneUndoStepAndASourceWithoutAChannelIsSkipped) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addInstrumentTrackPlayingOnBeatOne();
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto vox = armedAudioTrack("Vox", deviceInput(1, 1));
    const auto rec = armedAudioTrack("Rec", trackInput(lead));
    const auto orphan = doc.addTrack(synth::TrackKind::Midi, "Unbound");
    const auto skipped = armedAudioTrack("Skipped", trackInput(orphan));
    mc->getUndoManager().clearUndoHistory();

    pressRecord();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(), "Skipped: its source track has no mixer channel");
    driveBlocks(60);
    pressRecord();

    EXPECT_EQ(doc.getTrack(vox)->clips.size(), 1u);
    EXPECT_EQ(doc.getTrack(rec)->clips.size(), 1u);
    EXPECT_TRUE(doc.getTrack(skipped)->clips.empty());
    mc->simulateUndoClick();
    EXPECT_TRUE(doc.getTrack(vox)->clips.empty()) << "one undo takes back the whole press";
    EXPECT_TRUE(doc.getTrack(rec)->clips.empty());
}

TEST_F(AudioTakesFlowTest, ARemovedSourceTrackRecordsNothingAndSaysSo) {
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto gone = doc.addTrack(synth::TrackKind::Midi, "Gone");
    const auto rec = armedAudioTrack("Rec", trackInput(gone));
    ASSERT_TRUE(doc.removeTrack(gone));
    pressRecord();
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(), "Rec: its source track was removed");
    driveBlocks(4);
    pressRecord();
    EXPECT_TRUE(doc.getTrack(rec)->clips.empty());
}

// Punch in/out: a second take recorded with a range on replaces only the range of the first take's clip; undo brings
// the first take back whole.
TEST_F(AudioTakesFlowTest, PunchedTakeReplacesOnlyTheRangeAndUndoRestoresIt) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    buildInputPatch();
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto track = armedAudioTrack("Vox", deviceInput(0, 1));

    pressRecord();
    driveBlocks(200); // a little over four beats at 120 bpm
    pressRecord();
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 1u);
    const auto firstAsset = doc.getTrack(track)->clips[0].assetRef;
    mc->getUndoManager().clearUndoHistory();

    auto& transport = mc->getAudioEngine().getTransport();
    transport.stop(); // the playhead rests past the range: Record relocates to a lead-in before it
    driveBlocks(2);
    transport.setPunch(1.0, 2.0, true);
    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveBlocks(400);
    pressRecord();
    EXPECT_FALSE(mc->isRecordingActiveForTest());

    const auto& clips = doc.getTrack(track)->clips;
    ASSERT_EQ(clips.size(), 3u) << "before the range, the new take, after the range";
    std::vector<const synth::Clip*> ordered;
    for (const auto& clip : clips)
        ordered.push_back(&clip);
    std::sort(ordered.begin(), ordered.end(), [](auto* a, auto* b) { return a->startBeat < b->startBeat; });
    EXPECT_EQ(ordered[0]->assetRef, firstAsset);
    EXPECT_NEAR(ordered[0]->startBeat + ordered[0]->lengthBeats, 1.0, 0.05);
    EXPECT_NE(ordered[1]->assetRef, firstAsset);
    EXPECT_NEAR(ordered[1]->startBeat, 1.0, 0.05);
    EXPECT_NEAR(ordered[1]->startBeat + ordered[1]->lengthBeats, 2.0, 0.05);
    EXPECT_EQ(ordered[2]->assetRef, firstAsset);
    EXPECT_NEAR(ordered[2]->startBeat, 2.0, 0.05);
    EXPECT_GT(ordered[2]->sourceStartSeconds, ordered[0]->sourceStartSeconds) << "the rest still reads its own audio";

    mc->simulateUndoClick();
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 1u) << "one undo takes back the punch";
    EXPECT_EQ(doc.getTrack(track)->clips[0].assetRef, firstAsset);
}

// Regression test for FRO3333: a punch under a tempo change cut the old clip at one tempo, so what followed the punch
// read the wrong audio.
TEST_F(AudioTakesFlowTest, PunchingUnderATempoChangeKeepsTheOldTakesAudioAfterTheRange) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    buildInputPatch();
    startDevice(2);
    auto& doc = mc->getTimelineDoc();
    const auto track = armedAudioTrack("Vox", deviceInput(0, 1));
    auto& transport = mc->getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setTimeSignature(1, 4)); // one beat a bar, so the change can fall on beat 1
    synth::TempoChangeList changes;
    changes.items[0].bar = 1;
    changes.items[0].bpm = 60.0;
    changes.count = 1;
    ASSERT_TRUE(transport.setTempoChanges(changes));
    driveBlocks(2);

    pressRecord();
    driveBlocks(500);
    pressRecord();
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 1u);
    transport.stop();
    driveBlocks(2);
    transport.setPunch(2.0, 3.0, true);
    pressRecord();
    driveBlocks(600);
    pressRecord();

    const auto& clips = doc.getTrack(track)->clips;
    ASSERT_EQ(clips.size(), 3u) << "before the range, the new take, after the range";
    const auto& map = transport.getTempoMap();
    EXPECT_NEAR(clips.back().startBeat, 3.0, 0.05);
    EXPECT_NEAR(clips.back().sourceStartSeconds - clips.front().sourceStartSeconds,
                map.secondsFromBeat(clips.back().startBeat) - map.secondsFromBeat(clips.front().startBeat), 1.0e-6);
}

// Regression test for FRO3265: quitting during a take on a saved project did not ask, and the take was lost.
TEST_F(AudioTakesFlowTest, QuittingDuringAnAudioTakeAsksAndSaveKeepsTheTake) {
    buildInputPatch();
    const auto vox = armedAudioTrack("Vox", deviceInput(1, 1));
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    startDevice(2);
    synth::test::flushMessageQueue();
    ASSERT_FALSE(mc->isProjectDirty());

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveBlocks(20);
    int quits = 0;
    EXPECT_EQ(quitAnsweringSave(quits), 1) << "a take in flight is unsaved work";
    EXPECT_EQ(quits, 1);

    EXPECT_EQ(mc->getTimelineDoc().getTrack(vox)->clips.size(), 1u) << "the take became a clip";
    const auto clips = savedClips();
    ASSERT_EQ(clips.size(), 1u) << "and Save wrote it";
    EXPECT_TRUE(bundleDir.getChildFile(clips.front().assetRef).existsAsFile());
}

// Regression test for FRO3265: quitting during a MIDI take lost it, and it only existed in memory.
TEST_F(AudioTakesFlowTest, QuittingDuringAMidiTakeAsksAndSaveKeepsTheTake) {
    auto& doc = mc->getTimelineDoc();
    const auto lead = doc.addTrack(synth::TrackKind::Midi, "Lead");
    ASSERT_TRUE(doc.setTrackArmed(lead, true));
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    startDevice(2);
    synth::test::flushMessageQueue();
    ASSERT_FALSE(mc->isProjectDirty());

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveBlocks(4);
    const auto send = [this](juce::MidiMessage message) {
        message.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        mc->getAudioEngine().handleIncomingMidiMessageFromSource("test-keys", message);
    };
    send(juce::MidiMessage::noteOn(1, 60, (juce::uint8)90));
    driveBlocks(10);
    send(juce::MidiMessage::noteOff(1, 60));
    driveBlocks(4);
    mc->getMidiRecorderForTest().drainLive();
    ASSERT_FALSE(mc->getMidiRecorderForTest().livePreview().empty()) << "the note reached the take";
    int quits = 0;
    EXPECT_EQ(quitAnsweringSave(quits), 1) << "a take in flight is unsaved work";
    EXPECT_EQ(quits, 1);

    EXPECT_EQ(doc.getTrack(lead)->clips.size(), 1u) << "the take became a clip";
    const auto clips = savedClips();
    ASSERT_EQ(clips.size(), 1u) << "and Save wrote it";
    EXPECT_EQ(clips.front().notes.size(), 1u);
}

// Regression test for FRO3265: a take still running when another project opened landed in that project.
TEST_F(AudioTakesFlowTest, OpeningAnotherProjectMidTakeKeepsTheTakeOutOfIt) {
    const auto otherDir = bundleDir.getSiblingFile(bundleDir.getFileNameWithoutExtension() + "_other.agsproj");
    synth::TrackId otherTrack;
    {
        MainComponent other(std::make_unique<MinimalProviderAT>());
        other.getAudioEngine().suspendDeviceCallback();
        otherTrack = other.getTimelineDoc().addTrack(synth::TrackKind::Audio, "Other");
        ASSERT_TRUE(other.saveProjectForTest(otherDir));
    }
    buildInputPatch();
    const auto vox = armedAudioTrack("Vox", deviceInput(1, 1));
    ASSERT_EQ(vox, otherTrack) << "both projects number their first track the same";
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    startDevice(2);

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveBlocks(20);
    bool opened = false;
    mc->unsavedChangesPrompt = [](const juce::String&,
                                  std::function<void(MainComponent::UnsavedChangesChoice)> onChoice) {
        onChoice(MainComponent::UnsavedChangesChoice::Discard);
    };
    mc->guardUnsavedChanges("Open Project", [&] { opened = mc->openProjectForTest(otherDir); });
    EXPECT_TRUE(opened);
    if (mc->isRecordingActiveForTest())
        pressRecord(); // a take that survived the open commits here

    const auto* track = mc->getTimelineDoc().getTrack(otherTrack);
    EXPECT_NE(track, nullptr);
    if (track != nullptr)
        EXPECT_TRUE(track->clips.empty()) << "the take belongs to the project it was recorded in";
    otherDir.deleteRecursively();
}

// Regression test for FRO3265: Save As during a take left the take's file in the old project.
TEST_F(AudioTakesFlowTest, SaveAsDuringAnAudioTakeGivesAProjectThatHasTheTakesFile) {
    const auto copyDir = bundleDir.getSiblingFile(bundleDir.getFileNameWithoutExtension() + "_copy.agsproj");
    buildInputPatch();
    const auto vox = armedAudioTrack("Vox", deviceInput(1, 1));
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    startDevice(2);

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveBlocks(20);
    EXPECT_TRUE(mc->saveProjectForTest(copyDir));
    if (mc->isRecordingActiveForTest())
        pressRecord();

    const auto* track = mc->getTimelineDoc().getTrack(vox);
    EXPECT_EQ(track->clips.size(), 1u);
    if (track->clips.size() == 1)
        EXPECT_TRUE(copyDir.getChildFile(track->clips[0].assetRef).existsAsFile()) << track->clips[0].assetRef;
    copyDir.deleteRecursively();
}

// An export started during a take renders offline blocks into the take and commits it into the exported timeline.
// Regression test for FRO3280: an export could start during a take and damaged both.
TEST_F(AudioTakesFlowTest, ExportIsUnavailableWhileATakeIsRecording) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        GTEST_SKIP() << "needs a display";
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    addInstrumentTrackPlayingOnBeatOne();
    ASSERT_TRUE(synth::StemExporter::hasChannelStrips(mc->getAudioEngine())) << "stems would refuse for another reason";
    const bool motionWasOn = synth::ui::PopupMotion::isEnabled();
    synth::ui::PopupMotion::setEnabled(false); // a dialog shows at once
    mc->setAudioTakeCapturingForTest(true);

    for (const auto command : {AppCommands::exportAudio, AppCommands::exportStems}) {
        juce::ApplicationCommandInfo info(command);
        mc->getCommandManager().getTargetForCommand(command, info);
        EXPECT_NE(info.flags & juce::ApplicationCommandInfo::isDisabled, 0) << "command " << command;
        mc->getCommandManager().invokeDirectly(command, false);
        EXPECT_TRUE(synth::ui::PopupMotion::openDialogsForTest().empty()) << "command " << command;
        synth::ui::deleteOpenModalDialogs();
    }

    mc->setAudioTakeCapturingForTest(false);
    synth::ui::PopupMotion::setEnabled(motionWasOn);
}
