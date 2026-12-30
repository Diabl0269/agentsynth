// CustomFilterBlend.h -- the Custom type's blended response as plain numbers, for everything that
// shows or copies it (the card's response view, "add a shape here", the editor window). It uses the
// engine's own weights and grid, so what is drawn is what the kernel designer is asked for.
#pragma once

#include "CustomFilterEngine.h"
#include <optional>
#include <vector>

namespace synth::customfilter {

constexpr int kGridSize = CustomFilterEngine::kGridSize;

/** The shapes' dB curves blended at map position (x, y), on the engine's kGridSize log-frequency grid
 *  (grid point i is x = i / (kGridSize - 1)). No shift, no depth. Every `z` below is the 3D map's depth cursor,
 *  empty while 3D is off, and every `extra` its cursor on Morph 4..6. */
std::vector<float> blendedGridDb(const CustomFilterShapes& shapes, float x, float y, std::optional<float> z = {},
                                 const morph::ExtraCursor& extra = {});

/** blendedGridDb with the designer's shift and depth applied: what the filter's magnitude is asked to be. */
std::vector<float> responseGridDb(const CustomFilterShapes& shapes, float x, float y, float shiftSemitones, float depth,
                                  std::optional<float> z = {}, const morph::ExtraCursor& extra = {});

/** responseGridDb with Cutoff and Resonance as the designer applies them: the curve also moves by
 *  cutoffShiftSemitones(cutoffHz) and, after depth, the resonant bell at cutoffHz is added. At the reference
 *  cutoff (440 Hz) and resonance 0 it equals the overload above. */
std::vector<float> responseGridDb(const CustomFilterShapes& shapes, float x, float y, float shiftSemitones, float depth,
                                  float cutoffHz, float resonance, std::optional<float> z = {},
                                  const morph::ExtraCursor& extra = {});
/** As above in `mode`: WholeShape applies applyWholeShapeResonance to the moved, scaled curve instead of the bell, as
 *  the designer does. */
std::vector<float> responseGridDb(const CustomFilterShapes& shapes, float x, float y, float shiftSemitones, float depth,
                                  float cutoffHz, float resonance, ResonanceMode mode, std::optional<float> z = {},
                                  const morph::ExtraCursor& extra = {});

/** Samples `gridDb` into at most `numPoints` points (at least LfoCustomWave::kMinPoints) placed on its shape: the ends,
 *  its prominent peaks (findPeaks) with the dips and flanks that keep their width, then a point wherever the straight
 *  segments still miss the grid by more than half a dB, so a flat or straight response is two points. Fewer points than
 *  the shape needs drop the least important first; x is strictly increasing and every y in [0, 1]. */
LfoCustomWave curveFromGridDb(const std::vector<float>& gridDb, int numPoints);

} // namespace synth::customfilter
