#pragma once

// An audio clip's pitch shift (Clip::pitchSemitones): the range it may take, the cent grid it is kept on, and how it
// reads. One header so the document, the engine, the keys and the field agree on all three.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <juce_core/juce_core.h>

namespace synth {

/** Two octaves each way: past that the stretch smears the sound beyond use, and a typo cannot ask for ten octaves. */
inline constexpr double kMaxClipPitchSemitones = 24.0;
/** A semitone is 100 cents; a clip's pitch is kept to the cent. */
inline constexpr double kCentsPerSemitone = 100.0;

inline bool isValidClipPitch(double semitones) noexcept {
    return std::isfinite(semitones) && std::abs(semitones) <= kMaxClipPitchSemitones;
}

/** Whole cents: the one unit a pitch is rounded, compared and shown in (so 2.995 is 300 cents, never "2 st 100 ct"). */
inline std::int64_t clipPitchCents(double semitones) noexcept {
    return std::isfinite(semitones) ? (std::int64_t)std::llround(semitones * kCentsPerSemitone) : 0;
}

/** `semitones` rounded to the cent and held inside the range. */
inline double clampedClipPitch(double semitones) noexcept {
    const auto limit = (std::int64_t)std::llround(kMaxClipPitchSemitones * kCentsPerSemitone);
    return (double)std::clamp(clipPitchCents(semitones), -limit, limit) / kCentsPerSemitone;
}

/** "+3 st", "-1.5 st", "+0.25 st", "0 st": semitones with the cents as decimals, no trailing zeros. */
inline juce::String clipPitchText(double semitones) {
    const auto cents = clipPitchCents(semitones);
    const auto absCents = cents < 0 ? -cents : cents;
    juce::String text = cents < 0 ? "-" : (cents > 0 ? "+" : "");
    text << juce::String((juce::int64)(absCents / 100));
    if (const int fraction = (int)(absCents % 100); fraction != 0)
        text << "." << (fraction % 10 == 0 ? juce::String(fraction / 10) : juce::String(fraction).paddedLeft('0', 2));
    return text + " st";
}

/** The speech form for a screen reader: "plus 3 semitones", "minus 1.5 semitones". */
inline juce::String clipPitchSpeech(double semitones) {
    const auto cents = clipPitchCents(semitones);
    auto text = clipPitchText(semitones).upToLastOccurrenceOf(" st", false, false);
    text = text.replaceCharacter('+', ' ').trim();
    const bool one = cents == 100 || cents == -100;
    return juce::String(cents < 0 ? "minus " : "plus ") + text.trimCharactersAtStart("-") +
           (one ? " semitone" : " semitones");
}

} // namespace synth
