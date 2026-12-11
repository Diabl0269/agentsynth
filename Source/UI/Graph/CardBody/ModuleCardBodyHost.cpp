// ModuleCardBodyHost.cpp -- the module card answering for its own card body: each call is the card member the body used
// to call directly. The node every call carries is the card's own here and is ignored.
#include "UI/Graph/CardBody/ModuleCardBodyHost.h"
#include "UI/Graph/CardBody/PolarityMenuItem.h"
#include "UI/Graph/GraphEditor/CableEndGlide.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"

namespace synth {

juce::Component& CardBody::ModuleCardBodyHost::hostComponent() { return card_; }

CardBodyHost::NodeID CardBody::ModuleCardBodyHost::ownNode() const { return card_.getNodeId(); }

void CardBody::ModuleCardBodyHost::updateLayout() { card_.updateLayout(); }

bool CardBody::ModuleCardBodyHost::updateLayoutGliding() { return card_.updateLayoutGliding(); }

void CardBody::ModuleCardBodyHost::hostResized() { card_.resized(); }

void CardBody::ModuleCardBodyHost::moduleResized() { card_.owner.handleModuleResized(&card_); }

void CardBody::ModuleCardBodyHost::moduleContentChanged() { card_.owner.notifyModuleContentChanged(); }

void CardBody::ModuleCardBodyHost::glideCableEnds() { card_.glideCableEnds(); }

void CardBody::ModuleCardBodyHost::beginCableEndGlide(bool unfolding) {
    if (auto* memo = graph_editor_paint::CanvasMemo::of(card_.owner))
        memo->cableEndGlide().begin(card_, unfolding);
}

void CardBody::ModuleCardBodyHost::syncPortAccessibility() { card_.syncPortAccessibility(); }

std::optional<int> CardBody::ModuleCardBodyHost::parkedDotChannelAt(juce::Point<int> local) const {
    return card_.parkedDotChannelAt(local);
}

bool CardBody::ModuleCardBodyHost::refusesEdit() const { return card_.owner.getLoadReveal().refuseEdit(); }

void CardBody::ModuleCardBodyHost::bindLearnableControl(juce::Component& control, juce::RangedAudioParameter* param,
                                                        NodeID, bool includeChildren) {
    control.addMouseListener(&card_, includeChildren);
    card_.registerMidiLearnable(control, param);
}

void CardBody::ModuleCardBodyHost::registerLearnable(juce::Component& control, juce::RangedAudioParameter* param,
                                                     NodeID) {
    card_.registerMidiLearnable(control, param);
}

void CardBody::ModuleCardBodyHost::listenToMouse(juce::Component& control, NodeID, bool includeChildren) {
    control.addMouseListener(&card_, includeChildren);
}

void CardBody::ModuleCardBodyHost::wireKnobGestures(juce::Slider& control, ui::CardControlGestures& gestures,
                                                    juce::RangedAudioParameter* param, NodeID) {
    card_.wireCardControlGestures(control, gestures, param);
}

void CardBody::ModuleCardBodyHost::addSlider(juce::Slider& slider, juce::RangedAudioParameter& param,
                                             juce::Label& caption, NodeID) {
    card_.sliders.add(&slider);
    card_.sliderParams.add(&param);
    card_.sliderLabels.add(&caption);
}

void CardBody::ModuleCardBodyHost::addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param,
                                            juce::Label& caption, NodeID) {
    card_.comboBoxes.add(&combo);
    card_.comboParams.add(&param);
    card_.comboLabels.add(&caption);
}

void CardBody::ModuleCardBodyHost::addComboCaption(juce::Label& caption, NodeID) { card_.comboLabels.add(&caption); }

void CardBody::ModuleCardBodyHost::addToggle(juce::ToggleButton& toggle, NodeID) { card_.toggles.add(&toggle); }

void CardBody::ModuleCardBodyHost::polyPillClicked(NodeID, bool poly) {
    card_.owner.getPolyChain().polyPillClicked(card_.getNodeId(), poly);
}

void CardBody::ModuleCardBodyHost::toggleMacroPolarity(NodeID, int macroIndex) {
    synth::toggleMacroPolarity(card_.owner, card_.undoManager, card_.getNodeId(), macroIndex);
}

} // namespace synth
