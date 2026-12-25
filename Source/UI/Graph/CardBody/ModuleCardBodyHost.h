#pragma once

// ModuleCardBodyHost: a module card as the host of its own card body. It forwards every call to the card's members, so
// a card body built on a module behaves as it did when it held the card itself. Nested in CardBody because the card
// shares its private members with CardBody (and so with this adapter) alone.

#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyHost.h"

class ModuleComponent;

namespace synth {

class CardBody::ModuleCardBodyHost final : public CardBodyHost {
public:
    explicit ModuleCardBodyHost(ModuleComponent& card)
        : card_(card) {}

    juce::Component& hostComponent() override;
    NodeID ownNode() const override;
    void updateLayout() override;
    bool updateLayoutGliding() override;
    void hostResized() override;
    void moduleResized() override;
    void moduleContentChanged() override;
    void glideCableEnds() override;
    void beginCableEndGlide(bool unfolding) override;
    void syncPortAccessibility() override;
    std::optional<int> parkedDotChannelAt(juce::Point<int> local) const override;
    bool refusesEdit() const override;
    void bindLearnableControl(juce::Component& control, juce::RangedAudioParameter* param, NodeID node,
                              bool includeChildren) override;
    void registerLearnable(juce::Component& control, juce::RangedAudioParameter* param, NodeID node) override;
    void listenToMouse(juce::Component& control, NodeID node, bool includeChildren) override;
    void wireKnobGestures(juce::Slider& control, ui::CardControlGestures& gestures, juce::RangedAudioParameter* param,
                          NodeID node) override;
    void addSlider(juce::Slider& slider, juce::RangedAudioParameter& param, juce::Label& caption, NodeID node) override;
    void addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param, juce::Label& caption, NodeID node) override;
    void addComboCaption(juce::Label& caption, NodeID node) override;
    void addToggle(juce::ToggleButton& toggle, NodeID node) override;
    void polyPillClicked(NodeID node, bool poly) override;
    void toggleMacroPolarity(NodeID node, int macroIndex) override;

private:
    ModuleComponent& card_;
};

} // namespace synth
