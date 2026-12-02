#pragma once

#include "UI/Layout/FadeVisibility.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// What a new chat shows instead of a blank list: the Synthy mark at 128 px in a soft accent halo, a greeting, and three
// starters (each with the step icon of what it makes). Pressing a starter hands its text to the chat, which puts it in
// the input box and sends nothing. Gone as soon as the chat holds a message.
class ChatEmptyState : public juce::Component {
public:
    static constexpr int kMascotSize = 128;
    static constexpr int kStarters = 3;
    static constexpr int kStarterHeight = 34;
    static constexpr int kStarterGap = 6;

    ChatEmptyState();
    ~ChatEmptyState() override;

    /** Run with the starter's text when one is pressed (click, Return or Space). */
    std::function<void(const juce::String& text)> onStarter;

    void paint(juce::Graphics& g) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    juce::String greetingText() const { return "Hey, I'm Synthy"; }
    juce::Button& starterForTesting(int i);
    juce::Rectangle<int> mascotBoundsForTesting() const { return mascot_; }
    float haloStrengthForTesting() const;

private:
    class Starter;
    int mascotSizeFor(int height) const;

    std::array<std::unique_ptr<Starter>, kStarters> starters_;
    juce::Rectangle<int> mascot_, greetingArea_, bodyArea_;
};

} // namespace synth
