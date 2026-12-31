// AllEqsWindow.h -- the "All EQs" window (docs/layout/visualizers.md#the-all-eqs-window): a non-modal shell that stays
// while the EQ inside it changes. AllEqsHost owns the decisions; this is only the window.
#pragma once

#include "AllEqsShell.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** Deletes itself a turn after it closes, or is deleted by the host. The bounds are saved when it goes. */
class AllEqsWindow final : public juce::DialogWindow {
public:
    /** `list` must outlive the window; `settings` may be null (no remembered place); `centreOn` places a window with
     *  none. `onDesktop` false makes no native window (a test). */
    AllEqsWindow(EqTrackListHost& list, juce::ApplicationProperties* settings, juce::Component& centreOn,
                 bool onDesktop);
    ~AllEqsWindow() override;

    AllEqsShell& getShell() noexcept { return *shell_; }

    /** Hands a key nothing in the window used to the app. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    /** Runs as a close by the user begins, before the fade; not when the host deletes the window. */
    std::function<void()> onClosing;

    /** Fades out, then deletes itself. With the keys in it, they go back to where they were when it was made. */
    void closeButtonPressed() override;
    bool isClosing() const;

    bool keyPressed(const juce::KeyPress& key) override;
    void lookAndFeelChanged() override;

    static constexpr const char* kTitle = "All EQs";
    static constexpr const char* kBoundsKey = "allEqsWindowBounds";

private:
    void finishClose();
    void placeOn(juce::Component& centreOn);

    juce::ApplicationProperties* settings_;
    juce::Component::SafePointer<juce::Component> returnFocus_;
    AllEqsShell* shell_; // the content component, owned by the window
    bool closing_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsWindow)
};

} // namespace synth::ui
