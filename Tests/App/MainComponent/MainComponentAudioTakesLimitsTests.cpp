// What an audio take keeps when something goes wrong around it: a waveform file that cannot be written, the loop
// turned off mid-take, and more loop passes than a take set holds.

#include "../../TestWait.h"
#include "MainComponentAudioTakesRig.h"
#include "Modules/RecordTapModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Chrome/StatusBarComponent.h"
#include <algorithm>

class AudioTakesLimitsTest : public AudioTakesFlowTest {
protected:
    // One armed mono input track in a saved project, with the device running.
    synth::TrackId readyToRecord() {
        EXPECT_TRUE(mc->saveProjectForTest(bundleDir));
        buildInputPatch();
        startDevice(2);
        return armedAudioTrack("Vox", deviceInput(0, 1));
    }

    // Drives the take faster than real time, letting its writer drain before the ring can fill.
    void driveTake(int blocks) {
        std::vector<std::pair<float, float>> peaks;
        while (blocks > 0) {
            const int chunk = std::min(blocks, 64);
            driveBlocks(chunk);
            blocks -= chunk;
            pushed += (juce::int64)chunk * kBlock;
            ASSERT_TRUE(synth::test::waitUntil([&] {
                mc->getAudioEngine().getInputRecorder().copyLivePeaks(0, peaks);
                return (juce::int64)peaks.size() * RecordTapModule::kPeakBucketSize >= pushed - kBlock;
            })) << "the take's writer never caught up";
        }
    }

    juce::int64 pushed = 0;
};

// Regression test for FRO3297: a take whose waveform file could not be written got no clip, though its audio was fine.
TEST_F(AudioTakesLimitsTest, ATakeWhoseWaveformCannotBeWrittenStillGetsItsClip) {
    const auto vox = readyToRecord();

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    ASSERT_TRUE(bundleDir.getChildFile("Audio/take-1.wav").existsAsFile());
    driveTake(10);
    // A folder that is not empty where the waveform file goes, so it can be neither replaced nor removed.
    const auto blocker = bundleDir.getChildFile("Peaks/take-1.agpk");
    ASSERT_TRUE(blocker.createDirectory().wasOk());
    ASSERT_TRUE(blocker.getChildFile("keep").create().wasOk());
    pressRecord();

    const auto& clips = mc->getTimelineDoc().getTrack(vox)->clips;
    ASSERT_EQ(clips.size(), 1u) << "the recording is whole, only its waveform file is missing";
    const auto wav = readTakeWav(bundleDir.getChildFile(clips[0].assetRef));
    ASSERT_TRUE(wav.ok);
    ASSERT_GE(wav.lengthInSamples, 9 * kBlock);
    EXPECT_EQ(wav.audio.getSample(0, 100), levelOf(0));
}

// Regression test for FRO3295: after the loop was turned off mid-take, the rest of the take was cut back into the loop.
TEST_F(AudioTakesLimitsTest, TurningTheLoopOffMidTakeKeepsWhatWasPlayedPastIt) {
    const auto vox = readyToRecord();
    auto& transport = mc->getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setLoop(0.0, 4.0, true));
    driveBlocks(1);

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    constexpr int kOnePassAndAHalf = 282; // 120 bpm: 187.5 blocks a pass of four beats
    driveTake(kOnePassAndAHalf);
    auto& loopButton = mc->getTimelinePanel().getTransportBar().getLoopButton();
    if (loopButton.isEnabled())
        loopButton.onClick();
    driveTake(kOnePassAndAHalf);
    const auto position = transport.getPositionSnapshot();
    pressRecord();
    EXPECT_NE(mc->getStatusBar().getTransientMessageForTest(), "Dropped audio during recording");

    const auto& clips = mc->getTimelineDoc().getTrack(vox)->clips;
    ASSERT_FALSE(clips.empty());
    if (position.looping)
        return; // the change was refused while recording
    ASSERT_GT(position.ppq, 7.0) << "test setup: the playhead ran on past the old loop";
    for (double beat : {5.0, 7.0})
        EXPECT_TRUE(std::any_of(clips.begin(), clips.end(),
                                [beat](const synth::Clip& clip) {
                                    return clip.startBeat <= beat && beat < clip.startBeat + clip.lengthBeats;
                                }))
            << "no clip covers beat " << beat << ", which was recorded";
}

// Regression test for FRO3294: the 65th loop pass dropped every take and laid one long clip over the song.
TEST_F(AudioTakesLimitsTest, MoreLoopPassesThanThereAreLanesKeepTheNewestAsTakes) {
    const auto vox = readyToRecord();
    auto& transport = mc->getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setBpm(960.0)); // a one-beat loop is 3000 samples
    ASSERT_TRUE(transport.setLoop(0.0, 1.0, true));
    driveBlocks(1);

    pressRecord();
    ASSERT_TRUE(mc->isRecordingActiveForTest());
    driveTake(400); // about 68 passes
    pressRecord();
    EXPECT_NE(mc->getStatusBar().getTransientMessageForTest(), "Dropped audio during recording");

    const auto* track = mc->getTimelineDoc().getTrack(vox);
    for (const auto& clip : track->clips)
        EXPECT_LE(clip.startBeat + clip.lengthBeats, 1.1) << "a clip runs past the loop end";
    const auto& lanes = track->takeLanes;
    ASSERT_FALSE(lanes.empty());
    EXPECT_EQ((int)lanes.size(), synth::Track::kMaxTakeLanes) << "the oldest passes are dropped";
    ASSERT_FALSE(lanes.back().clips.empty());
    const auto newest = lanes.back().clips.back();

    const auto wav = readTakeWav(bundleDir.getChildFile(newest.assetRef));
    ASSERT_TRUE(wav.ok);
    constexpr double kSecondsPerBeat = 60.0 / 960.0;
    const double newestEnd = newest.sourceStartSeconds + newest.lengthBeats * kSecondsPerBeat;
    EXPECT_NEAR(newestEnd, (double)wav.lengthInSamples / kRate, kSecondsPerBeat / 8.0)
        << "the last take is not the newest pass";
}
