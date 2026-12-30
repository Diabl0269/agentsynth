// The note lengths a clip can store as the grid of a drum setting, looked up by their length in beats.
#pragma once

#include "Modules/Envelope/NoteLength.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <array>
#include <cmath>
#include <limits>

namespace synth::pattern_copy {

inline constexpr double kSameBeat = 1.0e-4;

inline const std::array<DrumStep, 12>& allDrumSteps() {
    static const std::array<DrumStep, 12> steps{{{NoteKind::straight, 8},
                                                 {NoteKind::straight, 16},
                                                 {NoteKind::straight, 32},
                                                 {NoteKind::straight, 64},
                                                 {NoteKind::triplet, 8},
                                                 {NoteKind::triplet, 16},
                                                 {NoteKind::triplet, 32},
                                                 {NoteKind::triplet, 64},
                                                 {NoteKind::dotted, 8},
                                                 {NoteKind::dotted, 16},
                                                 {NoteKind::dotted, 32},
                                                 {NoteKind::dotted, 64}}};
    return steps;
}

/** The step of exactly this length; unset when there is none. */
inline DrumStep drumStepOf(double beats) {
    for (const auto& step : allDrumSteps())
        if (std::abs(step.beats() - beats) < kSameBeat)
            return step;
    return {};
}

inline DrumStep nearestDrumStep(double beats) {
    DrumStep best;
    double nearest = std::numeric_limits<double>::max();
    for (const auto& step : allDrumSteps())
        if (const double away = std::abs(step.beats() - beats); away < nearest - kSameBeat) {
            nearest = away;
            best = step;
        }
    return best;
}

} // namespace synth::pattern_copy
