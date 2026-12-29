// MorphHostRigs.cpp -- see MorphHostRigs.h.
#include "MorphHostRigs.h"
#include "UI/Graph/CardBody/CardBody.h"

namespace synth::ui::test {

std::unique_ptr<MorphHost> makeMorphHost(bool lfo, bool window) {
    auto host = std::make_unique<MorphHost>();
    using Preset = synth::LfoCustomWave::Preset;
    if (lfo) {
        auto* module = new LFOModule();
        host->node = host->engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        synth::LfoCustomShapes list;
        list.shapes.push_back({"one", synth::LfoCustomWave::preset(Preset::Triangle), {0.15f, 0.2f}});
        list.shapes.push_back({"two", synth::LfoCustomWave::preset(Preset::Square), {0.85f, 0.2f}});
        list.shapes.push_back({"three", synth::LfoCustomWave::preset(Preset::RampUp), {0.5f, 0.85f}});
        module->setCustomShapes(list);
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, "shape")) = LFOModule::kCustomShapeIndex;
        host->adapter = std::make_shared<LfoShapesAdapter>(*module, &host->undo, host->engine.getGraph(),
                                                           host->node->nodeID, "LFO");
    } else {
        auto* module = new FilterModule(); // its default list is three shapes
        host->node = host->engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, "filterType")) =
            FilterModule::kCustomTypeIndex;
        host->adapter = std::make_shared<FilterShapesAdapter>(*module, &host->undo, host->engine.getGraph(),
                                                              host->node->nodeID, "Filter");
    }
    if (window) {
        host->window = std::make_unique<ShapeListEditor>(host->adapter, -1);
    } else {
        host->card = std::make_unique<ModuleComponent>(host->node->getProcessor(), host->node->nodeID, host->editor,
                                                       &host->undo);
        host->card->timerCallback();
        host->card->getCardBody()->flushPendingConditionUpdate();
    }
    return host;
}

} // namespace synth::ui::test
