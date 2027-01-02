// Which hits of a drum pattern sound at a given Density and Variation. Pure maths, free of any module or clip type, so
// the Drum Sequencer and drum clips share one rule. docs/modules/drum-sequencer.md#density-and-variation.
#pragma once

#include <cstdint>

namespace synth {

/** The Density at which a pattern plays exactly as drawn. */
inline constexpr double kDrumDensityAsDrawn = 0.5;

/** One hit's place in the rule. Drawn hits have thresholds up to 0.48 and added ones from 0.52, so a value within a
 *  rounding error of 50% still plays the pattern as drawn. */
struct DrumHitRule {
    double threshold = 0.0;
    std::uint64_t key = 0; ///< from the drum and the place in the pattern, so an edit elsewhere never changes the rolls
};

/** What the kits' knobs do to a track's drum clips right now, for a display that marks the hits a pass adds or skips.
 */
struct DrumBeatNow {
    double density = kDrumDensityAsDrawn; ///< of the whole beat; may lie outside 0..1 with a cable
    double variation = 0.0;
    std::int64_t pass = 0;
};

/** The threshold of the hit ranked `rank` of `count` in its drum; rank 0 is the drawn hit that thinning drops last. */
double drawnHitThreshold(int rank, int count) noexcept;
/** The same for added hits; rank 0 is the first one Density adds, and the last arrives at 100%. */
double addedHitThreshold(int rank, int count) noexcept;

/** The hit's key: the same drum at the same clip-relative beat always gets the same one. */
std::uint64_t drumHitKey(int pitch, double beat) noexcept;

/** How much a beat of the bar matters: 1 on the downbeat, less on each finer division. */
double metricalWeight(double beatInBar, double beatsPerBar) noexcept;
/** Higher = kept longer when Density goes down: accents, then strong beats, then loudness. */
double drawnHitScore(double beatInBar, double beatsPerBar, int velocity, std::uint64_t key) noexcept;
/** Higher = added sooner when Density goes up. `echoesHit`: the drum has a drawn hit half a bar or a bar away;
 *  `leadsIntoHit`: a drawn hit follows on the next step. */
double addedHitScore(double beatInBar, double beatsPerBar, bool echoesHit, bool leadsIntoHit,
                     std::uint64_t key) noexcept;

/** Whether the hit sounds on `pass`. Raising `density` only ever adds hits within one pass; Density 0 is silent.
 *  Variation trades some weak drawn hits for likely added ones, picked again each pass; 0 trades none. The answer
 *  depends on its arguments alone. Audio-thread safe. */
bool drumHitSounds(const DrumHitRule& rule, double density, double variation, std::uint32_t seed,
                   std::int64_t pass) noexcept;

/** A drum's own Density moved by a control for the whole beat (50% moves nothing), kept inside 0..1. */
double combinedDrumDensity(double drumDensity, double wholeBeatDensity) noexcept;
/** A hit's chance in percent after the drum's and the whole beat's Chance (0..1 each). */
int combinedDrumChance(int hitChance, double drumChance, double wholeBeatChance) noexcept;

} // namespace synth
