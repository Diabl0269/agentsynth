// DoubleClickSequence.h -- a double-click as JUCE delivers it: press, release, press again (click count 2), release,
// and only then mouseDoubleClick. A point editor adds on the second press, so a test that calls mouseDoubleClick alone
// checks something no user can do.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui::test {

inline juce::MouseEvent clickCountEvent(juce::Component& target, juce::Point<float> p, juce::Point<float> anchor,
                                        int clicks, bool dragged, int extraMods = 0) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | extraMods), 0.0f, 0.0f, 0.0f,
                            0.0f, 0.0f, &target, &target, juce::Time::getCurrentTime(), anchor,
                            juce::Time::getCurrentTime(), clicks, dragged);
}

/** `clicks` quick clicks on one spot: 2 is a double-click, 3 a triple (JUCE sends mouseDoubleClick again for it).
 *  Stops when a click destroys the target. */
inline void sendClicks(juce::Component& target, juce::Point<float> p, int clicks, int extraMods = 0) {
    const juce::Component::SafePointer<juce::Component> alive(&target);
    for (int n = 1; n <= clicks && alive != nullptr; ++n) {
        const auto e = clickCountEvent(target, p, p, n, false, extraMods);
        target.mouseDown(e);
        if (alive != nullptr)
            target.mouseUp(e);
        if (n >= 2 && alive != nullptr)
            target.mouseDoubleClick(e);
    }
}

inline void sendDoubleClick(juce::Component& target, juce::Point<float> p, int extraMods = 0) {
    sendClicks(target, p, 2, extraMods);
}

} // namespace synth::ui::test
