#pragma once

// SliderGlideCalls.h -- what a caller does with a gliding slider it holds as a plain juce::Slider: opt it in, and read
// what it draws. Apart from RestoreGlidingSlider.h so that using a glide does not mean including the slider class.

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class SliderValueGlide;

/** The slider's glide, null when it has none. */
SliderValueGlide* valueGlideOf(const juce::Slider& slider);

/** glideOnRestore() on a slider held as a plain juce::Slider; `onDrawnValue` is told the value drawn on every frame and
 *  the final one, for a readout outside the slider. Nothing for a slider that is not a RestoreGlidingSlider. */
void glideOnRestore(juce::Slider& slider, const juce::String& key, std::function<void(double value)> onDrawnValue = {});

/** Sets SliderValueGlide::refreshFromModel on a slider that already glides; nothing for any other slider. */
void refreshBeforeGlide(juce::Slider& slider, std::function<void()> refresh);

/** The proportion (0 to 1 along the travel) `slider` is drawn at now, and the value there: its own when not gliding. */
double drawnProportionOf(juce::Slider& slider);
double drawnValueOf(juce::Slider& slider);
bool isValueGliding(const juce::Slider& slider);
/** Below 1 only during the Reduce Motion fade. */
float drawnAlphaOf(const juce::Slider& slider);

} // namespace synth::ui
