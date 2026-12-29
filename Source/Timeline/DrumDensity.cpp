#include "DrumDensity.h"
#include "Timeline/DrumCellGrid.h"
#include "Timeline/TimelineSnapshot.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {

constexpr double kDrawnTop = 0.48;
constexpr double kAddedBottom = 0.52;
constexpr double kKeyTicksPerBeat = 960.0;
// At 100% Variation the weakest drawn hit is dropped, and the likeliest added one let in, on this share of passes.
constexpr double kMaxDropChance = 0.6;
constexpr double kMaxAddChance = 0.5;

double unit(std::uint64_t hash) noexcept { return static_cast<double>(hash >> 11) * 0x1.0p-53; }

bool isMultipleOf(double beat, double step) noexcept {
    const double count = beat / step;
    return std::abs(count - std::round(count)) < 1.0e-4;
}

} // namespace

double drawnHitThreshold(int rank, int count) noexcept {
    return count > 0 ? kDrawnTop * static_cast<double>(rank + 1) / static_cast<double>(count) : 0.0;
}

double addedHitThreshold(int rank, int count) noexcept {
    return count > 0 ? kAddedBottom + (1.0 - kAddedBottom) * static_cast<double>(rank + 1) / static_cast<double>(count)
                     : 1.0;
}

std::uint64_t drumHitKey(int pitch, double beat) noexcept {
    const auto tick = static_cast<std::uint64_t>(std::llround(std::max(0.0, beat) * kKeyTicksPerBeat));
    return TimelineSnapshot::mixHash(tick, static_cast<std::uint64_t>(std::max(0, pitch)));
}

double metricalWeight(double beatInBar, double beatsPerBar) noexcept {
    if (beatInBar < 1.0e-4)
        return 1.0;
    if (isMultipleOf(beatInBar, 1.0))
        return isMultipleOf(beatInBar, beatsPerBar * 0.5) ? 0.8 : 0.6;
    if (isMultipleOf(beatInBar, 0.5))
        return 0.4;
    return isMultipleOf(beatInBar, 0.25) || isMultipleOf(beatInBar, 1.0 / 3.0) ? 0.2 : 0.1;
}

double drawnHitScore(double beatInBar, double beatsPerBar, int velocity, std::uint64_t key) noexcept {
    return (velocity >= kDrumAccentVelocity ? 2.0 : 0.0) + metricalWeight(beatInBar, beatsPerBar) +
           0.5 * static_cast<double>(velocity) / 127.0 + 0.01 * unit(key);
}

double addedHitScore(double beatInBar, double beatsPerBar, bool echoesHit, bool leadsIntoHit,
                     std::uint64_t key) noexcept {
    const double weight = metricalWeight(beatInBar, beatsPerBar);
    // Off-beat eighths first, then sixteenths; a strong beat left empty was most likely left empty on purpose.
    const double place = weight >= 1.0 ? 0.1 : weight >= 0.6 ? 0.3 : weight >= 0.4 ? 0.5 : weight >= 0.2 ? 0.35 : 0.15;
    return place + (echoesHit ? 0.3 : 0.0) + (leadsIntoHit ? 0.15 : 0.0) + 0.2 * unit(key);
}

bool drumHitSounds(const DrumHitRule& rule, double density, double variation, std::uint32_t seed,
                   std::int64_t pass) noexcept {
    if (!(density > 0.0))
        return false;
    double threshold = rule.threshold;
    if (variation > 0.0) {
        const bool drawn = threshold < kDrumDensityAsDrawn;
        const double chance = drawn ? kMaxDropChance * threshold / kDrawnTop : kMaxAddChance * 2.0 * (1.0 - threshold);
        const auto roll = TimelineSnapshot::mixHash(rule.key ^ (static_cast<std::uint64_t>(seed) << 32),
                                                    static_cast<std::uint64_t>(pass));
        // Mirrored about 50%, so a traded hit keeps a place in the order and Density stays monotonic within the pass.
        if (unit(roll) < variation * chance)
            threshold = 1.0 - threshold;
    }
    return density >= threshold;
}

double combinedDrumDensity(double drumDensity, double wholeBeatDensity) noexcept {
    return std::clamp(drumDensity + (wholeBeatDensity - kDrumDensityAsDrawn), 0.0, 1.0);
}

int combinedDrumChance(int hitChance, double drumChance, double wholeBeatChance) noexcept {
    const double scaled =
        static_cast<double>(hitChance) * std::clamp(drumChance, 0.0, 1.0) * std::clamp(wholeBeatChance, 0.0, 1.0);
    return std::clamp(static_cast<int>(std::lround(scaled)), 0, 100);
}

} // namespace synth
