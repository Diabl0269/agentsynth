#pragma once

// RestoreGlidingSlider.h -- a juce::Slider that can draw its value travelling when a restore (undo, redo, a jump in the
// history, a step of the AI chat's versions) moves it. Only the picture trails: getValue(), the parameter and what a
// screen reader hears are final at once. Off until glideOnRestore() is called. docs/layout/undo-glide.md.

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class SliderValueGlide;

class RestoreGlidingSlider : public juce::Slider {
public:
    RestoreGlidingSlider();
    RestoreGlidingSlider(SliderStyle style, TextEntryBoxPosition textBox);
    ~RestoreGlidingSlider() override;

    /** `key` names what the slider drives ("<node uuid>/<parameter id>"), so a slider a restore built again starts from
     *  where the old one was drawn; empty: only this very slider glides. */
    void glideOnRestore(const juce::String& key = {});
    void stopGlidingOnRestore();
    /** Null while glideOnRestore() was not called. */
    SliderValueGlide* valueGlide() const noexcept { return glide_.get(); }

    void paint(juce::Graphics& g) override;
    double valueToProportionOfLength(double value) override;
    /** An override calls this one: a change of the value ends the glide. */
    void valueChanged() override;

private:
    std::unique_ptr<SliderValueGlide> glide_;
    bool painting_ = false;
};

/** glideOnRestore() on a slider held as a plain juce::Slider; `onDrawnValue` is told the value drawn on every frame and
 *  the final one, for a readout outside the slider. Nothing for a slider that is not a RestoreGlidingSlider. */
void glideOnRestore(juce::Slider& slider, const juce::String& key, std::function<void(double value)> onDrawnValue = {});

/** The proportion (0 to 1 along the travel) `slider` is drawn at now, and the value there: its own when not gliding. */
double drawnProportionOf(juce::Slider& slider);
double drawnValueOf(juce::Slider& slider);
bool isValueGliding(const juce::Slider& slider);
/** Below 1 only during the Reduce Motion fade. */
float drawnAlphaOf(const juce::Slider& slider);

} // namespace synth::ui
