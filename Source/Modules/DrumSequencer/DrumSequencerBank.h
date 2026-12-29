// The Drum Sequencer's eight patterns: what a project saves, and the read-only tables the audio thread plays from.
#pragma once

#include "Timeline/DrumCandidates.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <array>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <optional>

namespace synth {

inline constexpr int kDrumSequencerPatterns = 8;
inline constexpr int kMaxDrumSequencerSteps = 256;
/** A pattern has no song bar to follow, so its grid always counts bars of four beats. */
inline constexpr double kDrumSequencerBeatsPerBar = 4.0;

/** One drum's own controls in one pattern. */
struct DrumAmounts {
    float density = 0.5f; ///< 0..1; 0.5 plays the drum as drawn
    float chance = 1.0f;  ///< 0..1
    bool operator==(const DrumAmounts&) const = default;
};

/** One pattern: a clip, so the drum grid edits it as it is, and the drums that have amounts of their own. */
struct DrumSequencerPattern {
    Clip clip;
    std::map<int, DrumAmounts> drums; ///< by pitch; a missing drum has the defaults

    DrumAmounts amountsFor(int pitch) const;
};

/** Makes a clip fit to be a pattern: it starts at 0, has ids the project format accepts, is at most 256 steps long and
 *  names no file. Valid note ids are kept, because Chance and Humanise roll from them. nullopt when the clip holds a
 *  value a project could not load again. */
std::optional<Clip> clipAsDrumPattern(Clip clip);

/** All eight patterns and the seed behind Variation. */
struct DrumSequencerBank {
    std::array<DrumSequencerPattern, kDrumSequencerPatterns> patterns;
    std::uint32_t seed = 0;

    /** Eight empty one-bar patterns. */
    static DrumSequencerBank empty(std::uint32_t seed);
    juce::var toVar() const;
    /** Anything missing or malformed leaves that one pattern empty; `fallbackSeed` stands in for a missing seed. */
    static DrumSequencerBank fromVar(const juce::var& state, std::uint32_t fallbackSeed);
};

/** One pattern as the audio thread reads it. */
struct DrumSequencerTable {
    std::shared_ptr<const DrumCandidates> candidates; ///< never null
    std::array<DrumAmounts, 128> drums;
};

/** Published whole. The audio thread only reads it and never copies a pointer out of it, so the message thread always
 *  frees the candidates. */
struct DrumSequencerTables {
    std::array<DrumSequencerTable, kDrumSequencerPatterns> patterns;
    std::uint32_t seed = 0;
};

/** The pattern's table; allocates. */
DrumSequencerTable makeDrumSequencerTable(const DrumSequencerPattern& pattern,
                                          std::shared_ptr<const DrumCandidates> candidates);

} // namespace synth
