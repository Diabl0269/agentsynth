#pragma once

// EnergyWords.h: the one vocabulary for a section's energy, 1 to 5, in the arrangement words producers already use
// (breakdown, verse, build, chorus, drop, peak). It reads as a comparison ("light, like a verse") because the section
// keeps its own name on the tip's first line: an Intro of energy 2 is "light, like a verse", not a verse. The server's
// song plan prompt means the same scale: 1 sparse and soft, 5 full and busy.

#include <juce_core/juce_core.h>

namespace synth::songsteps {

struct EnergyWords {
    static constexpr int kLevels = 5;

    /** The short term of a level (1 to 5; others are clamped): "sparse and quiet". */
    static juce::String term(int energy) {
        static const char* terms[] = {"sparse and quiet", "light", "rising", "full", "everything in"};
        return terms[juce::jlimit(1, kLevels, energy) - 1];
    }

    /** The section the level sounds like in a song: "a breakdown". */
    static juce::String likeA(int energy) {
        static const char* sections[] = {"a breakdown", "a verse", "a build or pre-chorus", "a chorus or drop",
                                         "the peak"};
        return sections[juce::jlimit(1, kLevels, energy) - 1];
    }

    /** The tooltip line: "Energy 2 of 5: light, like a verse". */
    static juce::String tipLine(int energy) {
        const int level = juce::jlimit(1, kLevels, energy);
        return "Energy " + juce::String(level) + " of 5: " + term(level) + ", like " + likeA(level);
    }
};

} // namespace synth::songsteps
