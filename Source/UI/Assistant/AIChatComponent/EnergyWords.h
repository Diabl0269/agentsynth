#pragma once

// EnergyWords.h: the one vocabulary for a section's energy, 1 to 5. The number is the AI's own plan of how full a
// section should be (the song plan prompt: 1 sparse and soft, 5 full and busy); nothing measures the audio. So the
// words say what the plan intends ("Planned light, like a verse"), never a score: no "N of 5" reaches the screen, and
// the level is not compared with the other sections (every section can be planned full). They say nothing about which
// tracks play, since the tip's "Plays:" line carries that. The section keeps its own name on the tip's first line: an
// Intro planned at level 2 is "light, like a verse", not a verse.

#include <juce_core/juce_core.h>

namespace synth::songsteps {

struct EnergyWords {
    static constexpr int kLevels = 5;

    /** What the plan intends at a level (1 to 5; others are clamped): "sparse and quiet". */
    static juce::String term(int energy) {
        static const char* terms[] = {"sparse and quiet", "light", "to build up", "full", "as full as it gets"};
        return terms[juce::jlimit(1, kLevels, energy) - 1];
    }

    /** The part of a song the level is like: "a breakdown". */
    static juce::String likeA(int energy) {
        static const char* sections[] = {"a breakdown", "a verse", "a pre-chorus", "a chorus or drop", "the peak"};
        return sections[juce::jlimit(1, kLevels, energy) - 1];
    }

    /** The tooltip line: "Planned light, like a verse". */
    static juce::String planLine(int energy) {
        const int level = juce::jlimit(1, kLevels, energy);
        return "Planned " + term(level) + ", like " + likeA(level);
    }
};

} // namespace synth::songsteps
