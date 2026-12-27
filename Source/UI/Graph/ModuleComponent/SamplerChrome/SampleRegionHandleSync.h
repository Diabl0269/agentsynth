#pragma once

// syncSampleRegionHandle() on its own, for a caller that holds a parameter's slider and need not know the handle class.

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** Re-places a Sampler Start or End handle after a value set without notification; nothing for any other slider. */
void syncSampleRegionHandle(juce::Slider& slider);

} // namespace synth::ui
