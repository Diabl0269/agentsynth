// EQDrawnResponse.h -- a Parametric EQ curve as drawn at one moment, as plain data: what the next curve of the All EQs
// window glides from (EQCurveComponent::glideFrom).
#pragma once

#include "Modules/FX/ParametricEQModule.h"
#include <array>
#include <vector>

namespace synth::ui {

struct EQDrawnResponse {
    ParametricEQModule::BandSnapshots dots{};
    std::array<float, ParametricEQModule::kMaxBands> alpha{}; // each dot's opacity
    std::vector<float> db;                                    // on the curve's frequency points
};

} // namespace synth::ui
