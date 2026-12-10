#include "PolarityChip.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/UIAnimation.h"

namespace synth {

namespace {
constexpr const char* kChipIdPrefix = "polarityChip";
constexpr int kInset = 3;
} // namespace

PolarityChip::PolarityChip(juce::Component& control, int macroIndex, Place placeOnControl, std::function<void()> flip)
    : juce::ToggleButton("Bi")
    , control_(control)
    , macroIndex_(macroIndex)
    , place_(placeOnControl)
    , flip_(std::move(flip)) {
    setComponentID(kChipIdPrefix + juce::String(macroIndex));
    synth::ui::setTogglePillStyle(*this, true);
    setClickingTogglesState(false); // the parameter is the truth; a click asks, undo and the menu answer the same way
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    onClick = [this] { activate(); };
    control_.addAndMakeVisible(*this);
    control_.addComponentListener(this);
    place();
}

PolarityChip::~PolarityChip() { control_.removeComponentListener(this); }

PolarityChip* PolarityChip::of(juce::Component& control, int macroIndex) {
    for (auto* child : control.getChildren())
        if (child->getComponentID() == kChipIdPrefix + juce::String(macroIndex))
            return static_cast<PolarityChip*>(child);
    return nullptr;
}

PolarityChip* PolarityChip::forFocus(juce::Component* focused) {
    if (auto* chip = dynamic_cast<PolarityChip*>(focused))
        return chip;
    for (auto* c = focused; c != nullptr; c = c->getParentComponent())
        for (auto* child : c->getChildren())
            if (auto* chip = dynamic_cast<PolarityChip*>(child))
                return chip; // the first chip a control carries: a pad's X axis
    return nullptr;
}

void PolarityChip::follow(bool bipolar, const juce::String& controllerName) {
    setToggleState(bipolar, juce::dontSendNotification);
    setTitle(controllerName + " bipolar");
}

void PolarityChip::activate() {
    if (flip_)
        flip_();
}

juce::String PolarityChip::getTooltip() {
    const auto* shortcuts = synth::ui::shortcutsReachableFrom(this);
    const auto key = shortcuts != nullptr ? shortcuts->getBinding("cardTogglePolarity") : juce::KeyPress('u');
    const juce::String what = place_ == Place::padX ? "X axis " : place_ == Place::padY ? "Y axis " : juce::String();
    return synth::ui::formatShortcutHint(
        what + (getToggleState() ? "Bipolar: swings both ways around the middle" : "Unipolar: click for bipolar"),
        key.isValid() ? ShortcutManager::keyPressToDisplayString(key) : juce::String());
}

void PolarityChip::componentMovedOrResized(juce::Component&, bool, bool wasResized) {
    if (wasResized)
        place();
}

// A knob's bottom centre above its value, a fader's foot under its value, a pad's X chip on
// the bottom edge of the plot and its Y chip on the left edge.
void PolarityChip::place() {
    const auto area = control_.getLocalBounds();
    juce::Rectangle<int> chip(kWidth, kHeight);
    switch (place_) {
    case Place::knob: {
        // Hangs from the dial's bottom, in the gap its arc leaves, just above the value: narrow enough to clear the
        // arc's ends, and clear of the value text and the curve glyph beside it.
        const auto* slider = dynamic_cast<const juce::Slider*>(&control_);
        const int valueHeight = slider != nullptr ? slider->getTextBoxHeight() : 0;
        chip.setSize(kKnobWidth, kHeight);
        chip.setPosition(area.getCentreX() - kKnobWidth / 2, area.getBottom() - valueHeight - kHeight);
        break;
    }
    case Place::fader:
        chip.setPosition(area.getCentreX() - kWidth / 2, area.getBottom() - kHeight - 2);
        break;
    case Place::padX:
        chip.setPosition(area.getRight() - kWidth - kInset - 1, area.getBottom() - 16 - kHeight - kInset);
        break;
    case Place::padY:
        chip.setPosition(area.getX() + kInset + 1, area.getY() + kInset + 1);
        break;
    }
    setBounds(chip);
}

} // namespace synth
