#include "UI/Timeline/AutomationLanes/Modulators/LfoCurveAccess.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/LFOModule.h"
#include "Modules/Shapes/MorphShapes.h"

namespace synth::ui {

namespace {

juce::AudioProcessorGraph::Node* lfoNode(juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    if (uuid.isNotEmpty())
        for (auto* node : graph.getNodes())
            if (node->properties["uuid"].toString() == uuid && dynamic_cast<LFOModule*>(node->getProcessor()))
                return node;
    return nullptr;
}

// The shape of the list the morph cursor is nearest to: this view has no dot selection of its own.
int shownShape(const LFOModule& lfo) {
    return synth::morph::nearestShapeIndex(lfo.getCustomShapes().shapes, lfo.getCurrentMorphX(), lfo.getCurrentMorphY(),
                                           lfo.isMorph3D() ? std::optional(lfo.getCurrentMorphZ()) : std::nullopt,
                                           lfo.getCurrentExtra());
}

// The ready-made shapes as the LFO plays them, over one cycle of x from -1 to 1; random steps have none.
juce::String formulaOfReadyMade(int shapeIndex) {
    static constexpr const char* kFormulas[] = {"-sin(pi*x)", "1-2*abs(x)", "x", "-sign(x)"};
    return juce::isPositiveAndBelow(shapeIndex, 4) ? kFormulas[shapeIndex] : "";
}

} // namespace

wavetable::TableSketch GraphLfoCurves::getShape(const juce::String& uuid) {
    auto* node = lfoNode(engine_.getGraph(), uuid);
    if (node == nullptr)
        return {};
    auto& lfo = *dynamic_cast<LFOModule*>(node->getProcessor());
    synth::shapes::DrawnFormula shape;
    const auto* choice = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&lfo, "shape"));
    const int index = choice != nullptr ? choice->getIndex() : 0;
    if (index == LFOModule::kCustomShapeIndex)
        shape.draw(lfo.getCustomShapes().shapes[(size_t)juce::jmax(0, shownShape(lfo))].curve);
    else
        shape.type(formulaOfReadyMade(index));
    return wavetable::TableSketch(std::move(shape));
}

void GraphLfoCurves::setShape(const juce::String& uuid, const synth::LfoCustomWave& wave) {
    auto& graph = engine_.getGraph();
    auto* node = lfoNode(graph, uuid);
    auto* lfo = node != nullptr ? dynamic_cast<LFOModule*>(node->getProcessor()) : nullptr;
    auto* choice = findParameterByID(lfo, "shape");
    if (lfo == nullptr || choice == nullptr)
        return;
    const auto before = lfo->getExtraState();
    const float oldChoice = choice->getValue();
    lfo->setCustomShapeCurve(shownShape(*lfo), wave);
    choice->setValueNotifyingHost(choice->convertTo0to1((float)LFOModule::kCustomShapeIndex));
    undo_.recordNodeExtraStateAndParameterChange(graph, node->nodeID, before, lfo->getExtraState(), "shape", oldChoice,
                                                 choice->getValue());
}

} // namespace synth::ui
