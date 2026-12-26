#include "FinishBackgroundWork.h"
#include "ModuleBase.h"

namespace synth {

void finishBackgroundWork(const juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->finishBackgroundWork();
}

} // namespace synth
