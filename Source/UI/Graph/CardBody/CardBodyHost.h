#pragma once

// CardBodyHost: what a card body asks of the component it is built on. The module card answers for itself
// (ModuleCardBodyHost); a macro's collapsed face is another host, whose controls belong to several member modules.
// Every per-control call carries the item's own node, so a host with many modules can route it; a module card ignores
// it. docs/layout/module-card-layout.md#rendering.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::ui {
class CardControlGestures;
}

namespace synth {

class CardBodyHost {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    virtual ~CardBodyHost() = default;

    /** The component every widget is a child of: parenting, repaint, size, snapshots, look-and-feel, coordinates. */
    virtual juce::Component& hostComponent() = 0;
    /** The host's own node (a module card's); invalid for a host that is no single module's. */
    virtual NodeID ownNode() const = 0;

    // ---- The host's layout and canvas ---------------------------------------------------------------
    /** Re-measures the host after the body's content changed. */
    virtual void updateLayout() = 0;
    /** The same with a Macros bank's height gliding; true when a glide began or runs. */
    virtual bool updateLayoutGliding() = 0;
    /** The host's size changed: the body's own widgets are placed again. */
    virtual void hostResized() = 0;
    /** The host's height changed: neighbours make room, or give it back. */
    virtual void moduleResized() = 0;
    /** The host's content moved something cables hang on (a tab switch, a More-row peek). */
    virtual void moduleContentChanged() = 0;
    /** Cable ends move with a content change. */
    virtual void glideCableEnds() = 0;
    /** Records the cable ends before the More row folds or unfolds. */
    virtual void beginCableEndGlide(bool unfolding) = 0;
    /** The jack names say a polarity: the host re-reads its port names. */
    virtual void syncPortAccessibility() = 0;
    /** The channel of a parked mod dot under `local` (host coordinates), if any. */
    virtual std::optional<int> parkedDotChannelAt(juce::Point<int> local) const = 0;
    /** True while a project is still revealing, which refuses edits. */
    virtual bool refusesEdit() const = 0;

    // ---- Per-control wiring: `node` is the item's own -----------------------------------------------
    /** Makes `control` hear the host's mouse (right click opens the control menu) and register it for MIDI Learn on
     *  `param`; `includeChildren` also hears its children. */
    virtual void bindLearnableControl(juce::Component& control, juce::RangedAudioParameter* param, NodeID node,
                                      bool includeChildren = false) = 0;
    /** A second MIDI Learn registration for a control that already hears the host (an XY pad's other axis). */
    virtual void registerLearnable(juce::Component& control, juce::RangedAudioParameter* param, NodeID node) = 0;
    /** Makes `control` hear the host's mouse only. */
    virtual void listenToMouse(juce::Component& control, NodeID node, bool includeChildren) = 0;
    /** The modulation-amount gesture on a knob or fader. */
    virtual void wireKnobGestures(juce::Slider& control, ui::CardControlGestures& gestures,
                                  juce::RangedAudioParameter* param, NodeID node) = 0;
    /** The host's records of a built control (Automate, value reflection, modulation-target lookup). */
    virtual void addSlider(juce::Slider& slider, juce::RangedAudioParameter& param, juce::Label& caption,
                           NodeID node) = 0;
    virtual void addCombo(juce::ComboBox& combo, juce::RangedAudioParameter& param, juce::Label& caption,
                          NodeID node) = 0;
    /** A control with a caption but no parameter binding of its own (the sequencers' key field). */
    virtual void addComboCaption(juce::Label& caption, NodeID node) = 0;
    virtual void addToggle(juce::ToggleButton& toggle, NodeID node) = 0;
    /** A click on the Poly pill of `node`: the module's whole voice graph switches as one undo step. */
    virtual void polyPillClicked(NodeID node, bool poly) = 0;
    /** A click on a Macros controller's polarity chip (one undo step). */
    virtual void toggleMacroPolarity(NodeID node, int macroIndex) = 0;
};

} // namespace synth
