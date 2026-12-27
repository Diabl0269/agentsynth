// ModuleComponentMorphCard.cpp -- builds the Custom section of the cards whose Custom type is a list of shapes on a
// morph map (the Filter's Custom type, the LFO's Custom shape): the morph map, the Edit shapes button and the Show
// Morph Map pill, which live in MorphShapesCard. The Morph X / Y knobs are ordinary body knobs in every state; the
// map's sliders move the same parameters and show their modulation, read-only. ModuleComponent is declared in
// ModuleComponent.h; the rest of its implementation lives in the sibling ModuleComponent*.cpp units.
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "CardKnobSlider.h"
#include "CutoffNoteSnap.h"
#include "Mixer/ChannelFlows/UpstreamPitchSource.h"
#include "ModuleComponent.h"
#include "ModuleComponentModBand.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "MorphShapesCard/MorphShapesCard.h"
#include "SamplerChrome/InstrumentChrome.h"
#include "Transport/TransportService.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/ModuleViews/ShapeEditor/FilterShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/LfoShapesAdapter.h"

namespace {
bool lfoShapeIsCustom(juce::AudioProcessor* module) {
    auto* shape = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, "shape"));
    return shape != nullptr && shape->getIndex() == LFOModule::kCustomShapeIndex;
}

/** The Filter's Pitch input for the per-note modes: whether it is cabled, and a way to cable it from the Pitch source
    of the voice chain feeding the card (by the same path as a hand-drawn cable, so a poly fan is all 8 edges). */
synth::ui::FilterShapesAdapter::PitchHooks filterPitchHooks(GraphEditor& owner, juce::AudioProcessorGraph& graph,
                                                            juce::AudioProcessorGraph::NodeID nodeId) {
    synth::ui::FilterShapesAdapter::PitchHooks hooks;
    hooks.state = [&graph, nodeId] {
        const synth::ConnectionIndex cables(graph);
        if (synth::hasPitchCable(cables, graph, nodeId))
            return synth::ui::PitchInput::Connected;
        return synth::upstreamPitchSource(cables, graph, nodeId) ? synth::ui::PitchInput::Missing
                                                                 : synth::ui::PitchInput::MissingNoSource;
    };
    hooks.connect = [&owner, nodeId] {
        if (synth::ui::PortConnector::connectFilterPitch(owner, nodeId))
            owner.notifyModuleContentChanged();
    };
    return hooks;
}

/** The parameter the module's modulation target on `channel` drives (the Morph X / Y knob's). */
const juce::RangedAudioParameter* morphStripParam(ModuleBase* module, int channel) {
    if (module == nullptr)
        return nullptr;
    for (const auto& target : module->getModulationTargets())
        if (target.channelIndex == channel)
            return module->parameterForModTarget(target);
    return nullptr;
}

/** What the map's bar shows for each routing on `channel`: the same range and live reading a knob's ring or a
    fader's bar is given (ModuleComponent::paintModulationRings), so the three always agree. */
std::vector<synth::ui::MorphMap::StripModulation> morphStripModulation(GraphEditor& owner,
                                                                       juce::AudioProcessorGraph::NodeID nodeId,
                                                                       const juce::RangedAudioParameter* param,
                                                                       int channel) {
    std::vector<synth::ui::MorphMap::StripModulation> out;
    if (param == nullptr)
        return out;
    const float base = param->getValue();
    const auto& hovered = owner.getHoveredModTarget();
    for (const auto& info : owner.getCachedModDisplayInfo()) {
        if (info.destNodeID != nodeId || info.destChannelIndex != channel || info.isBypassed)
            continue;
        const auto band = synth::ui::modDepthBandRange(base, info.amount, info.sourceBipolar);
        synth::ui::MorphMap::StripModulation m;
        m.baseNorm = base;
        m.modNorm = juce::jlimit(0.0f, 1.0f, base + info.modSignalValue);
        m.bandStart = band.startNorm;
        m.bandEnd = band.endNorm;
        m.positive = info.modSignalValue >= 0.0f;
        m.bandNegative = synth::ui::modDepthBandUsesNegativeColour(info.amount, info.sourceBipolar);
        m.hovered = hovered.has_value() && hovered->nodeId == nodeId && hovered->channel == channel;
        out.push_back(m);
    }
    return out;
}
} // namespace

synth::ui::ShapeDropTarget* ModuleComponent::shapeDropTarget() { return morphCard_.get(); }

