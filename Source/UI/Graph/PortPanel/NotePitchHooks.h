#pragma once

// NotePitchHooks.h -- the Pitch cable of a module whose notes go to shapes or snapshots, as the shape list adapters ask
// for it (they know no GraphEditor). Message thread only.
#include "UI/ModuleViews/ShapeEditor/ShapeListAdapter.h"
#include <juce_audio_processors/juce_audio_processors.h>

class GraphEditor;

namespace synth::ui {

/** Whether `module`'s Pitch input is cabled, which voices are held, and a way to cable it from the Pitch source of its
 * voice chain by the path of a hand-drawn cable. `editor` must outlive the hooks. */
PitchHooks notePitchHooks(GraphEditor& editor, juce::AudioProcessorGraph::NodeID module);

} // namespace synth::ui
