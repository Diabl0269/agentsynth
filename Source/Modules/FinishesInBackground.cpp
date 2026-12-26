#include "FinishesInBackground.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {

void finishBackgroundWork(const juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* module = dynamic_cast<FinishesInBackground*>(node->getProcessor()))
            module->finishBackgroundWork();
}

} // namespace synth
