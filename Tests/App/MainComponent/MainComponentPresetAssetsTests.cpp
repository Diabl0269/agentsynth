// A factory preset replaces the canvas and keeps the timeline, so the timeline's audio files must still follow the
// project to wherever it is saved next.

#include "AudioEngine/AudioEngine.h"
#include "MainComponentTestFixture.h"
#include "ProjectBundle.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

// Regression test for FRO3287: saving elsewhere after loading a factory preset left the clips' audio behind.
TEST_F(MainComponentTest, SavingElsewhereAfterAFactoryPresetBringsTheClipAudio) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();

    const auto original = tempRoot.getChildFile("Original.agsproj");
    ASSERT_TRUE(mc.saveProjectForTest(original));
    const auto audio = original.getChildFile(synth::ProjectBundle::kAudioSubdirName).getChildFile("a.wav");
    ASSERT_TRUE(audio.getParentDirectory().createDirectory().wasOk());
    ASSERT_TRUE(audio.replaceWithText("stand-in audio"));

    auto& doc = mc.getTimelineDoc();
    const auto track = doc.addTrack(synth::TrackKind::Audio, "Audio 1");
    const auto clip = doc.addClip(track, 0.0, 4.0, "Take");
    ASSERT_TRUE(doc.setClipAsset(clip, "Audio/a.wav", 0.0));
    ASSERT_TRUE(mc.saveProjectForTest(original));

    mc.simulateLoadFactoryPresetForTest(1);
    const auto copy = tempRoot.getChildFile("Other.agsproj");
    ASSERT_TRUE(mc.saveProjectForTest(copy));

    const auto* kept = doc.getTrack(track);
    ASSERT_NE(kept, nullptr);
    ASSERT_EQ(kept->clips.size(), 1u);
    const auto ref = kept->clips.front().assetRef;
    EXPECT_TRUE(copy.getChildFile(ref).existsAsFile()) << "the saved project has no file for " << ref;
}
