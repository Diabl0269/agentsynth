#pragma once

// What one cable carries, live: AudioEngine owns one probe, and the module the watched cable leaves copies that cable's
// output channel into it at the end of its render. docs/architecture/audio-engine.md#cable-probe.

#include "Modules/VisualBuffer.h"

#include <atomic>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>

namespace synth {

/** The raw output channels one cable leaves from. */
struct CableTap {
    std::uint32_t nodeUid = 0;
    int firstChannel = 0;
    int channelCount = 1;  // more than 1 for one drawn cable that carries several (a poly bus, a joined stereo pair)
    int channelStride = 1; // raw-channel gap between them
    bool slow = false;     // a control signal: the ring holds kSlowSeconds instead of its raw samples

    bool operator==(const CableTap&) const = default;
};

class CableProbe {
public:
    /** How much time the ring holds for a slow tap, long enough to show an LFO's shape. */
    static constexpr double kSlowSeconds = 2.0;
    /** A shown channel of several gives way to the loudest one once it has been silent this long. */
    static constexpr double kSilentHoldSeconds = 0.05;
    static constexpr float kSilence = 1.0e-4f;

    /** Any thread reads; the signal, oldest sample first. */
    VisualBuffer& ring() noexcept { return ring_; }

    /** Message thread: no module captures from the next block on. A block already rendering may still write, so wait
     * for it (AudioEngine::drainAudioCallbacks) before arm(). */
    void disarm() noexcept { armed_.store(0, std::memory_order_seq_cst); }
    /** Message thread, only after disarm() and a drain: empties the ring and has the module with this serial
     *  (ModuleBase::getInstanceSerial) fill it. */
    void arm(std::uint64_t moduleSerial, const CableTap& tap, double sampleRate) noexcept;
    bool isArmedFor(std::uint64_t moduleSerial) const noexcept {
        return armed_.load(std::memory_order_acquire) == moduleSerial;
    }

    /** Audio thread, the armed module's own render: copies this block of the shown channel. No lock, no allocation. */
    void capture(const juce::AudioBuffer<float>& output) noexcept;

    /** Test seam, no block rendering: the raw channel being copied. */
    int shownChannelForTest() const noexcept { return tap_.firstChannel + shown_ * tap_.channelStride; }

private:
    int pickChannel(const juce::AudioBuffer<float>& output) noexcept;
    void push(const float* samples, int numSamples) noexcept;

    VisualBuffer ring_;
    std::atomic<std::uint64_t> armed_{0}; // the serial of the one module that may write below; 0 = none
    // Written by arm() while nothing is armed, then by the armed module's render only.
    CableTap tap_;
    int samplesPerPoint_ = 1;
    int silentHold_ = 0;
    int shown_ = 0;
    int silentFor_ = 0;
    int pointFill_ = 0;
    float pointExtreme_ = 0.0f;
};

/** Audio thread, on ModuleBase::processBlock's stack: captures `output` as the render returns, whichever way it does.
 *  One load when the module has never been probed. */
class CableProbeTap {
public:
    CableProbeTap(CableProbe* probe, std::uint64_t moduleSerial, const juce::AudioBuffer<float>& output) noexcept
        : probe_(probe != nullptr && probe->isArmedFor(moduleSerial) ? probe : nullptr)
        , output_(output) {}
    ~CableProbeTap() {
        if (probe_ != nullptr)
            probe_->capture(output_);
    }
    CableProbeTap(const CableProbeTap&) = delete;
    CableProbeTap& operator=(const CableProbeTap&) = delete;

private:
    CableProbe* const probe_;
    const juce::AudioBuffer<float>& output_;
};

} // namespace synth
