#pragma once

#include "Modules/ModuleBase.h"

namespace synth::ui {

/** The key a control that drives `param` of `processor` glides under on a restore (RestoreGlidingSlider.h): the same
 * for the control built again after the module was. Empty for a node with no uuid. */
inline juce::String restoreGlideKey(const juce::AudioProcessor& processor,
                                    const juce::AudioProcessorParameterWithID& param) {
    const auto* module = dynamic_cast<const ModuleBase*>(&processor);
    const auto uuid = module != nullptr ? juce::String(module->getNodeUuid()) : juce::String();
    return uuid.isEmpty() ? juce::String() : uuid + "/" + param.paramID;
}

} // namespace synth::ui
