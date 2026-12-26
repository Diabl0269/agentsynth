#pragma once

namespace juce {
class AudioProcessorGraph;
}

namespace synth {

/** ModuleBase::finishBackgroundWork() for every module of `graph`. A render that is not live calls it first, so it
 *  always starts from the real sound. Any thread but one that plays live; nothing may change the graph meanwhile. */
void finishBackgroundWork(const juce::AudioProcessorGraph& graph);

} // namespace synth
