// SilentAudioTestInput (Source/AudioEngine/SilentAudioTestInput.h): the recording the silent device plays into its
// input channels, driven block by block the way the device's audio thread does, and the device end to end. The
// input-free device checks are in SilentAudioDeviceTests.cpp.

#include "../Modules/Filter/AllocationCounter.h"
#include "../TestWait.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "AudioEngine/SilentAudioTestInput.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <gtest/gtest.h>
#include <mutex>
#include <numeric>
#include <vector>

namespace {

using synth::SilentAudioIODevice;
using synth::SilentAudioTestInput;

std::vector<float> ramp(int length) {
    std::vector<float> samples((size_t)length);
    std::iota(samples.begin(), samples.end(), 1.0f); // 1, 2, 3, ...: never silence, every position distinct
    return samples;
}

// Renders `blocks` (sizes in samples) and returns what each input channel received, concatenated.
std::array<std::vector<float>, 2> renderBlocks(SilentAudioTestInput& input, const std::vector<int>& blocks) {
    std::array<std::vector<float>, 2> heard;
    for (int size : blocks) {
        std::vector<float> a((size_t)size, 0.0f), b((size_t)size, 0.0f);
        float* inputs[2] = {a.data(), b.data()};
        input.render(inputs, size);
        heard[0].insert(heard[0].end(), a.begin(), a.end());
        heard[1].insert(heard[1].end(), b.begin(), b.end());
    }
    return heard;
}

juce::BigInteger inputs(int first, int count) {
    juce::BigInteger channels;
    channels.setRange(first, count, true);
    return channels;
}

} // namespace

TEST(SilentAudioTestInput, CarriesSilenceUntilARecordingIsGiven) {
    SilentAudioTestInput input;
    const auto heard = renderBlocks(input, {64, 64});
    EXPECT_EQ(std::count(heard[0].begin(), heard[0].end(), 0.0f), 128);
    EXPECT_EQ(std::count(heard[1].begin(), heard[1].end(), 0.0f), 128);
    EXPECT_FALSE(input.state().playing);
}

TEST(SilentAudioTestInput, SamplesArriveInOrderAcrossBlocksOfAnySize) {
    SilentAudioTestInput input;
    input.set(ramp(1000), 1, false);
    const auto heard = renderBlocks(input, {7, 64, 1, 300, 128, 500, 3});
    const auto wanted = ramp(1000);
    EXPECT_TRUE(std::equal(wanted.begin(), wanted.end(), heard[1].begin())) << "channel 1 carries the recording";
    EXPECT_TRUE(std::all_of(heard[1].begin() + 1000, heard[1].end(), [](float v) { return v == 0.0f; }))
        << "silence once it has run out";
    EXPECT_TRUE(std::all_of(heard[0].begin(), heard[0].end(), [](float v) { return v == 0.0f; }))
        << "the other channel stays silent";
}

TEST(SilentAudioTestInput, ReportsPlayingAndPositionUntilTheEnd) {
    SilentAudioTestInput input;
    input.set(ramp(100), 0, false);
    EXPECT_TRUE(input.state().playing) << "playing from the moment it is given, before the audio thread has started it";
    EXPECT_EQ(input.state().position, 0);
    renderBlocks(input, {40});
    EXPECT_TRUE(input.state().playing);
    EXPECT_EQ(input.state().position, 40);
    renderBlocks(input, {60}); // exactly to the end
    EXPECT_FALSE(input.state().playing);
    EXPECT_EQ(input.state().position, 100);
    renderBlocks(input, {50});
    EXPECT_EQ(input.state().position, 100);
}

TEST(SilentAudioTestInput, LoopWrapsToTheStartWithoutAGap) {
    SilentAudioTestInput input;
    input.set(ramp(10), 0, true);
    const auto heard = renderBlocks(input, {4, 13, 5});
    ASSERT_EQ(heard[0].size(), 22u);
    for (size_t i = 0; i < heard[0].size(); ++i)
        EXPECT_EQ(heard[0][i], (float)(i % 10 + 1)) << i;
    EXPECT_TRUE(input.state().playing) << "a loop never finishes";
}

