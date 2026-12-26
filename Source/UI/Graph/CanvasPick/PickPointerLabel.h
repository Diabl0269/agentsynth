#pragma once

// The small label beside the pointer while something on the canvas is being picked or a cable is over a card: it names
// what a press or a release there would do ("Connect Noise to Audio"). It takes no presses.
// docs/layout/cables.md#picking-on-the-canvas.

#include "UI/Layout/FadeAmount.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class PickPointerLabel final : public juce::Component {
public:
    PickPointerLabel();

    /** Shows `text` beside the pointer at `at` (the parent's space), kept inside the parent. Empty text hides it. */
    void showAt(const juce::String& text, juce::Point<int> at);
    void hide();
    /** What it says now; empty once it is going away. */
    juce::String text() const { return fade_.isShown() ? text_ : juce::String(); }

    void paint(juce::Graphics& g) override;

private:
    juce::Font font() const;

    juce::String text_;
    FadeAmount fade_{*this};
};

} // namespace synth::ui