void ModuleComponent::createMorphShapesCard() {
    auto* filter = dynamic_cast<FilterModule*>(module);
    auto* lfo = dynamic_cast<LFOModule*>(module);
    if (filter == nullptr && lfo == nullptr)
        return;
    synth::ui::MorphShapesCard::Host host;
    host.card = this;
    host.relayout = [this] { updateLayout(); };
    host.makeRoom = [this] { owner.handleModuleResized(this); };
    host.shapesChanged = [this] {
        if (cardBody_ != nullptr)
            cardBody_->refreshConditions();
    };
    host.settling = &settlingFootprint_;
    host.showMenu = [this](juce::PopupMenu& menu) { showContextMenuHook_(menu); };
    host.showMenuAt = [this](juce::PopupMenu& menu, juce::Rectangle<int> screenArea) {
        menuAnchor_ = screenArea;
        showContextMenuHook_(menu);
        menuAnchor_.reset();
    };
    // A map slider's right-click (card or window) opens the usual knob menu of the Morph knob it moves.
    host.stripMenu = [this](int channel, juce::Rectangle<int> screenArea,
                            const std::function<void(juce::PopupMenu&)>& extraItems) {
        auto* param =
            const_cast<juce::RangedAudioParameter*>(morphStripParam(dynamic_cast<ModuleBase*>(module), channel));
        showAutomateMenuForSlider(param, screenArea, extraItems);
    };
    host.rememberView = [this](const std::function<void(synth::CardViewState&)>& edit) { rememberCardView(edit); };
    host.title = [this] { return cardTitle(); };
    host.stripModulation = [this](int channel) {
        auto* mb = dynamic_cast<ModuleBase*>(module);
        return morphStripModulation(owner, nodeId, morphStripParam(mb, channel), channel);
    };
    host.appProperties = [this] { return owner.getModDot().host.appProperties; };
    host.shortcuts = [this] { return owner.getCardKeyboard().getShortcutManager(); };
    host.learnable = [this](juce::Component& control, juce::RangedAudioParameter* param) {
        registerMidiLearnable(control, param);
    };
    auto& graph = owner.getAudioEngine().getGraph();
    // The pills sit in their own row under Edit shapes on every card, in the footer's pill style.
    const auto stylePill = [this] {
        synth::ui::setTogglePillStyle(morphCard_->getToggle(), true);
        synth::ui::setTogglePillStyle(morphCard_->get3DToggle(), true);
        synth::ui::setTogglePillStyle(morphCard_->getAddDirectionButton(), true);
        if (morphCard_->hasCurveView())
            synth::ui::setTogglePillStyle(morphCard_->getCurveToggle(), true);
    };
    host.mapPlace = filter != nullptr ? "under Edit shapes, above the curve" : "under Edit shapes";
    if (filter != nullptr) {
        host.curveView = true;
        host.customActive = [filter] { return filter->getCurrentFilterType() == FilterModule::kCustomTypeIndex; };
        auto adapter =
            std::make_shared<synth::ui::FilterShapesAdapter>(*filter, undoManager, graph, nodeId, cardTitle());
        adapter->setPitchHooks(filterPitchHooks(owner, graph, nodeId));
        auto& transport = owner.getAudioEngine().getTransport();
        const auto songKey = [&transport] { return transport.getDocumentState().songKey; };
        adapter->setSongKeySource(songKey);
        if (auto* cutoff = dynamic_cast<synth::ui::CardKnobSlider*>(sliders[sliderParams.indexOf(
                dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(module, "cutoff")))]))
            synth::ui::cutoffsnap::wire(*cutoff, *filter, songKey);
        morphCard_ = std::make_unique<synth::ui::MorphShapesCard>(
            std::move(host), *filter, std::move(adapter), FilterModule::kMorphXCVChannel,
            FilterModule::kMorphYCVChannel, FilterModule::kMorphZCVChannel, FilterModule::kMorph4CVChannel);
        freqResponseComponent->onCustomDoubleClick = [this] {
            if (morphCard_ != nullptr)
                morphCard_->openEditor(morphCard_->nearestShapeToCursor());
        };
        stylePill();
        return;
    }
    host.customActive = [this] { return lfoShapeIsCustom(module); };
    morphCard_ = std::make_unique<synth::ui::MorphShapesCard>(
        std::move(host), *lfo,
        std::make_shared<synth::ui::LfoShapesAdapter>(*lfo, undoManager, graph, nodeId, cardTitle()),
        LFOModule::kMorphXChannel, LFOModule::kMorphYChannel, LFOModule::kMorphZChannel, LFOModule::kMorph4Channel);
    stylePill();
}

/** Opens (or raises) the shape list editor of this card's module on `shapeIndex`. */
juce::DialogWindow* ModuleComponent::openShapesWindow(int shapeIndex) {
    return morphCard_ != nullptr ? morphCard_->openEditor(shapeIndex) : nullptr;
}

// Every route into a card's editor window (its button, a double-click on the card, the "cardOpenEditor" key) presses
// the button this answers, so the three can never open different things. A card gains the other two routes by
// answering its button here.
juce::Button* ModuleComponent::cardEditorButton() const {
    if (eqPopOutButton != nullptr)
        return eqPopOutButton.get();
    if (instrumentChrome_ != nullptr)
        return instrumentChrome_->editorButton();
    if (morphCard_ != nullptr && morphCard_->getEditButton().isVisible())
        return &morphCard_->getEditButton();
    if (openPluginEditorButton != nullptr && openPluginEditorButton->isEnabled())
        return openPluginEditorButton.get();
    return nullptr;
}