TEST(SilentAudioTestInput, ANewRecordingReplacesTheOneThatIsPlayingAndStopSilencesIt) {
    SilentAudioTestInput input;
    input.set(ramp(100), 0, false);
    renderBlocks(input, {10});
    input.set(std::vector<float>(20, 0.5f), 1, false);
    auto heard = renderBlocks(input, {30});
    EXPECT_EQ(heard[0][0], 0.0f) << "the first recording is gone";
    EXPECT_EQ(heard[1][0], 0.5f);
    EXPECT_EQ(heard[1][19], 0.5f);
    EXPECT_EQ(heard[1][20], 0.0f);

    input.set(ramp(100), 0, true);
    renderBlocks(input, {5});
    input.stop();
    heard = renderBlocks(input, {5});
    EXPECT_EQ(std::count(heard[0].begin(), heard[0].end(), 0.0f), 5);
    EXPECT_FALSE(input.state().playing);
}

TEST(SilentAudioTestInput, AChannelOutOfRangeIsClamped) {
    SilentAudioTestInput input;
    input.set(ramp(4), 9, false);
    const auto heard = renderBlocks(input, {4});
    EXPECT_EQ(heard[1][0], 1.0f);
}

TEST(SilentAudioTestInput, RenderingNeverAllocates) {
    SilentAudioTestInput input;
    std::vector<float> a(256), b(256);
    float* io[2] = {a.data(), b.data()};
    input.set(ramp(1000), 0, true);
    synth::test::AllocationScope scope;
    for (int i = 0; i < 20; ++i) { // adoption, plain blocks, loop wraps
        input.render(io, 256);
        if (i == 10) {
            const int before = scope.count();
            input.render(io, 256);
            EXPECT_EQ(scope.count(), before);
        }
    }
    EXPECT_EQ(scope.count(), 0);
}

TEST(SilentAudioDevice, OffersTwoNamedInputsThatItOpensAsAsked) {
    SilentAudioIODevice device;
    EXPECT_EQ(device.getInputChannelNames(), juce::StringArray({"Test input 1", "Test input 2"}));
    EXPECT_EQ(device.getActiveInputChannels().countNumberOfSetBits(), 0) << "nothing is open yet";

    ASSERT_TRUE(device.open(inputs(0, 2), inputs(0, 2), 44100.0, 512).isEmpty());
    EXPECT_TRUE(device.getActiveInputChannels()[0]);
    EXPECT_TRUE(device.getActiveInputChannels()[1]);

    ASSERT_TRUE(device.open(inputs(1, 1), inputs(0, 2), 44100.0, 512).isEmpty());
    EXPECT_FALSE(device.getActiveInputChannels()[0]);
    EXPECT_TRUE(device.getActiveInputChannels()[1]);

    ASSERT_TRUE(device.open(inputs(0, 6), inputs(0, 2), 44100.0, 512).isEmpty());
    EXPECT_EQ(device.getActiveInputChannels().countNumberOfSetBits(), 2) << "a device with two inputs opens two";
}

TEST(SilentAudioDevice, ADeviceTypeOffersItsOneDeviceForInputToo) {
    synth::SilentAudioDeviceType type;
    EXPECT_EQ(type.getDeviceNames(true), juce::StringArray(SilentAudioIODevice::kDeviceName));
    EXPECT_EQ(type.getDefaultDeviceIndex(true), 0);
    std::unique_ptr<juce::AudioIODevice> both(
        type.createDevice(SilentAudioIODevice::kDeviceName, SilentAudioIODevice::kDeviceName));
    ASSERT_NE(both, nullptr);
    EXPECT_EQ(both->getInputChannelNames().size(), 2);
    EXPECT_EQ(type.createDevice({}, "Some microphone"), nullptr);
}

