#pragma once

// PitchGridCurve.h -- a grid choice (PitchGrid.h) as the grid a CurveEditorComponent draws and snaps to.
#include "PitchGrid.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"

namespace synth::ui::pitchgrid {

/** The curve grid for a choice; nullopt when it is free on both axes (kind Off and Level Off). */
std::optional<CurveEditorComponent::CurveGrid> gridFor(const Choice& choice, const Context& context);

} // namespace synth::ui::pitchgrid
