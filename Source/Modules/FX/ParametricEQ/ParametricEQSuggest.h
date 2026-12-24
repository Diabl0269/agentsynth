#pragma once

#include "AudioEngine/Listening/ClashDetector.h"
#include "Modules/FX/ParametricEQ/ParametricEQBandTypes.h"
#include <array>
#include <vector>

// Which bands would even out a sound: pure maths over a few seconds' average levels, no audio and no module state.
// docs/modules/fx-modules.md#suggesting-bands.
namespace synth::eq {

/** The most bands one suggestion holds. */
inline constexpr int kMaxSuggestedBands = 6;

struct EqSuggestedBand {
    BandType type = BandType::Peak;
    float freqHz = 1000.0f;
    float gainDb = 0.0f;
    float q = 0.7071f;
    bool operator==(const EqSuggestedBand&) const = default;
};

/** What was heard, averaged as power and frozen by value. Every array is in sixth-octave bands (ListenBand). */
struct EqMeasurement {
    EqMeasurement();
    using Bands = std::array<float, kNumListenBands>;
    Bands balanceDb;     // the EQ's own output: the balance is judged on this alone
    Bands editedStripDb; // the edited channel after its fader, to compare with otherDb
    Bands otherDb;       // the strongest compared channel after its fader; silent without one
    Bands clash{};       // mean clash strength, 0 to 1
    Bands curveDb{};     // what the EQ's own curve did to balanceDb while it was heard
    double binHz = 0.0;  // width of one analysis bin: bands narrower than this share a bin
    bool operator==(const EqMeasurement&) const = default;
};

/** At most min(kMaxSuggestedBands, freeSlots) bands, low to high; empty when nothing is worth changing. */
std::vector<EqSuggestedBand> suggestBands(const EqMeasurement& heard, int freeSlots);

/** The summed response of `bands` at `freqHz`, every gain scaled by `amount` (0 to 1). */
float suggestedResponseDb(const std::vector<EqSuggestedBand>& bands, float freqHz, float amount = 1.0f);

} // namespace synth::eq
