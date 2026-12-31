#pragma once

#include "AudioEngine/ModulationName.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include <algorithm>
#include <vector>

namespace synth {

// The parts of a modulation's name that are read off a module: its output and the control a CV jack moves.
// Message thread only.

/** One output a module offers as a modulation source: its raw channel and the jack's name. */
struct ModOutput {
    int channel = 0;
    juce::String label;
};

/** Every output of `module` that can be picked as a modulation source, one per jack head. */
inline std::vector<ModOutput> moduleModOutputs(const ModuleBase& module) {
    std::vector<ModOutput> out;
    const int numRaw = module.getTotalNumOutputChannels();
    for (int jack = 0; jack < module.getVisibleOutputPortCount(); ++jack) {
        const auto targets = module.getJackTargets(jack, /*isInput=*/false);
        for (const auto& t : targets) {
            if (t.rawHeadChannel < 0 || t.rawHeadChannel >= numRaw)
                continue;
            if (std::any_of(out.begin(), out.end(), [&](const auto& o) { return o.channel == t.rawHeadChannel; }))
                continue;
            auto label = module.getOutputPortLabel(jack);
            if (targets.size() > 1) {
                const char* role = t.role == PortRole::Pitch       ? "Pitch"
                                   : t.role == PortRole::Gate      ? "Gate"
                                   : t.role == PortRole::ModCV     ? "CV"
                                   : t.role == PortRole::Midi      ? "MIDI"
                                   : t.role == PortRole::Sidechain ? "Sidechain"
                                   : t.role == PortRole::Audio     ? "Audio"
                                                                   : "";
                if (role[0] != 0)
                    label += juce::String(" ") + role;
            }
            out.push_back({t.rawHeadChannel, label});
        }
    }
    return out;
}

/** The output part of a source's name: written for a sequencer and for a module with more than one output, empty for
 *  any other (an LFO or an envelope is its own output). */
inline juce::String modOutputName(const ModuleBase& module, int channel) {
    const bool sequencer = module.getModulationCategory() == ModulationCategory::Sequencer;
    const auto outputs = moduleModOutputs(module);
    for (const auto& output : outputs)
        if (output.channel == channel)
            return sequencer || outputs.size() > 1 ? output.label : juce::String();
    return sequencer ? module.getOutputPortLabel(0) : juce::String();
}

inline juce::String modOutputName(const juce::AudioProcessor* module, int channel) {
    const auto* base = dynamic_cast<const ModuleBase*>(module);
    return base != nullptr ? modOutputName(*base, channel) : juce::String();
}

/** A parameter's name as a modulation target: a macro knob's own name, else the parameter's. */
inline juce::String modParameterName(const juce::AudioProcessor* module, const juce::AudioProcessorParameter& param) {
    if (const auto* macros = dynamic_cast<const MacroControlModule*>(module))
        if (const auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(&param))
            if (const int index = macroIndexOf(withId->paramID); index >= 0)
                return macros->getMacroName(index);
    return param.getName(100);
}

/** What a CV jack moves: its knob's name, else the jack's. */
inline juce::String modTargetName(const ModuleBase& module, const ModulationTarget& target) {
    const auto* param = module.parameterForModTarget(target);
    return param != nullptr ? modParameterName(&module, *param) : target.name;
}

} // namespace synth
