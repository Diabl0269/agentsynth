#pragma once

// Opening the on-card layout editor over a folded macro (Edit Layout...). docs/macros/custom-module-design.md.

#include <juce_core/juce_core.h>

class GraphEditor;

namespace synth::ui {

/** Opens the editor over `macroId`'s folded card, closing any open one first. False when the macro has no folded card
 *  on screen. */
bool openMacroFaceEditor(GraphEditor& graph, const juce::String& macroId);

} // namespace synth::ui
