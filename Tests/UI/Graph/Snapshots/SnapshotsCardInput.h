#pragma once

// SnapshotsCardInput.h -- a press, a drag and a click as the snapshot card rigs send them to a control.
#include "../../../TestWait.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <stdexcept>

namespace snapshot_test {

/** Clicks `button` and waits until it heard it: the click is a posted message, and on a loaded machine a window's first
 *  paint can hold it back. */
inline void clickAndWait(juce::Button& button) {
    struct Heard : juce::Button::Listener {
        bool yes = false;
        void buttonClicked(juce::Button*) override { yes = true; }
    } heard;
    const juce::Component::SafePointer<juce::Button> alive(&button); // a click may take its own button away
    button.addListener(&heard);
    button.triggerClick();
    const bool arrived = synth::test::waitUntil([&heard] { return heard.yes; }, 10000, 20);
    if (alive != nullptr)
        alive->removeListener(&heard);
    if (!arrived)
        throw std::runtime_error("clickAndWait(): the button never got the click");
}

/** Presses `target` at `from`, moves by `by` in eight steps, calls `whileHeld` and lets go. */
inline void pressAndDrag(juce::Component& target, juce::Point<float> from, juce::Point<float> by,
                         const std::function<void()>& whileHeld = {},
                         juce::ModifierKeys mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)) {
    const auto now = juce::Time::getCurrentTime();
    const auto event = [&](juce::Point<float> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &target, &target, now, from, now, 1, dragged);
    };
    target.mouseDown(event(from, false));
    const bool moves = !by.isOrigin();
    for (int step = 1; moves && step <= 8; ++step)
        target.mouseDrag(event(from + by * ((float)step / 8.0f), true));
    if (whileHeld)
        whileHeld();
    target.mouseUp(event(from + by, moves));
}

} // namespace snapshot_test
