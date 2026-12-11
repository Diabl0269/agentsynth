// MacroFaceBodyHost.cpp -- the macro card answering for its face's card body.
#include "MacroFaceBodyHost.h"
#include "MacroCardComponent.h"

namespace synth {

juce::Component& MacroFaceBodyHost::hostComponent() { return card_; }

void MacroFaceBodyHost::updateLayout() { card_.faceContentChanged(); }

bool MacroFaceBodyHost::updateLayoutGliding() {
    card_.faceContentChanged();
    return false;
}

void MacroFaceBodyHost::hostResized() { card_.resized(); }

void MacroFaceBodyHost::moduleResized() { card_.faceResized(); }

void MacroFaceBodyHost::moduleContentChanged() { card_.faceCableEndsMoved(); }

void MacroFaceBodyHost::glideCableEnds() { card_.faceCableEndsMoved(); }

bool MacroFaceBodyHost::refusesEdit() const { return card_.faceRefusesEdit(); }

void MacroFaceBodyHost::addSlider(juce::Slider& slider, juce::RangedAudioParameter& param, juce::Label&, NodeID node) {
    controls_.push_back({&slider, &param, node, "knob"});
}

void MacroFaceBodyHost::addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param, juce::Label&, NodeID node) {
    controls_.push_back({&combo, &param, node, "choice"});
}

void MacroFaceBodyHost::addToggle(juce::ToggleButton& toggle, NodeID node) {
    controls_.push_back({&toggle, nullptr, node, "switch"});
}

} // namespace synth
