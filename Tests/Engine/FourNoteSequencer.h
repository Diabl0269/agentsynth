#pragma once

// A Sequencer that follows the transport and plays 60, 61, 62, 63, one a beat. Built from its saved state, so the tests
// that only need its notes do not include the sequencer's headers. Header-only; not compiled on its own.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/ModuleBase.h"
#include <memory>

namespace synth::test {

inline std::unique_ptr<juce::AudioProcessor> makeFourNoteSequencer() {
    auto processor = AIStateMapper::createModule("Sequencer");
    dynamic_cast<ModuleBase*>(processor.get())
        ->setExtraState(
            juce::JSON::parse(R"({"steps": [{"pitch": 60}, {"pitch": 61}, {"pitch": 62}, {"pitch": 63}]})"));
    for (const auto& [id, value] : {std::pair{"run", 1.0f}, {"syncToTransport", 1.0f}, {"steps", 4.0f}}) {
        auto* param = findParameterByID(processor.get(), id);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    }
    return processor;
}

} // namespace synth::test
