#pragma once

// ShapeSaveFlow.h -- saving a curve to the shape library from any window: asks for a name (again when it is empty),
// asks before replacing a saved shape of that name, saves, and says how it went. The curve is carried by value, so the
// window it came from may change or close meanwhile.
#include <juce_core/juce_core.h>

namespace synth {
struct LfoCustomWave;
}
namespace synth::shapes {
enum class ShapeKind;
}

namespace synth::ui {

void saveShapeAskingForName(synth::shapes::ShapeKind kind, const juce::String& suggestedName,
                            const synth::LfoCustomWave& curve);

} // namespace synth::ui
