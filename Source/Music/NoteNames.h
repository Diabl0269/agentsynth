#pragma once

#include <algorithm>
#include <juce_core/juce_core.h>
#include <optional>
#include <string>

namespace synth {

/** The octave number MIDI 60 (middle C) gets in every note name the app shows or reads: "C3". One place, so no
 *  surface drifts to another convention. Only a file format with its own convention (SFZ: C4) passes another. */
inline constexpr int kMiddleCOctave = 3;

/** "C#3"-style name of a MIDI pitch (sharps), middle C (60) being "C3". Any integer reads (a pitch grid names notes
 *  past 127); callers that mean a MIDI note clamp it first. */
inline juce::String noteNameWithOctave(int pitch, int middleCOctave = kMiddleCOctave) {
    static const char* const kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int pitchClass = ((pitch % 12) + 12) % 12;
    const int octave = (pitch - pitchClass) / 12;
    return juce::String(kNames[pitchClass]) + juce::String(octave - 5 + middleCOctave);
}

/** The pitch a typed note name means: a letter A to G, an optional # or b, an optional minus and the octave number,
 *  as "C#3" or "Bb-1" (case of the letter does not matter; `middleCOctave` is the octave MIDI 60 is in, the app's
 *  own names use the default). Nothing when it is not such a name or the pitch is outside 0..127. */
inline std::optional<int> parseNoteName(const std::string& text, int middleCOctave = kMiddleCOctave) noexcept {
    size_t i = 0;
    while (i < text.size() && text[i] == ' ')
        ++i;
    if (i >= text.size())
        return std::nullopt;
    static constexpr int kBase[7] = {9, 11, 0, 2, 4, 5, 7}; // A B C D E F G
    const char letter = text[i];
    const char upper = (char)((letter >= 'a' && letter <= 'g') ? letter - 'a' + 'A' : letter);
    if (upper < 'A' || upper > 'G')
        return std::nullopt;
    int pitchClass = kBase[upper - 'A'];
    ++i;
    if (i < text.size() && (text[i] == '#' || text[i] == 'b')) {
        pitchClass += text[i] == '#' ? 1 : -1;
        ++i;
    }
    bool negative = false;
    if (i < text.size() && text[i] == '-') {
        negative = true;
        ++i;
    }
    if (i >= text.size() || text[i] < '0' || text[i] > '9')
        return std::nullopt;
    int octave = 0;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i) {
        octave = octave * 10 + (text[i] - '0');
        if (octave > 99)
            return std::nullopt;
    }
    while (i < text.size() && text[i] == ' ')
        ++i;
    if (i != text.size())
        return std::nullopt;
    if (negative)
        octave = -octave;
    const int pitch = (octave + 5 - middleCOctave) * 12 + pitchClass;
    if (pitch < 0 || pitch > 127)
        return std::nullopt;
    return pitch;
}

} // namespace synth
