#pragma once

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

class AppUndoManager;

// MixerFader.h (docs/mixer/panel.md#what-the-mixer-shows): a dB-scale vertical fader bound to a
// ChannelStripModule/MasterModule's own `gain` AudioParameterFloat*, reused by both (their ranges
// are identical -- ChannelStripModule::kMinGainDb/kMaxGainDb).
//
// The slider's on-screen THUMB POSITION follows Cubase's own non-linear fader taper
// (MixerFaderTaper.h) while the bound PARAMETER stays exactly linear dB -- bind() installs a
// custom juce::NormalisableRange<double> whose convertTo0to1/convertFrom0to1 route through the
// taper. slider_ is a MixerFaderSlider (not a plain juce::Slider) for the Shift-fine-drag/wheel
// and Cmd-click/double-click-reset conventions -- see its own header comment for why those are
// reimplemented rather than layered on juce::Slider's own mouse handling
// (see docs/mixer/fader.md).
//
// Undo: a juce::AudioProcessorParameter::Listener on the bound param brackets ONE
// AppUndoManager gesture per drag -- the exact mechanism
// ModuleComponent::parameterGestureChanged already uses for every module's own knobs
// (Source/UI/Graph/ModuleComponent/ModuleComponentInteraction.cpp), just triggered from the
// mixer's own slider instead of a module card's. MixerFaderSlider has no direct access to
// the bound AudioParameterFloat, so bind() wires its onDragStart/onDragEnd (juce::Slider's own
// public std::function members) to param.beginChangeGesture()/endChangeGesture() directly, the
// same pattern nudge() below already uses for the keyboard path -- one bracket mechanism, however
// the gesture started.

namespace synth::ui {

class MixerFaderSlider;
class MixerValueField;

class MixerFader
    : public juce::Component
    , private juce::AudioProcessorParameter::Listener {
public:
    MixerFader();
    ~MixerFader() override;

    /** Binds to `param` (already added to a live processor). `graph`/`undoManager` must outlive
     *  every gesture made while bound. Call unbind() (or bind() again) before the param's owning
     *  node can be destroyed. */
    void bind(juce::AudioProcessorGraph& graph, AppUndoManager& undoManager, juce::AudioParameterFloat& param);
    /** Idempotent and null-safe -- a call with nothing bound (param_ already null) is a no-op, so
     *  destruction, a defensive rebind, and the pre-restore unbind hook can all call it freely
     *  without checking bind state first. */
    void unbind();

    /** Names what the next bind() drives, so a fader the restore built again travels from its old level
     * (RestoreGlideKey.h). */
    void setRestoreGlideKey(const juce::String& key) { restoreGlideKey_ = key; }

    bool isBoundForTest() const noexcept { return param_ != nullptr; }

    /** Nudges the bound param by `deltaDb` (clamped to the param's own range), as exactly
     *  ONE undo step -- begin/end the gesture around a single setValueNotifyingHost the same way a
     *  slider drag does, so parameterGestureChanged (already listening -- see the class comment)
     *  brackets it, not a second undo mechanism. A no-op (false) when nothing is bound, so the
     *  keyboard path stays inert after unbindFromGraph() the same way the click handlers already
     *  are (MixerColumnComponent::unbindFromGraph nulls onClick). */
    bool nudge(float deltaDb);

    /** The other linked strips' gain parameters, asked as each gesture starts (docs/mixer/channel-link.md). */
    std::function<std::vector<juce::AudioParameterFloat*>()> linkedPeers;

    /** Counts only unbind() calls that actually detached a live parameter (param_ was non-null at
     *  entry) -- a defensive no-op unbind() on an already-unbound fader never bumps this. Lets a
     *  test prove the pre-restore hook (MixerPanelComponent::unbindAllColumns(), reached via
     *  GraphEditor::onBeforeDetachAllModuleComponents) actually ran and did real work, not just
     *  that nothing crashed. */
    static int getLiveUnbindCallCountForTest() noexcept { return liveUnbindCallCountForTest_; }

    /** The level field above the slider (e.g. "-3.5"), a test seam for its text and bounds. */
    /** The slider's area of a fader component's `fader` bounds: everything under the readout line. */
    static juce::Rectangle<int> sliderBoundsFor(juce::Rectangle<int> fader);

    MixerValueField& getLevelFieldForTest() noexcept;
    /** Gives the level field its test-mode component id. */
    void setLevelFieldId(const juce::String& id);

    juce::Slider& getSlider() const noexcept;

    /** "<channel name> fader" (e.g. "Lead 1 fader") -- the accessible name VoiceOver reads
     *  ahead of the slider's own value text below. */
    void setChannelName(const juce::String& name);
    /** The nudge keys the tooltip names ("Shift + Up / Shift + Down"). */
    void setNudgeShortcutText(const juce::String& keys);
    /** The MIDI assignment the fader is mapped to ("" = none): the tooltip then ends with a "MIDI: <label>" line. */
    void setMidiMappingLabel(const juce::String& label);

    /** Moves REAL accessibility focus (not keyboard focus) to the fader slider's
     *  handler when the column it belongs to becomes the panel's keyboard-walked focus. Safe to
     *  call unconditionally -- getAccessibilityHandler() returns null with no native peer yet
     *  (headless CI, or before the window is shown), the exact case slider_.getAccessibilityHandler()
     *  guards below. AccessibilityHandler::grabFocus() only calls Component::grabKeyboardFocus()
     *  when the component itself wants keyboard focus, which the slider deliberately doesn't
     *  (setWantsKeyboardFocus(false) above, the keyboard-focus trap) -- so this moves VoiceOver's cursor
     *  without stealing the panel's own real OS keyboard focus (MixerPanelComponent is the single
     *  focusable leaf). */
    void grabAccessibilityFocus();

    void resized() override;

private:
    /** Shift+Up / Shift+Down as the platform prints them: the tooltip text before a panel names the bound keys. */
    static juce::String defaultNudgeShortcutText();
    void showLevel(float db);
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void beginLinkedGesture();
    void endLinkedGesture();
    void followPeers(float deltaDb);

    std::unique_ptr<MixerFaderSlider> slider_;
    juce::String restoreGlideKey_;
    juce::String nudgeShortcutText_ = defaultNudgeShortcutText();
    juce::String midiMappingLabel_;
    void refreshTooltip();
    std::unique_ptr<MixerValueField> levelField_;
    std::unique_ptr<juce::SliderParameterAttachment> attachment_;

    juce::AudioProcessorGraph* graph_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    juce::AudioParameterFloat* param_ = nullptr;
    bool gestureActive_ = false;
    std::shared_ptr<void> undoGesture_; // open while gestureActive_

    struct LinkedPeer {
        juce::AudioParameterFloat* param = nullptr;
        float startDb = 0.0f;
    };
    std::vector<LinkedPeer> peers_;
    float gestureStartDb_ = 0.0f;
    std::optional<float> nudgeDeltaDb_;
    /** Above zero while a peer is being moved: a peer's own fader then makes no undo bracket (the leader's covers it).
     */
    static int followDepth_;

    static int liveUnbindCallCountForTest_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerFader)
};

} // namespace synth::ui
