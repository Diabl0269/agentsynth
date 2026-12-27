// FineDragSlider.cpp -- the slider's Shift drag, and the factory for headers that cannot include FineDragSlider.h.
#include "UI/Controls/FineDrag/FineDragSlider.h"

#include "UI/Controls/FineDrag/FineDrag.h"

namespace synth::ui {

FineDragSlider::FineDragSlider()
    : fine_(std::make_unique<FineDrag>()) {
    noModifierSwapsDragMode();
}

FineDragSlider::FineDragSlider(SliderStyle style, TextEntryBoxPosition textBox)
    : RestoreGlidingSlider(style, textBox)
    , fine_(std::make_unique<FineDrag>()) {
    noModifierSwapsDragMode();
}

FineDragSlider::~FineDragSlider() = default;

void FineDragSlider::mouseDown(const juce::MouseEvent& e) {
    landGlide();
    fine_->begin(e.position);
    // A linear slider jumps its value to the press by default; a Shift press is a fine drag, so it grabs the
    // value where it is and only travels from there.
    const bool snaps = getSliderSnapsToMousePosition();
    if (e.mods.isShiftDown() && snaps)
        setSliderSnapsToMousePosition(false);
    juce::Slider::mouseDown(e);
    if (snaps)
        setSliderSnapsToMousePosition(true);
}

void FineDragSlider::mouseDrag(const juce::MouseEvent& e) { juce::Slider::mouseDrag(fine_->scaled(e)); }

// juce::Slider swaps to a velocity-based (slow) drag while Cmd, Ctrl or Alt is held. Shift is the only fine-drag
// key, so turn that off: sensitivity 1, threshold 1, offset 0, and keyOverridesVelocity false.
void FineDragSlider::noModifierSwapsDragMode() { setVelocityModeParameters(1.0, 1, 0.0, false); }

std::unique_ptr<juce::Slider> makeFineDragSlider() { return std::make_unique<FineDragSlider>(); }

} // namespace synth::ui
