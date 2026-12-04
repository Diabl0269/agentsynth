#include "SectionLimitHint.h"

namespace synth::ui {

SectionLimitHint::SectionLimitHint(juce::Component& owner)
    : owner_(owner)
    , bubble_(owner) {
    owner_.addComponentListener(this);
}

SectionLimitHint::~SectionLimitHint() { owner_.removeComponentListener(this); }

void SectionLimitHint::press() {
    hide();
    wasShown_ = false;
}

void SectionLimitHint::update(const char* text, juce::Point<float> pointer) {
    if (text == nullptr) {
        hide();
        return;
    }
    wasShown_ = true;
    bubble_.show(pointer, text);
}

// A hidden owner gets no release, so the hint must not be waiting for one when it is shown again.
void SectionLimitHint::componentVisibilityChanged(juce::Component& component) {
    if (!component.isVisible())
        hide();
}

} // namespace synth::ui
