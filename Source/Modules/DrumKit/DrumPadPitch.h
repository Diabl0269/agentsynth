#pragma once

// What note a Drum Kit pad sounds and how following the song key moves it. Header-only and shared by the audio thread
// and the card, so the note a tile shows is the note a hit plays.

#include "DrumVoices.h"
#include "Music/MusicalScale.h"
#include <cmath>
#include <optional>

namespace synth::drums {

/** Whether a pad has a pitch the song key can move, and if not, why. */
enum class Pitched { Yes, NoPitch, Recorded, NoRoot };

/** A pad's note as it plays without following: the nearest MIDI note to what it sounds, Tune included. */
struct PadPitch {
    Pitched pitched = Pitched::NoPitch;
    int own = 0;
};

/** The fractional MIDI note a frequency in Hz is. */
inline float midiOfHz(float hz) noexcept { return 69.0f + 12.0f * std::log2(hz / 440.0f); }

/** The frequency the built-in drum on General MIDI note `sound` is tuned to, or 0 for one with no clear fundamental
    (rim, clap, hats, cymbals, cowbell). `tom` is the tom's index, -1 when `sound` is not a tom. */
inline float builtInHz(int sound, int tom, float tomHz) noexcept {
    if (tom >= 0)
        return tomHz;
    if (sound == 35 || sound == 36)
        return kKickEndHz;
    if (sound == 38 || sound == 40)
        return kSnareBodyHz;
    return 0.0f;
}

/** Whole semitones from `own` to the nearest note in `key` (halfway goes down). */
inline int keyShift(int own, const MusicalScale& key) noexcept { return key.snapPitch(own) - own; }

} // namespace synth::drums
