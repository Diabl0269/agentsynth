#pragma once

// BipolarMark.h (docs/layout/polarity-mark.md): how far a control shows its "swings both ways" mark. A control whose
// polarity is the user's own choice (a Macros knob or fader) carries the component property kBipolarMarkProperty, 0
// for unipolar, 1 for bipolar and in between while the mark fades. The painters read it: a knob's value arc starts
// at 12 o'clock and a centre tick shows, a fader fills from its middle with a notch either side.

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::theme {

/** The control's own property (not an ancestor's): a float 0..1. Unset reads as 0. */
inline constexpr const char* kBipolarMarkProperty = "bipolarMark";

/** How far `control` shows the bipolar mark now, 0..1 (0 when the property is unset). */
inline float bipolarMarkOf(const juce::Component& control) {
    const auto& value = control.getProperties()[kBipolarMarkProperty];
    return value.isVoid() ? 0.0f : juce::jlimit(0.0f, 1.0f, (float)(double)value);
}

/** Sets the mark on `control` and repaints it when the value changed. */
inline void setBipolarMark(juce::Component& control, float mark) {
    mark = juce::jlimit(0.0f, 1.0f, mark);
    const auto& value = control.getProperties()[kBipolarMarkProperty];
    if (!value.isVoid() && (float)(double)value == mark)
        return;
    control.getProperties().set(kBipolarMarkProperty, mark);
    control.repaint();
}

} // namespace synth::theme
