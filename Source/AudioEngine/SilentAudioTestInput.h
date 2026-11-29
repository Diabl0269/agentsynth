#pragma once

#include <atomic>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

// The microphone of the silent audio device: a recording the test side hands over, played into one input channel
// block by block. set() and stop() run on any non-audio thread and publish one preallocated clip through an atomic
// pointer; render() runs on the audio thread and only reads it, so it never allocates, locks or frees. A clip the
// audio thread has moved past is freed by a later set() or stop(). Without a clip (or past the end of a clip that does
// not loop) the inputs carry silence.
namespace synth {

class SilentAudioTestInput {
public:
    static constexpr int kChannels = 2;

    struct State {
        bool playing = false;
        std::int64_t position = 0; // samples played so far, counted from the clip's start (the end, once finished)
    };

    SilentAudioTestInput();
    ~SilentAudioTestInput();

    /** Starts `samples` (already at the device's rate) on input `channel` (clamped to 0..kChannels - 1) from its first
     *  sample, replacing any clip that is playing. An empty list is stop(). */
    void set(std::vector<float> samples, int channel, bool loop);
    /** Replaces the clip with silence. */
    void stop();
    /** Whether a clip is playing (including one the audio thread has not started yet) and how far it has got. */
    State state() const noexcept;

    /** Audio thread. Adds the next `numSamples` of the clip to `inputs[channel]` of the clip's channel; the other
     *  entries are left alone. `inputs` holds kChannels pointers to buffers of at least `numSamples`. */
    void render(float* const* inputs, int numSamples) noexcept;

private:
    struct Clip {
        std::vector<float> samples;
        int channel = 0;
        bool loop = false;
        std::uint64_t seq = 0;
    };

    void publish(std::unique_ptr<Clip> clip);

    juce::CriticalSection ownedLock_;
    std::vector<std::unique_ptr<Clip>> owned_; // every clip not yet freed; guarded by ownedLock_
    std::uint64_t nextSeq_ = 0;
    std::atomic<Clip*> pending_{nullptr};
    std::atomic<std::uint64_t> adoptedSeq_{0};
    std::atomic<std::int64_t> position_{0};
    std::atomic<bool> playing_{false};

    // Audio thread only.
    const Clip* current_ = nullptr;
    std::int64_t cursor_ = 0;
};

} // namespace synth
