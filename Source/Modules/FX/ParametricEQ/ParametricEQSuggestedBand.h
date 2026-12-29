#pragma once

#include "Modules/FX/ParametricEQ/ParametricEQBandTypes.h"

// One band of an EQ suggestion, apart from the fit so the module does not pull in the listening code.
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

} // namespace synth::eq
