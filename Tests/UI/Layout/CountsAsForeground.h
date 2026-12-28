#pragma once
// JUCE closes a popup menu by itself, and shows no hover tip, while the process is not the foreground one.
// A CI test process (Windows runner, headless Linux) never is. A hidden automation process counts as foreground,
// so holding one of these lets the real menu and tip paths run on every platform.
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::test {

struct CountsAsForeground {
    CountsAsForeground() {
        juce::ComponentPeer::hideWindowsForAutomation = true;
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true; // as the automation launch: a hover finds its window
    }
    ~CountsAsForeground() {
        juce::ComponentPeer::hideWindowsForAutomation = previous;
        juce::ComponentPeer::ignoreWindowOrderForHitTests = previousOrder;
    }
    CountsAsForeground(const CountsAsForeground&) = delete;
    CountsAsForeground& operator=(const CountsAsForeground&) = delete;

private:
    const bool previous = juce::ComponentPeer::hideWindowsForAutomation;
    const bool previousOrder = juce::ComponentPeer::ignoreWindowOrderForHitTests;
};

} // namespace synth::test