TEST(SilentAudioDevice, AManagerTurnsItsInputsOnLikeARealInterfaces) {
    juce::AudioDeviceManager manager;
    manager.addAudioDeviceType(std::make_unique<synth::SilentAudioDeviceType>());
    ASSERT_TRUE(manager.initialiseWithDefaultDevices(0, 2).isEmpty());
    ASSERT_NE(manager.getCurrentAudioDevice(), nullptr);
    EXPECT_EQ(manager.getCurrentAudioDevice()->getActiveInputChannels().countNumberOfSetBits(), 0)
        << "inputs stay off until asked for";

    auto setup = manager.getAudioDeviceSetup();
    setup.inputDeviceName = SilentAudioIODevice::kDeviceName;
    setup.useDefaultInputChannels = false;
    setup.inputChannels = inputs(0, 2);
    EXPECT_TRUE(manager.setAudioDeviceSetup(setup, true).isEmpty());
    ASSERT_NE(manager.getCurrentAudioDevice(), nullptr);
    EXPECT_EQ(manager.getCurrentAudioDevice()->getActiveInputChannels().countNumberOfSetBits(), 2);
    manager.closeAudioDevice();
}

namespace {

// Keeps every sample the first active input channel carried, in order, plus how many input channels each block had.
class InputRecorder : public juce::AudioIODeviceCallback {
public:
    void audioDeviceAboutToStart(juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const* ins, int numIns, float* const*, int, int numSamples,
                                          const juce::AudioIODeviceCallbackContext&) override {
        const std::lock_guard<std::mutex> lock(mutex_);
        channels_ = numIns;
        for (int i = 0; i < numSamples; ++i)
            heard_.push_back(numIns > 0 && ins != nullptr ? ins[0][i] : -1.0f);
    }
    size_t size() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return heard_.size();
    }
    std::vector<float> heard() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return heard_;
    }
    int channels() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return channels_;
    }

private:
    std::mutex mutex_;
    std::vector<float> heard_;
    int channels_ = -1;
};

} // namespace

TEST(SilentAudioDevice, AFedRecordingReachesTheCallbackInOrderThenSilence) {
    SilentAudioIODevice device;
    ASSERT_TRUE(device.open(inputs(1, 1), inputs(0, 2), 44100.0, 256).isEmpty());
    InputRecorder recorder;
    device.feedTestInput(ramp(1500), 1, false);
    device.start(&recorder);
    synth::test::waitUntil([&] { return recorder.size() >= 2560; }, 60000);
    synth::test::waitUntil([&] { return !device.testInputState().playing; }, 60000);
    device.stop();

    const auto heard = recorder.heard();
    ASSERT_GE(heard.size(), 2560u);
    EXPECT_EQ(recorder.channels(), 1) << "only the opened input is handed to the callback";
    const auto wanted = ramp(1500);
    EXPECT_TRUE(std::equal(wanted.begin(), wanted.end(), heard.begin()))
        << "first mismatch at " << (std::mismatch(wanted.begin(), wanted.end(), heard.begin()).first - wanted.begin());
    EXPECT_EQ(heard[1500], 0.0f);
    EXPECT_FALSE(device.testInputState().playing);
    EXPECT_NEAR(device.testInputState().positionSec, 1500.0 / 44100.0, 1.0e-9);
}

TEST(SilentAudioDevice, AClosedInputHearsNothingOfTheRecording) {
    SilentAudioIODevice device;
    ASSERT_TRUE(device.open({}, inputs(0, 2), 44100.0, 256).isEmpty());
    InputRecorder recorder;
    device.feedTestInput(ramp(500), 0, true);
    device.start(&recorder);
    synth::test::waitUntil([&] { return recorder.size() >= 512; }, 60000);
    device.stop();
    EXPECT_EQ(recorder.channels(), 0);
}
