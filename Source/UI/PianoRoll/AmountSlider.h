#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/** The 0 to 100% slider of the piano roll's small panels, in steps of 5. The caller names it and gives it a tooltip. */
std::unique_ptr<juce::Slider> makeAmountSlider(int rowHeight);

} // namespace synth::ui
