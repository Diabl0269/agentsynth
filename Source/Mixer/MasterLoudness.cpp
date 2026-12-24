// Concern: MasterLoudness's transport rules and its lock-free hand-off from the audio thread.
#include "MasterLoudness.h"

namespace synth {

void MasterLoudness::process(const float* left, const float* right, int numSamples, double sampleRate,
                             bool rolling) noexcept {
    if (suspended_.load(std::memory_order_acquire) > 0) {
        // The render rolls and stops the transport itself; the next live Play is a fresh start whatever it left.
        wasRolling_ = false;
        return;
    }
    if (sampleRate > 0.0 && sampleRate != meter_.getSampleRate())
        meter_.prepare(sampleRate);
    if (clearWindows_.exchange(false, std::memory_order_acq_rel))
        meter_.clearWindows();

    const auto asked = resetsAsked_.load(std::memory_order_acquire);
    const bool resetAsked = asked != resetsDone_.load(std::memory_order_relaxed);
    if (resetAsked || (rolling && !wasRolling_))
        meter_.resetIntegrated();
    wasRolling_ = rolling;

    meter_.process(left, right, numSamples, rolling);

    momentary_.store(meter_.getMomentary(), std::memory_order_relaxed);
    shortTerm_.store(meter_.getShortTerm(), std::memory_order_relaxed);
    integrated_.store(meter_.getIntegrated(), std::memory_order_relaxed);
    if (resetAsked)
        resetsDone_.store(asked, std::memory_order_release); // after the cleared number, which read() pairs with
}

MasterLoudness::Reading MasterLoudness::read() const noexcept {
    // Done before asked: a reset asked in between then reads as pending, never as done with the old number.
    const auto done = resetsDone_.load(std::memory_order_acquire);
    const auto asked = resetsAsked_.load(std::memory_order_acquire);
    Reading out;
    out.momentary = momentary_.load(std::memory_order_relaxed);
    out.shortTerm = shortTerm_.load(std::memory_order_relaxed);
    if (done == asked)
        out.integrated = integrated_.load(std::memory_order_relaxed);
    return out;
}

void MasterLoudness::outputStopped() noexcept {
    clearWindows_.store(true, std::memory_order_release);
    momentary_.store(LoudnessMeter::kSilence, std::memory_order_relaxed);
    shortTerm_.store(LoudnessMeter::kSilence, std::memory_order_relaxed);
}

} // namespace synth
