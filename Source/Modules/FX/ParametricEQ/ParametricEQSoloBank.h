#pragma once

// SoloBank (docs/modules/fx-modules.md#parametric-eq-module): the filters behind an EQ solo, one second-order section
// per band and channel. The bands are taken out of the sound one after another and what was taken out is what plays, so
// two bands on the same spot are heard once, not twice as loud. One band alone is exactly its own filter.

#include <algorithm>
#include <array>
#include <cstdint>
#include <juce_dsp/juce_dsp.h>

namespace synth::eq {

/** Audio thread only; fixed storage, never allocates. `slots` has bit n set for each filter that plays. */
class SoloBank {
public:
    static constexpr int kSlots = 24;
    static constexpr int kChannels = 2;

    void reset() noexcept AS_NONBLOCKING { state_ = {}; }
    /** Where slot `slot`'s b0 b1 b2 a1 a2 (a0 = 1) are written. */
    float* coefficients(int slot) noexcept AS_NONBLOCKING { return coefs_[(size_t)slot].data(); }
    /** Takes over how `slots` ring in `from`, so a band heard in both goes on without a dip. */
    void carryFrom(const SoloBank& from, std::uint32_t slots) noexcept AS_NONBLOCKING;
    void process(std::uint32_t slots, int channel, float* data, int numSamples) noexcept AS_NONBLOCKING;

private:
    using State = std::array<float, 2>;
    std::array<std::array<float, 5>, kSlots> coefs_{};
    std::array<std::array<State, kSlots>, kChannels> state_{};
};

inline void SoloBank::carryFrom(const SoloBank& from, std::uint32_t slots) noexcept AS_NONBLOCKING {
    for (size_t ch = 0; ch < (size_t)kChannels; ++ch)
        for (int slot = 0; slot < kSlots; ++slot)
            if ((slots >> slot & 1u) != 0)
                state_[ch][(size_t)slot] = from.state_[ch][(size_t)slot];
}

inline void SoloBank::process(std::uint32_t slots, int channel, float* data, int numSamples) noexcept AS_NONBLOCKING {
    std::array<int, kSlots> playing{};
    int count = 0;
    for (int slot = 0; slot < kSlots; ++slot)
        if ((slots >> slot & 1u) != 0)
            playing[(size_t)count++] = slot;

    auto& states = state_[(size_t)channel];
    for (int i = 0; i < numSamples; ++i) {
        float rest = data[i];
        float heard = 0.0f;
        for (int k = 0; k < count; ++k) {
            const auto slot = (size_t)playing[(size_t)k];
            const auto& c = coefs_[slot];
            auto& z = states[slot];
            const float out = rest * c[0] + z[0];
            z[0] = rest * c[1] - out * c[3] + z[1];
            z[1] = rest * c[2] - out * c[4];
            rest -= out;
            heard += out;
        }
        data[i] = heard;
    }
    for (int k = 0; k < count; ++k)
        for (float& z : states[(size_t)playing[(size_t)k]])
            juce::dsp::util::snapToZero(z);
}

} // namespace synth::eq
