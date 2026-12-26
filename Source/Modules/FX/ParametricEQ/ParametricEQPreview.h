#pragma once

#include "Modules/FX/ParametricEQ/ParametricEQSuggestedBand.h"
#include "Modules/Shapes/LockFreeHandoff.h"
#include <array>
#include <juce_dsp/juce_dsp.h>
#include <vector>

// Suggested bands heard before they are added: a few extra filters after the EQ's own, outside its parameters, so
// nothing here is saved, undone or automated. docs/modules/fx-modules.md#trying-a-suggestion.
namespace synth::eq {

class EqPreview {
public:
    // ---------- message thread ----------

    /** Plays `bands` with every gain scaled by `amount`; a band already playing only changes its gain. False (and
     *  nothing changes) while another owner's preview plays. At most kMaxSuggestedBands bands are taken. */
    bool set(const void* owner, const std::vector<EqSuggestedBand>& bands, float amount);
    /** Fades `owner`'s preview out; another owner's is left alone. */
    void clear(const void* owner);
    /** True while someone's preview is up, even at amount 0. */
    bool isShowing() const noexcept { return owner_ != nullptr; }

    // ---------- the render ----------

    /** Not the render itself: allocates the filters. The bands fade in again afterwards. */
    void prepare(double sampleRate);
    /** Once per block, before process(): takes the newest bands and moves the gains on. */
    void advance(int numSamples) noexcept;
    /** Silent at once and from the first sample, whatever is asked for: an export never holds a preview. */
    void silence() noexcept;
    void process(float* samples, int channel, int numSamples) noexcept;
    /** False when there is nothing to hear and nothing on its way. */
    bool isActive() const noexcept { return requested_.load(std::memory_order_relaxed) || sounding_; }

    static constexpr double kFadeSeconds = 0.02;

private:
    using Bands = std::array<EqSuggestedBand, kMaxSuggestedBands>;
    using Coefs = juce::dsp::IIR::Coefficients<float>;

    struct Slot {
        EqSuggestedBand band; // the shape its filters have; a new one is taken only while the gain is 0
        juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> gainDb{0.0f};
        Coefs::Ptr coefficients;
        std::array<juce::dsp::IIR::Filter<float>, 2> filters;
        int ringing = 0; // samples left to run at 0 dB, until what the filters still hold has died away
    };

    void publish();

    const void* owner_ = nullptr;
    Bands wanted_{};
    LockFreeHandoff<Bands> handoff_;
    std::atomic<bool> requested_{false};
    std::array<Slot, kMaxSuggestedBands> slots_;
    double sampleRate_ = 44100.0;
    bool sounding_ = false;
};

} // namespace synth::eq
