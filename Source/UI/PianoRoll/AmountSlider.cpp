#include "AmountSlider.h"

#include "UI/Controls/FineDrag/FineDragSlider.h"

namespace synth::ui {

std::unique_ptr<juce::Slider> makeAmountSlider(int rowHeight) {
    auto slider = std::make_unique<FineDragSlider>();
    slider->setSliderStyle(juce::Slider::LinearHorizontal);
    slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, rowHeight);
    slider->setRange(0.0, 100.0, 5.0);
    slider->setTextValueSuffix("%");
    slider->setWantsKeyboardFocus(true); // juce::Slider turns it off; the arrows change the value
    return slider;
}

} // namespace synth::ui
