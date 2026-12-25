#pragma once

#include "AudioEngine/SilentAudioTestInput.h"
#include <atomic>
#include <cstdint>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_core/juce_core.h>

// A device type with one device that renders on its own thread at the wall clock's pace and throws the samples away. It
// offers two input channels that carry silence until a test hands them a recording (feedTestInput). An automation
// launch (and a test that wants a live audio thread) adds it to an AudioDeviceManager before initialise(), so the
// platform's device types are never created and no hardware is touched.
namespace synth {

class SilentAudioIODevice
    : public juce::AudioIODevice
    , private juce::Thread {
public:
    static constexpr const char* kTypeName = "Silent";
    static constexpr const char* kDeviceName = "Silent test output";
    static constexpr int kMaxOutputLatency = 96000;
    static constexpr int kMaxOutputs = 32;

    /** `outputLatencySamples` is what getOutputLatencyInSamples() reports (clamped to 0..kMaxOutputLatency);
     *  `numOutputs` is how many outputs the device has (clamped to 1..kMaxOutputs). */
    explicit SilentAudioIODevice(int outputLatencySamples = 0, int numOutputs = 2);
    ~SilentAudioIODevice() override;

    juce::StringArray getOutputChannelNames() override;
    juce::StringArray getInputChannelNames() override;
    juce::Array<double> getAvailableSampleRates() override;
    juce::Array<int> getAvailableBufferSizes() override;
    int getDefaultBufferSize() override;

    juce::String open(const juce::BigInteger& inputChannels, const juce::BigInteger& outputChannels, double sampleRate,
                      int bufferSizeSamples) override;
    void close() override;
    bool isOpen() override;

    /** Message thread. Calls audioDeviceAboutToStart, then renders blocks on the device thread. */
    void start(juce::AudioIODeviceCallback* callback) override;
    /** Message thread. Returns only once the device thread is out of the callback; then audioDeviceStopped. */
    void stop() override;
    bool isPlaying() override;

    juce::String getLastError() override;
    int getCurrentBufferSizeSamples() override;
    double getCurrentSampleRate() override;
    int getCurrentBitDepth() override;
    juce::BigInteger getActiveOutputChannels() const override;
    juce::BigInteger getActiveInputChannels() const override;
    int getOutputLatencyInSamples() override;
    int getInputLatencyInSamples() override;

    /** Any thread. Like a driver's number, the engine reads it at the next start (audioDeviceAboutToStart). */
    void setOutputLatency(int samples) noexcept;

    /** Message thread. Plays `samples` (at getCurrentSampleRate()) into input channel `channel` (0 or 1) from the first
     *  sample, replacing what plays; the input carries silence once they run out, or they repeat with `loop`. The
     *  channel is heard only while the device is open with it on. */
    void feedTestInput(std::vector<float> samples, int channel, bool loop);
    /** Message thread. Back to silence on the inputs. */
    void stopTestInput();
    /** Whether a fed recording is playing and the seconds of it played so far. */
    struct TestInputState {
        bool playing = false;
        double positionSec = 0.0;
    };
    TestInputState testInputState() const noexcept;

    /** Any thread. Blocks handed to the callback since construction. */
    std::int64_t blocksRendered() const noexcept { return blocks_.load(std::memory_order_relaxed); }

private:
    void run() override;

    double sampleRate_ = 44100.0;
    int blockSize_ = 512;
    const int numOutputs_;
    juce::BigInteger activeOutputs_;
    std::atomic<int> outputLatency_{0};
    std::atomic<bool> open_{false};
    std::atomic<unsigned> activeInputs_{0}; // bit n: input channel n was opened on
    SilentAudioTestInput testInput_;
    std::atomic<bool> playing_{false};
    juce::CriticalSection callbackLock_;
    juce::AudioIODeviceCallback* callback_ = nullptr;
    std::atomic<std::int64_t> blocks_{0};
};

class SilentAudioDeviceType : public juce::AudioIODeviceType {
public:
    SilentAudioDeviceType();

    /** Any thread. The output latency devices created from now on report. */
    void setOutputLatency(int samples) noexcept;
    /** Any thread. How many outputs devices created from now on have (clamped to 1..kMaxOutputs). */
    void setOutputCount(int outputs) noexcept;
    int getOutputCount() const noexcept { return outputCount_.load(std::memory_order_relaxed); }

    void scanForDevices() override;
    juce::StringArray getDeviceNames(bool wantInputNames = false) const override;
    int getDefaultDeviceIndex(bool forInput) const override;
    int getIndexOfDevice(juce::AudioIODevice* device, bool asInput) const override;
    bool hasSeparateInputsAndOutputs() const override;
    juce::AudioIODevice* createDevice(const juce::String& outputDeviceName,
                                      const juce::String& inputDeviceName) override;

private:
    std::atomic<int> outputLatency_{0};
    std::atomic<int> outputCount_{2};
};

} // namespace synth
