#pragma once

#include "LoudnessMeter.h"
#include <atomic>
#include <cstdint>

// MasterLoudness.h (docs/mixer/loudness.md): the live loudness of what leaves the master chain. The audio thread feeds
// it once per render pass; any thread reads the latest numbers. Unlike PeakMeterLatch a read consumes nothing, so the
// mixer and its mirror view show the same number.
//
// The whole-song number starts over when the transport starts, counts only while it rolls (a loop wrap is still
// rolling), and holds its last value after a stop. The short-term window always runs.
namespace synth {

class MasterLoudness {
public:
    struct Reading {
        float momentary = LoudnessMeter::kSilence;
        float shortTerm = LoudnessMeter::kSilence;
        float integrated = LoudnessMeter::kSilence;
    };

    // ---- Audio thread ----
    /** One render pass of the master output; `right` is null for a mono output. */
    void process(const float* left, const float* right, int numSamples, double sampleRate, bool rolling) noexcept;

    // ---- Any thread ----
    /** The latest numbers. A whole-song reset still on its way to the audio thread already reads as done, so the
     *  readout clears at once even with no device running. */
    Reading read() const noexcept;
    /** Starts the whole-song number over; the audio thread applies it at its next pass. */
    void requestIntegratedReset() noexcept { resetsAsked_.fetch_add(1, std::memory_order_acq_rel); }

    // ---- Message thread ----
    /** Keeps an offline render's blocks out (they come through the same render pass): nothing is measured and every
     *  number holds until resume(). Nests. */
    void suspend() noexcept { suspended_.fetch_add(1, std::memory_order_acq_rel); }
    void resume() noexcept { suspended_.fetch_sub(1, std::memory_order_acq_rel); }
    /** The device stopped, so nothing is sounding: the running windows read silence and start empty when it returns.
     *  The whole-song number holds. */
    void outputStopped() noexcept;

private:
    LoudnessMeter meter_; // audio thread only
    bool wasRolling_ = false;

    std::atomic<float> momentary_{LoudnessMeter::kSilence};
    std::atomic<float> shortTerm_{LoudnessMeter::kSilence};
    std::atomic<float> integrated_{LoudnessMeter::kSilence};
    std::atomic<std::uint32_t> resetsAsked_{0};
    std::atomic<std::uint32_t> resetsDone_{0};
    std::atomic<bool> clearWindows_{false};
    std::atomic<int> suspended_{0};
};

/** Holds the live loudness still for an offline render's lifetime. */
class MasterLoudnessSuspendGuard {
public:
    explicit MasterLoudnessSuspendGuard(MasterLoudness& loudness) noexcept
        : loudness_(loudness) {
        loudness_.suspend();
    }
    ~MasterLoudnessSuspendGuard() noexcept { loudness_.resume(); }
    MasterLoudnessSuspendGuard(const MasterLoudnessSuspendGuard&) = delete;
    MasterLoudnessSuspendGuard& operator=(const MasterLoudnessSuspendGuard&) = delete;

private:
    MasterLoudness& loudness_;
};

} // namespace synth
