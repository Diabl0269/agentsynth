// MainComponentClipGainClickTests.cpp -- a clip's level changed by an edit, an undo or a redo while it plays glides
// instead of stepping. Driven through the real app: MainComponent, its undo stack, its timeline publish and the device
// callback, on a fake device. A constant source makes the track's output the gain curve itself; a sine source gives the
// WAV to listen to (written to $AGENTSYNTH_CLICK_WAV_DIR when set).
#include "../../FakeAudioIODevice.h"
#include "../../TestSettingsHelpers.h"
#include "AI/AIProvider.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentAudioImport.h"
#include "Modules/TimelineAudioSourceModule.h"
#include "Timeline/AudioClipProcess.h"
#include "Timeline/AudioClipStreamer.h"
#include "UserSettings.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace {

using synth::test::FakeAudioIODevice;
using synth::test::kFakeDeviceSampleRate;

class MuteProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "ClickMock"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"m"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int ms) override { timeoutMs = ms; }
    int getRequestTimeoutMs() const override { return timeoutMs; }

private:
    juce::String model = "m";
    int timeoutMs = 1000;
};

constexpr double kRate = kFakeDeviceSampleRate;
constexpr float kAmp = 0.25f;
constexpr double kSineHz = 220.0;

// An app with one audio track holding one 6 s clip, playing, driven block by block on a fake device.
class PlayingClip {
public:
    PlayingClip(int blockSize, bool sine)
        : blockSize_(blockSize) {
        root_ = juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getChildFile("agentsynth_gain_click_" + juce::Uuid().toString());
        root_.createDirectory();
        mc = std::make_unique<MainComponent>(std::make_unique<MuteProvider>());
        mc->setSize(1600, 900);
        auto& engine = mc->getAudioEngine();
        engine.suspendDeviceCallback();
        engine.getAudioClipStreamer().setPrefetchPausedForTest(true);
        EXPECT_TRUE(mc->saveProjectForTest(root_.getChildFile("click.agsproj")));

        device_ = std::make_unique<FakeAudioIODevice>(0, 2, 0, 0, kRate, blockSize);
        engine.audioDeviceAboutToStart(device_.get());

        mc->simulateAddAudioTrackClick();
        const auto track = mc->getTimelineDoc().getTracks().back().id;
        const auto source = root_.getChildFile("tone.wav");
        writeSource(source, sine);
        mc->importAudioFileToClipForTest(track, 0.0, source);
        clip = mc->getTimelineDoc().getTrack(track)->clips.back().id;
        const juce::String uuid = mc->getTimelineDoc().getTrack(track)->bindingUuid;
        for (auto* node : engine.getGraph().getNodes())
            if (auto* module = dynamic_cast<TimelineAudioSourceModule*>(node->getProcessor()))
                if (juce::String(module->getNodeUuid()) == uuid)
                    module_ = module;
        EXPECT_NE(module_, nullptr);
        tap_.setSize(2, blockSize);
        module_->setOutputTapBuffer(&tap_);
        engine.getAudioClipStreamer().pumpForTest();
        EXPECT_TRUE(engine.getTransport().play());
        run(0.2);
        tapped.clear();
        heard.clear();
    }

    ~PlayingClip() {
        module_->setOutputTapBuffer(nullptr);
        mc->getAudioEngine().audioDeviceStopped();
        mc.reset();
        root_.deleteRecursively();
    }

    void run(double seconds) {
        std::vector<float> left((size_t)blockSize_), right((size_t)blockSize_);
        float* outputs[] = {left.data(), right.data()};
        for (int block = 0; block < (int)std::ceil(seconds * kRate / blockSize_); ++block) {
            mc->getAudioEngine().getAudioClipStreamer().pumpForTest();
            mc->getAudioEngine().audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, blockSize_, {});
            tapped.insert(tapped.end(), tap_.getReadPointer(0), tap_.getReadPointer(0) + blockSize_);
            heard.insert(heard.end(), left.begin(), left.end());
        }
    }

    TimelineAudioSourceModule& module() { return *module_; }

    std::unique_ptr<MainComponent> mc;
    synth::ClipId clip;
    std::vector<float> tapped; // the track's own output
    std::vector<float> heard;  // the device's left output

private:
    void writeSource(const juce::File& file, bool sine) {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 1, 32, {}, 0));
        stream.release();
        juce::AudioBuffer<float> data(1, (int)(6.0 * kRate));
        for (int i = 0; i < data.getNumSamples(); ++i)
            data.setSample(
                0, i, sine ? kAmp * (float)std::sin(juce::MathConstants<double>::twoPi * kSineHz * i / kRate) : kAmp);
        writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples());
    }

    int blockSize_;
    juce::File root_;
    std::unique_ptr<FakeAudioIODevice> device_;
    TimelineAudioSourceModule* module_ = nullptr;
    juce::AudioBuffer<float> tap_;
};

float largestStep(const std::vector<float>& samples) {
    float largest = 0.0f;
    for (size_t i = 1; i < samples.size(); ++i)
        largest = std::max(largest, std::abs(samples[i] - samples[i - 1]));
    return largest;
}

void writeClickWav(const juce::String& name, const std::vector<float>& samples) {
    const auto dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_CLICK_WAV_DIR", {});
    if (dir.isEmpty())
        return;
    const auto file = juce::File(dir).getChildFile(name + ".wav");
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 1, 24, {}, 0));
    stream.release();
    juce::AudioBuffer<float> data(1, (int)samples.size());
    std::copy(samples.begin(), samples.end(), data.getWritePointer(0));
    writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples());
}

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
