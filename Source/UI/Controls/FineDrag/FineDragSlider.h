#pragma once

// A juce::Slider whose drag slows to FineDrag::kRate while Shift is held (rotary angle, rotary and linear drags,
// absolute and relative modes alike). It feeds the base class a pointer that has travelled only the scaled distance,
// so juce::Slider's own maths, gesture notifications and snapping are untouched and the value never jumps when Shift
// is pressed or released mid-drag. Every slider in the app derives from this (or from a class that does); the guard
// FineDragEveryControl in Tests/UI/Controls/FineDragTests.cpp fails on a juce::Slider that does not.

#include "UI/Layout/KeyGlide/RestoreGlidingSlider.h"
#include <memory>

namespace synth::ui {

class FineDrag; // not included: this header is wide (the header-reach guard)

class FineDragSlider : public RestoreGlidingSlider {
public:
    FineDragSlider();
    FineDragSlider(SliderStyle style, TextEntryBoxPosition textBox);
    ~FineDragSlider() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    void noModifierSwapsDragMode();

    const std::unique_ptr<FineDrag> fine_;
};

// A new FineDragSlider as a plain juce::Slider, for a widely included header that must not include this file (the
// header-reach guard): declare this there and call it. Defined in FineDragSlider.cpp.
std::unique_ptr<juce::Slider> makeFineDragSlider();

} // namespace synth::ui
