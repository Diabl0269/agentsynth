#pragma once

#include "UI/Layout/DetachablePanelHost/DockBackSlot.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// ControllerSurfaceToolbar.h (docs/control/midi-remote-ui.md#the-controllers-panel): the
// row above the surface grid: [Detect] [Assign...] [Templates] [...], plus the Detect hint row while
// Detect is on. Knows nothing about profiles -- MidiRemotePanelComponent supplies the menus' contents.
// [Assign...] starts the panel-side assign flow for the selected control.
namespace synth::ui {

class DetectTypeRow;

class ControllerSurfaceToolbar : public juce::Component {
public:
    ControllerSurfaceToolbar();
    ~ControllerSurfaceToolbar() override;

    /** Templates/Detect/... need a controller to act on. */
    void setProfileSelected(bool selected);
    /** False hides Detect, Assign... and Templates (a protocol surface has nothing to learn); ... stays. */
    void setLearnShown(bool shown);
    /** Assign... needs a selected control. */
    void setControlSelected(bool selected);
    /** Reflects Detect's state (button toggle + hint row) without firing onDetectToggled. */
    void setDetectOn(bool on);
    bool isDetectOn() const noexcept { return detectOn_; }
    /** Detect's type chooser and hint, in the hint row. Every session starts on Auto. */
    DetectTypeRow& getTypeRow() { return *typeRow_; }

    /** The "Dock back" button at the right end of the button row (see DockBackSlot); nullptr takes it away. */
    void setDockBackButton(juce::Button* button) {
        DockBackSlot::adopt(*this, dockBack_, button);
        resized();
    }
    /** The right-aligned undo cue on the button row; empty hides it. */
    void setUndoHint(const juce::String& text);
    juce::String getUndoHint() const { return undoFade_.isShown() ? undoHintLabel_.getText() : juce::String(); }

    /** The selected controller's
     *  handshake port-mismatch warning (MidiLearnController::getHandshakeIssueForProfile), shown as
     *  its own full-width row below the button row; empty hides it. Same idempotent contract as
     *  setUndoHint, except (unlike the undo cue) this row changes getPreferredHeight() -- the caller
     *  must re-layout afterwards, same as setDetectOn() (see
     * docs/control/midi-remote-device-handshake.md#device-handshake). */
    void setPortHint(const juce::String& text);
    juce::String getPortHint() const { return portFade_.isShown() ? portHintLabel_.getText() : juce::String(); }
    /** Shows the "Switch port" button at the end of the port-hint row (the fix is one click away: the right
     *  port is plugged in); hidden when the row has no fix to offer. */
    void setPortFixAvailable(bool available);
    bool isPortFixAvailable() const { return portFixAvailable_; }
    std::function<void()> onPortFixRequested;

    /** Height this toolbar wants right now: each hint row adds its height times its fade's progress, so the
     *  rows below slide while a hint fades in or out. */
    int getPreferredHeight() const noexcept;

    /** Fired on each frame of a hint row's fade, when getPreferredHeight() has changed: the owner lays out again. */
    std::function<void()> onPreferredHeightChanged;
    std::function<void(bool on)> onDetectToggled;
    /** The anchor is the button the popup menu should hang from. */
    std::function<void(juce::Component& anchor)> onAssignRequested;
    std::function<void(juce::Component& anchor)> onTemplatesRequested;
    std::function<void(juce::Component& anchor)> onMoreRequested;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void lookAndFeelChanged() override;

    static constexpr int kRowHeight = 30;
    static constexpr int kHintHeight = 34;
    static constexpr int kPortFixWidth = 96;

private:
    void relayoutForHintFade();
    void applyWarningColour();
    bool detectOn_ = false;
    juce::Button* dockBack_ = nullptr; // borrowed; a child while set
    juce::TextButton detectButton_;
    juce::TextButton assignButton_;
    juce::TextButton templatesButton_;
    juce::TextButton moreButton_;
    std::unique_ptr<DetectTypeRow> typeRow_; // held by pointer: this header is widely included
    juce::Label undoHintLabel_;
    juce::Label portHintLabel_;
    juce::TextButton portFixButton_;
    bool portFixAvailable_ = false;
    // The hint rows fade (FadeVisibility, docs/layout/animation.md#fading-things-in-and-out); the two full-width
    // rows also tween their height with the fade.
    FadeVisibility detectHintFade_;
    FadeVisibility undoFade_{&undoHintLabel_};
    FadeVisibility portFade_{&portHintLabel_};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControllerSurfaceToolbar)
};

} // namespace synth::ui
