#pragma once

// MacroFaceBodyHost: a folded macro card as the host of its face's card body. The body's controls belong to several
// member modules, so every per-control call carries the item's own node; this host keeps a record of the built
// controls (for their accessible names) and forwards the card-level calls to the card. MIDI Learn, Automate and rings
// are not part of it yet. docs/layout/macro-cards.md#a-folded-macro-with-a-face.
// Include this header only where a host is built (MacroCardFace.cpp); never from a widely included header.

#include "UI/Graph/CardBody/CardBodyHost.h"
#include <vector>

class MacroCardComponent;

namespace synth {

class MacroFaceBodyHost final : public CardBodyHost {
public:
    explicit MacroFaceBodyHost(MacroCardComponent& card)
        : card_(card) {}

    /** A control the body built, with the parameter it binds and the member node that owns it. */
    struct Control {
        juce::Component* widget = nullptr;
        juce::RangedAudioParameter* param = nullptr;
        NodeID node;
        juce::String kind; ///< "knob", "choice" or "switch": what a screen reader says it is.
    };
    const std::vector<Control>& controls() const noexcept { return controls_; }

    juce::Component& hostComponent() override;
    NodeID ownNode() const override { return NodeID(); }
    void updateLayout() override;
    bool updateLayoutGliding() override;
    void hostResized() override;
    void moduleResized() override;
    void moduleContentChanged() override;
    void glideCableEnds() override;
    void beginCableEndGlide(bool) override {}
    void syncPortAccessibility() override {}
    std::optional<int> parkedDotChannelAt(juce::Point<int>) const override { return std::nullopt; }
    bool refusesEdit() const override;
    void bindLearnableControl(juce::Component&, juce::RangedAudioParameter*, NodeID, bool) override {}
    void registerLearnable(juce::Component&, juce::RangedAudioParameter*, NodeID) override {}
    void listenToMouse(juce::Component&, NodeID, bool) override {}
    void wireKnobGestures(juce::Slider&, ui::CardControlGestures&, juce::RangedAudioParameter*, NodeID) override {}
    void addSlider(juce::Slider& slider, juce::RangedAudioParameter& param, juce::Label&, NodeID node) override;
    void addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param, juce::Label&, NodeID node) override;
    void addComboCaption(juce::Label&, NodeID) override {}
    void addToggle(juce::ToggleButton& toggle, NodeID node) override;
    void polyPillClicked(NodeID, bool) override {}
    void toggleMacroPolarity(NodeID, int) override {}

private:
    MacroCardComponent& card_;
    std::vector<Control> controls_;
};

} // namespace synth
