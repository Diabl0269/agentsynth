#pragma once

// MorphStripModulation.h -- what a morph map's slider bar shows for the cables on the knob it stands for: the same
// range and live reading a knob's ring or a fader's bar is given, so the three always agree.
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class GraphEditor;
class ModuleBase;

namespace synth::ui {

/** The parameter `module`'s modulation target on `channel` drives; null when it has none. */
juce::RangedAudioParameter* paramForModChannel(ModuleBase* module, int channel);

/** One entry per live cable on `channel` of `node`; empty for a null `param`. Message thread only. */
std::vector<MorphMap::StripModulation> morphStripModulation(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                                                            const juce::RangedAudioParameter* param, int channel);

} // namespace synth::ui
