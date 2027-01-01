// MorphStripModulation.cpp -- see MorphStripModulation.h.
#include "MorphStripModulation.h"
#include "AudioEngine/ModulationRoutingTypes.h"
#include "ModuleComponentModBand.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth::ui {

juce::RangedAudioParameter* paramForModChannel(ModuleBase* module, int channel) {
    if (module == nullptr)
        return nullptr;
    for (const auto& target : module->getModulationTargets())
        if (target.channelIndex == channel)
            return const_cast<juce::RangedAudioParameter*>(
                static_cast<const juce::RangedAudioParameter*>(module->parameterForModTarget(target)));
    return nullptr;
}

std::vector<MorphMap::StripModulation> morphStripModulation(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                                                            const juce::RangedAudioParameter* param, int channel) {
    std::vector<MorphMap::StripModulation> out;
    if (param == nullptr)
        return out;
    const float base = synth::shownValueOf(*param);
    const auto& hovered = editor.getHoveredModTarget();
    for (const auto& info : editor.getCachedModDisplayInfo()) {
        if (info.destNodeID != node || info.destChannelIndex != channel || info.isBypassed)
            continue;
        const auto band = modDepthBandRange(base, info.amount, info.sourceBipolar);
        MorphMap::StripModulation m;
        m.baseNorm = base;
        m.modNorm = juce::jlimit(0.0f, 1.0f, base + info.modSignalValue);
        m.bandStart = band.startNorm;
        m.bandEnd = band.endNorm;
        m.positive = info.modSignalValue >= 0.0f;
        m.bandNegative = modDepthBandUsesNegativeColour(info.amount, info.sourceBipolar);
        m.hovered = hovered.has_value() && hovered->nodeId == node && hovered->channel == channel;
        out.push_back(m);
    }
    return out;
}

} // namespace synth::ui
