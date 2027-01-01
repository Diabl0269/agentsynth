#include "ModReadoutModel.h"

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "Modules/ADSRModule.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/Snapshots/RestingValue.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/KnobModSources.h"
#include "UI/Graph/ModMatrixEndpoints.h"
#include "UI/Graph/ModuleComponent/ModuleComponentModBand.h"
#include <algorithm>
#include <map>
#include <optional>

namespace synth::ui {

namespace {

// One cable as the readout counts it, its macro ports looked through.
struct Cable {
    juce::AudioProcessorGraph::NodeID source, dest, attenuverter;
    int destChannel = 0;
    float signal = 0.0f; ///< What it adds, in the knob's normalised travel.
    float amount = 1.0f;
    bool bipolar = true;
    bool off = false;
};

ModuleBase* moduleAt(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(id);
    return node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
}

const ModulationDisplayInfo* infoFor(const std::vector<ModulationDisplayInfo>& infos, const ModulationRouting& r) {
    for (const auto& info : infos) {
        if (r.kind == ModulationRoutingKind::AttenuverterChain) {
            if (info.attenuverterNodeID == r.attenuverterNodeID)
                return &info;
        } else if (info.attenuverterNodeID.uid == 0 && info.sourceNodeID == r.sourceNodeID &&
                   info.destNodeID == r.destNodeID && info.destChannelIndex == r.destChannelIndex) {
            return &info;
        }
    }
    return nullptr;
}

std::vector<Cable> liveCables(GraphEditor& editor) {
    auto& graph = editor.getAudioEngine().getGraph();
    const ConnectionIndex index(graph);
    const auto isPort = [&editor](juce::AudioProcessorGraph::NodeID id) {
        return editor.getMacroController().nodeIsMacroPort(id);
    };
    // The values as they are now (the panel reads them on display-rate frames, faster than the canvas tick).
    auto infos = editor.getCachedModDisplayInfo();
    editor.getAudioEngine().refreshModulationDisplayValues(infos);
    std::vector<Cable> out;
    for (const auto& routing : editor.getCachedModRoutings()) {
        if (!routing.hasDest || !routing.hasSource || routing.role != PortRole::ModCV)
            continue;
        const auto real = resolveRouting(index, routing, isPort);
        const bool chain = routing.kind == ModulationRoutingKind::AttenuverterChain;
        // A direct cable out of a Macro port belongs to whatever feeds the port. Fed by an attenuverter, it is the far
        // end of that chain, which is already counted.
        const auto from = chain ? real.source : realSourceBehindPorts(index, real.source, isPort);
        const bool throughPort = !chain && from.node != real.source.node;
        if (throughPort && dynamic_cast<AttenuverterModule*>(moduleAt(editor, from.node)) != nullptr)
            continue;
        Cable cable;
        cable.source = from.node;
        cable.dest = real.dest.node;
        cable.destChannel = real.dest.channel;
        if (chain)
            cable.attenuverter = routing.attenuverterNodeID;
        cable.off = routing.isBypassed;
        cable.amount = routing.amount;
        if (const auto* info = infoFor(infos, routing)) {
            cable.signal = info->modSignalValue;
            cable.amount = info->amount;
            cable.bipolar = info->sourceBipolar;
            cable.off = info->isBypassed;
        }
        if (auto* source = moduleAt(editor, cable.source); source != nullptr) {
            if (source->isBypassed())
                cable.off = true;
            // A direct cable adds the source's sample as it is now, sign and all (the ring's reading is an unsigned
            // peak, and a Macro port keeps none).
            if (!chain) {
                if (const auto* buffer = source->getVisualBuffer())
                    cable.signal = buffer->latest();
            }
            if (throughPort) {
                auto* macros = dynamic_cast<MacroControlModule*>(source);
                cable.bipolar =
                    macros != nullptr ? macros->isModSourceBipolarAt(from.channel) : source->isModSourceBipolar();
            }
        }
        out.push_back(cable);
    }
    return out;
}

// The modules that publish a value of their own (an exponential cutoff sweep, the newest voice) are asked for it: the
// knob's normalised travel plus the cables is only right for the others.
std::optional<float> publishedValue(ModuleBase& module, const juce::String& paramId) {
    if (auto* filter = dynamic_cast<FilterModule*>(&module)) {
        if (paramId == "cutoff")
            return filter->getCurrentCutoff();
        if (paramId == "resonance")
            return filter->getModulatedResonance();
        if (paramId == "drive")
            return filter->getModulatedDrive();
        if (paramId == "morphX")
            return filter->getModulatedMorphX();
        if (paramId == "morphY")
            return filter->getModulatedMorphY();
        if (paramId == "morphZ")
            return filter->getModulatedMorphZ();
        if (paramId == "shift")
            return filter->getModulatedShift();
        if (paramId == "depth")
            return filter->getModulatedDepth();
    }
    if (auto* lfo = dynamic_cast<LFOModule*>(&module)) {
        if (paramId == "morphX")
            return lfo->getModulatedMorphX();
        if (paramId == "morphY")
            return lfo->getModulatedMorphY();
        if (paramId == "morphZ")
            return lfo->getModulatedMorphZ();
    }
    if (auto* adsr = dynamic_cast<ADSRModule*>(&module)) {
        if (paramId == "attack")
            return adsr->getModulatedAttack();
        if (paramId == "hold")
            return adsr->getModulatedHold();
        if (paramId == "decay")
            return adsr->getModulatedDecay();
        if (paramId == "release")
            return adsr->getModulatedRelease();
        if (paramId == "sustain")
            return adsr->getModulatedSustain();
    }
    if (auto* wavetable = dynamic_cast<WavetableOscillatorModule*>(&module)) {
        if (paramId == "position")
            return wavetable->getModulatedScanPosition();
        if (paramId == "warpAmount")
            return wavetable->getModulatedWarpAmount();
    }
    return std::nullopt;
}

juce::String textWithUnit(const juce::RangedAudioParameter& param, float normalised) {
    auto text = param.getText(normalised, 64);
    const auto unit = param.getLabel();
    if (unit.isNotEmpty() && !text.containsIgnoreCase(unit))
        text << " " << unit;
    return text;
}

bool envelopeAtRest(GraphEditor& editor, juce::AudioProcessorGraph::NodeID source) {
    auto* adsr = dynamic_cast<ADSRModule*>(moduleAt(editor, source));
    return adsr != nullptr && adsr->isAtRest();
}

// `row` filled from its knob's parameter; false when the channel drives no knob.
bool fillValue(GraphEditor& editor, const std::vector<Cable>& cables, ModReadoutRow& row) {
    auto* module = moduleAt(editor, row.card);
    if (module == nullptr)
        return false;
    const juce::RangedAudioParameter* param = nullptr;
    for (const auto& target : module->getModulationTargets())
        if (target.channelIndex == row.destChannel)
            param = module->parameterForModTarget(target);
    if (param == nullptr)
        return false;

    const float base = synth::shownValueOf(*param);
    float sum = 0.0f, below = 0.0f, above = 0.0f;
    for (const auto& cable : cables) {
        if (cable.dest != row.card || cable.destChannel != row.destChannel || cable.off)
            continue;
        sum += cable.signal;
        const auto band = modDepthBandRange(base, cable.amount, cable.bipolar);
        below += band.startNorm - base;
        above += band.endNorm - base;
    }

    float position = juce::jlimit(0.0f, 1.0f, base + sum);
    if (const auto published = publishedValue(*module, param->paramID))
        position = param->convertTo0to1(*published);
    row.position = position;
    row.value = textWithUnit(*param, position);
    row.low = juce::jlimit(0.0f, 1.0f, base + below);
    row.high = juce::jlimit(0.0f, 1.0f, base + above);
    if (row.resting)
        row.low = row.high = position;
    row.name = knobModTarget(editor, row.card, row.destChannel).moduleTitle + " " +
               knobModTarget(editor, row.card, row.destChannel).paramName;
    return true;
}

} // namespace

std::vector<ModReadoutRow> modReadoutRows(GraphEditor& editor, const ModReadoutQuery& query) {
    const auto cables = liveCables(editor);
    const auto matches = [&query](const Cable& c) {
        return query.attenuverter.uid != 0 ? c.attenuverter == query.attenuverter : c.source == query.source;
    };

    struct Knob {
        ModReadoutRow row;
        juce::uint32 order = 0;
        int mine = 0;
        int mineLive = 0;
        juce::AudioProcessorGraph::NodeID source;
    };
    std::vector<Knob> knobs;
    for (const auto& cable : cables) {
        if (!matches(cable))
            continue;
        auto it = std::find_if(knobs.begin(), knobs.end(), [&cable](const Knob& k) {
            return k.row.card == cable.dest && k.row.destChannel == cable.destChannel;
        });
        if (it == knobs.end()) {
            Knob knob;
            knob.row.card = cable.dest;
            knob.row.destChannel = cable.destChannel;
            knob.source = cable.source;
            it = knobs.insert(knobs.end(), knob);
        }
        // Node ids only grow, so the newest cable has the newest attenuverter.
        it->order = juce::jmax(it->order, cable.attenuverter.uid);
        ++it->mine;
        if (!cable.off)
            ++it->mineLive;
    }
    std::stable_sort(knobs.begin(), knobs.end(), [](const Knob& a, const Knob& b) { return a.order > b.order; });

    std::vector<ModReadoutRow> rows;
    for (auto& knob : knobs) {
        knob.row.resting = knob.mineLive == 0 || envelopeAtRest(editor, knob.source);
        int live = 0;
        for (const auto& cable : cables)
            if (cable.dest == knob.row.card && cable.destChannel == knob.row.destChannel && !cable.off)
                ++live;
        knob.row.otherCables = live - knob.mineLive;
        if (fillValue(editor, cables, knob.row))
            rows.push_back(knob.row);
    }
    return rows;
}

juce::String modReadoutSourceTitle(GraphEditor& editor, juce::AudioProcessorGraph::NodeID source) {
    auto* node = editor.getAudioEngine().getGraph().getNodeForId(source);
    return node != nullptr ? synth::moduleTitle(*node) : juce::String();
}

bool modReadoutSourceHasCables(GraphEditor& editor, juce::AudioProcessorGraph::NodeID source) {
    const auto cables = liveCables(editor);
    return std::any_of(cables.begin(), cables.end(), [source](const Cable& c) { return c.source == source; });
}

juce::String modReadoutOtherCablesText(int otherCables) {
    if (otherCables <= 0)
        return {};
    return "with " + juce::String(otherCables) + (otherCables == 1 ? " other cable" : " other cables");
}

} // namespace synth::ui
