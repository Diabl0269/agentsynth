// AllEqsWindow.h -- the "All EQs" window (docs/layout/visualizers.md#the-all-eqs-window): a non-modal shell that stays
// while the EQ inside it changes. AllEqsHost owns the decisions; this is only the window.
#pragma once

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class EQWindow;

namespace synth::ui {

/** The window's content: one EQ's body, rebuilt for every EQ. It keeps the EQ's node alive for as long as the body, so
 *  a removal can never free the module under the curve. */
class AllEqsShell : public juce::Component {
public:
    AllEqsShell();
    ~AllEqsShell() override;

    /** Destroys the old body, then lets go of its node, then shows `body`, which edits `node`. */
    void setBody(std::unique_ptr<EQWindow> body, juce::AudioProcessorGraph::Node::Ptr node);
    EQWindow* getBody() const noexcept { return body_.get(); }
    juce::AudioProcessorGraph::Node* getNode() const noexcept { return node_.get(); }

    void resized() override;

    static constexpr int kWidth = 820;
    static constexpr int kHeight = 494;

private:
    juce::AudioProcessorGraph::Node::Ptr node_; // before body_, so it goes last
    std::unique_ptr<EQWindow> body_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsShell)
};

/** Deletes itself a turn after it closes, or is deleted by the host. The bounds are saved when it goes. */
class AllEqsWindow final : public juce::DialogWindow {
public:
    /** `settings` may be null (no remembered place); `centreOn` places a window with none. `onDesktop` false makes no
     *  native window (a test). */
    AllEqsWindow(juce::ApplicationProperties* settings, juce::Component& centreOn, bool onDesktop);
    ~AllEqsWindow() override;

    AllEqsShell& getShell() noexcept { return *shell_; }

    /** Hands a key nothing in the window used to the app. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    /** Fades out, then deletes itself. */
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
    AllEqsShell* shell_; // the content component, owned by the window
    bool closing_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AllEqsWindow)
};

} // namespace synth::ui
