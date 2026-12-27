#pragma once

// Lies over a faded-back panel while something on the canvas is being picked and hands the pointer on to the pick
// layer in the main window: the panel's window covers part of the canvas, and what is under it can be picked as well.
// The panel's own Pick button stays a button. docs/layout/cables.md#picking-on-the-canvas.

#include "UI/Graph/ModDot/ModDotCanvasPicker.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class PickThroughVeil final : public juce::Component {
public:
    PickThroughVeil(ModDotCanvasPicker& picker, juce::Component& button)
        : picker_(&picker)
        , button_(&button) {
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        setMouseCursor(juce::MouseCursor::CrosshairCursor);
        setAccessible(false);
    }

    bool hitTest(int x, int y) override {
        return button_ == nullptr || !getLocalArea(button_, button_->getLocalBounds()).contains(x, y);
    }
    void mouseMove(const juce::MouseEvent& e) override { hand(e, &ModDotCanvasPicker::mouseMove); }
    void mouseDown(const juce::MouseEvent& e) override {
        const auto screen = e.getScreenPosition();
        if (picker_ == nullptr)
            return;
        // The open list is part of the canvas too: a press on one of its rows chooses it.
        if (auto* list = picker_->choiceList())
            for (int i = 0; i < list->rowCount(); ++i)
                if (list->row(i).getScreenBounds().contains(screen)) {
                    list->row(i).onClick();
                    return;
                }
        hand(e, &ModDotCanvasPicker::mouseDown);
    }
    void mouseExit(const juce::MouseEvent& e) override {
        if (picker_ != nullptr)
            picker_->mouseExit(e.getEventRelativeTo(picker_));
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (picker_ != nullptr)
            picker_->mouseWheelMove(e.getEventRelativeTo(picker_), wheel);
    }

private:
    void hand(const juce::MouseEvent& e, void (ModDotCanvasPicker::*handler)(const juce::MouseEvent&)) {
        if (picker_ != nullptr && picker_->getScreenBounds().contains(e.getScreenPosition()))
            (picker_.getComponent()->*handler)(e.getEventRelativeTo(picker_));
    }

    juce::Component::SafePointer<ModDotCanvasPicker> picker_;
    juce::Component::SafePointer<juce::Component> button_;
};

} // namespace synth::ui
