#pragma once

// Keeps a pitch that moves by itself (a cable, a random spread) on the notes of a key. Header-only and juce_core only,
// like MusicalScale.h; which key applies is the module's business (Modules/PitchKey/PitchKeySwitch.h).

#include <cmath>
#include <cstdint>

namespace synth {

/** The key a pitch movement lands on; inactive leaves every movement alone. */
struct PitchKey {
    bool active = false;
    int rootPitchClass = 0;
    std::uint16_t mask = 0; ///< Root-relative, as MusicalScale::mask.

    bool contains(int note) const noexcept {
        return (mask & (1u << ((((note - rootPitchClass) % 12) + 12) % 12))) != 0;
    }
    bool operator==(const PitchKey& o) const noexcept {
        return active == o.active && rootPitchClass == o.rootPitchClass && mask == o.mask;
    }
    bool operator!=(const PitchKey& o) const noexcept { return !(*this == o); }
};

/** `semitones` of movement away from `heldNote`, landed on the nearest note of `key` or on the held note itself (a tie
 *  goes down). It returns the movement, not the note, so what the user sets by hand is added to it unchanged. No
 *  movement is no movement, whether the held note is in the key or not. Allocation-free. */
inline float snapPitchMovement(int heldNote, float semitones, const PitchKey& key) noexcept {
    constexpr float kFurthest = 240.0f; // past any audible move, and safely inside int
    if (!key.active || (key.mask & 0xFFF) == 0 || semitones == 0.0f || !(std::abs(semitones) <= kFurthest))
        return semitones;
    const auto allowed = [&](int moved) { return moved == 0 || key.contains(heldNote + moved); };
    int below = (int)std::floor(semitones);
    int above = below + 1;
    while (!allowed(below))
        --below;
    while (!allowed(above))
        ++above;
    // The float error of a cable that means exactly half way must not turn a tie upwards.
    constexpr float kTie = 1.0e-4f;
    return (float)((float)above - semitones < semitones - (float)below - kTie ? above : below);
}

/** The note a voice is holding, read off a pitch cable in Hz. A slide between two notes keeps the one it left until the
 *  cable rests, so the notes on the way are never taken for held ones; a cable that never rests is read every
 *  `kPatience` samples. Audio thread only. */
class HeldPitch {
public:
    /** A voice starts at `hz`. */
    void start(float hz) noexcept {
        lastHz_ = hz;
        adopt(hz);
    }
    /** The same for a voice that reads its cable once a block of `samples`: it is at `first` where the block starts and
     * at `last` where it ends. */
    int followBlock(float first, float last, int samples) noexcept {
        lastHz_ = first;
        // Counted short, so a slide across two or three long blocks is still a slide.
        moving_ += samples < kPatience / 3 ? samples : kPatience / 3;
        if (first == last || moving_ >= kPatience)
            adopt(first);
        return note_;
    }
    /** `samples` later the cable is at `hz`: the held MIDI note. */
    int follow(float hz, int samples) noexcept {
        moving_ = hz == lastHz_ ? kPatience : moving_ + samples;
        lastHz_ = hz;
        if (moving_ >= kPatience)
            adopt(hz);
        return note_;
    }

private:
    static constexpr int kPatience = 512;
    void adopt(float hz) noexcept {
        moving_ = 0;
        if (hz == heldHz_ || !(hz > 0.0f))
            return;
        heldHz_ = hz;
        note_ = (int)std::lround(69.0f + 12.0f * std::log2(hz / 440.0f));
    }
    float lastHz_ = 0.0f;
    float heldHz_ = 0.0f;
    int moving_ = 0;
    int note_ = 69;
};

} // namespace synth
