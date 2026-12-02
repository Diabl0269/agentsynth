#pragma once

#include "MixerValueField.h"
#include "Modules/ParameterText.h"
#include <juce_gui_basics/juce_gui_basics.h>

// MixerPanValueText.h: the pan value field ("L 100", "C", "R 100") beside a strip's pan knob, in the same group, so
// the number next to the knob is never mistaken for another control's. A MixerValueField: not a mouse target and
// hidden from screen readers, because the knob itself already announces its value (applyPanAccessibilityText).
namespace synth::ui {

class MixerPanValueText : public MixerValueField {
public:
    MixerPanValueText() { setText("C"); }

    void setPan(double pan) { setText(synth::panToText((float)pan)); }
    juce::String getTextForTest() const { return getText(); }
};

} // namespace synth::ui
