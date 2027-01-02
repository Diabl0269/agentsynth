// MainComponentClipGainClickTests.cpp -- a clip's level changed by an edit, an undo or a redo while it plays glides
// instead of stepping. Driven through the real app: MainComponent, its undo stack, its timeline publish and the device
// callback, on a fake device. A constant source makes the track's output the gain curve itself; a sine source gives the
// WAV to listen to (written to $AGENTSYNTH_CLICK_WAV_DIR when set).
#include "ClipClickRig.h"
#include "MainComponent/MainComponentAudioImport.h"
#include "Timeline/AudioClipProcess.h"
#include "UserSettings.h"

namespace {

using namespace synth::test::clipclick;

using synth::test::FakeAudioIODevice;
using synth::test::kFakeDeviceSampleRate;

// Normalize, then undo and redo twice over, all while it plays.
void normalizeUndoRedo(PlayingClip& p) {
    auto& undo = p.mc->getUndoManager();
    p.run(0.25);
    MainComponentAudioImport::normalizeAudioClips(*p.mc, {p.clip});
    p.run(0.25);
    for (int i = 0; i < 2; ++i) {
        undo.undo();
        p.run(0.25);
        undo.redo();
        p.run(0.25);
    }
}

class ClipGainClick : public ::testing::TestWithParam<int> {
protected:
    void SetUp() override {
        keys_.emplace(juce::StringArray{"recentProjects", synth::kNormalizeLevelSettingKey});
        // The test counts on Normalize's own default level, whatever was remembered before it.
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::test::userSettingsTestOptions());
        if (auto* settings = props.getUserSettings()) {
            settings->removeValue(synth::kNormalizeLevelSettingKey);
            settings->saveIfNeeded();
        }
    }
    void TearDown() override { keys_.reset(); }
    std::optional<synth::test::PersistedKeysGuard> keys_;
};

TEST_P(ClipGainClick, UndoAndRedoOfAGainChangeWhilePlayingGlideOverTenMilliseconds) {
    PlayingClip p(GetParam(), /*sine=*/false);
    normalizeUndoRedo(p);
    const auto* clip = p.mc->getTimelineDoc().getClip(p.clip);
    const float loud = kAmp * juce::Decibels::decibelsToGain((float)clip->gainDb);
    ASSERT_GT(loud, 0.8f);
    const float perSample = (loud - kAmp) / (float)(0.010 * kRate);
    std::printf("block %d: largest gain step %.6f (a 10 ms ramp steps %.6f, a hard cut %.6f)\n", GetParam(),
                largestStep(p.tapped), perSample, loud - kAmp);
    EXPECT_LE(largestStep(p.tapped), perSample * 1.05f);
    EXPECT_NEAR(p.tapped.back(), loud, 1e-5f) << "and settles at the exact level";
}

TEST_P(ClipGainClick, ASineNormalizedUndoneAndRedoneWhilePlaying) {
    PlayingClip p(GetParam(), /*sine=*/true);
    normalizeUndoRedo(p);
    const float loud = kAmp * juce::Decibels::decibelsToGain((float)p.mc->getTimelineDoc().getClip(p.clip)->gainDb);
    const float slope = loud * (float)(juce::MathConstants<double>::twoPi * kSineHz / kRate);
    std::printf("block %d: sine largest sample step %.6f (the loud sine's own %.6f)\n", GetParam(),
                largestStep(p.heard), slope);
    writeClickWav("undo-redo-block" + juce::String(GetParam()), p.heard);
}

INSTANTIATE_TEST_SUITE_P(Blocks, ClipGainClick, ::testing::Values(64, 128, 512));

} // namespace
