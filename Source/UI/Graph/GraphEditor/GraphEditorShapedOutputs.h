#pragma once

// Which output jacks have a bent curve (docs/layout/cables.md#shaped-outputs). The editor's 30 Hz tick counts, per card
// and output jack, the AttenuverterChain cables whose response curve is not straight and (on a Macros card) the knob's
// own bent curve, and hands each card its count; a card repaints only when its own count changed. Nothing here runs in
// a card's paint.

#include <juce_audio_processors/juce_audio_processors.h>

class GraphEditor;

namespace synth::ui::shaped_outputs {

/** Recounts every card's shaped outputs from the cable list and the curves now, and starts or ends the rings' fades. */
void tick(GraphEditor& editor);

} // namespace synth::ui::shaped_outputs
