#pragma once

#include <algorithm>
#include <cstdint>

namespace synth {

/** Decides, per live device block, whether the project is at rest so the block can skip the track workers and render
 *  on the single-thread graph (byte-identical either way), leaving the workers asleep instead of waking on every
 *  device block. At rest means: the transport is stopped, no MIDI arrives in the block, and the output has stayed
 *  below kQuietPeak for kQuietSeconds. Audio thread only. */
class TrackWorkerRestGate {
public:
    static constexpr float kQuietPeak = 1.0e-5f; // about -100 dBFS
    static constexpr double kQuietSeconds = 0.5;

    /** Before the block renders: true when it may skip the workers. */
    bool atRest(bool playing, bool midiInBlock) const noexcept {
        return !playing && !midiInBlock && quietSamples_ >= quietNeeded_;
    }

    /** After the block rendered: its transport state, MIDI, output peak, length and sample rate. */
    void noteBlock(bool playing, bool midiInBlock, float outputPeak, int numSamples, double sampleRate) noexcept {
        quietNeeded_ = std::max<std::int64_t>(1, (std::int64_t)(kQuietSeconds * sampleRate));
        if (playing || midiInBlock || !(outputPeak < kQuietPeak))
            quietSamples_ = 0;
        else
            quietSamples_ = std::min(quietSamples_ + std::max(0, numSamples), quietNeeded_);
    }

private:
    std::int64_t quietSamples_ = 0;
    std::int64_t quietNeeded_ = 24000;
};

} // namespace synth
