#pragma once

#include "UI/Controls/FineDrag/FineDragSlider.h"
#include <juce_gui_basics/juce_gui_basics.h>

// One side's slider row in the drum Ideas popover: its name with the number of hits it means, and the slider between
// "Few" and "Many". A component of its own, so the two sides cross-fade in one place.
namespace synth::ui {

class DrumIdeasSliderRow : public juce::Component {
public:
    static constexpr int kHeight = 38;
    static constexpr int kFewWidth = 32;
    static constexpr int kManyWidth = 40;
    static constexpr float kEndFont = 12.5f; ///< "Few" and "Many"

    DrumIdeasSliderRow(const juce::String& name, const juce::String& tooltip);

    juce::Slider& slider() noexcept { return slider_; }
    /** "about 24"; a negative count leaves the number as it is. */
    void setCount(int hits);
    juce::String countText() const { return count_.getText(); }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void lookAndFeelChanged() override { applyColours(); }

private:
    void applyColours();

    juce::Label name_;
    juce::Label count_;
    FineDragSlider slider_{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumIdeasSliderRow)
};

} // namespace synth::ui
