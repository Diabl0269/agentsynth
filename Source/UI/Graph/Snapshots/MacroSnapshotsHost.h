#pragma once

// MacroSnapshotsHost.h -- a folded macro's card as the host of its Snapshots button and panel. The macro has no node
// for its snapshots until the first one is saved: until then the panel is bound to an empty map of its own. Message
// thread only. See docs/modules/snapshots.md#on-a-macros-card.
#include "SnapshotsHost.h"

class MacroCardComponent;
class MacroSnapshotsModule;

namespace synth::ui {

class ModDotButton;
class SnapshotsCard;

class MacroSnapshotsHost final : public SnapshotsHost {
public:
    /** `card` outlives this. */
    MacroSnapshotsHost(MacroCardComponent& card, GraphEditor& editor, juce::String macroId);
    ~MacroSnapshotsHost() override;
    /** The card this hosts, once it is made. */
    void attach(SnapshotsCard& snapshots) noexcept { snapshots_ = &snapshots; }

    /** The snapshots of a macro's card, or null while it has none. */
    static SnapshotsCard* snapshotsOfMacro(GraphEditor& editor, const juce::String& macroId);
    /** The snapshots of `component` when it is a macro's card, else null. */
    static SnapshotsCard* snapshotsOn(juce::Component& component);

    /** The macros or their modules changed: what can be saved, and what the ring leaves alone, are asked again. */
    void macrosChanged() noexcept { stale_ = true; }

    // ---- the button's modulation dot ----
    /** The Tab stop on it, or null while no cable ends on the button. */
    ModDotButton* parkedDot() const noexcept { return dot_.get(); }
    /** True when the press at the event's place is the dot's; the rest of the press then goes to the two below. */
    bool pressDot(const juce::MouseEvent& e);
    /** False when no press on the dot is held. */
    bool dragDot(const juce::MouseEvent& e);
    bool releaseDot(const juce::MouseEvent& e);

    juce::Component& card() const override;
    GraphEditor& editor() const override { return editor_; }
    AppUndoManager* undo() const override;
    Map map() override;
    juce::String title() const override;
    juce::String key() const override { return keyFor(macroId_); }
    static juce::String keyFor(const juce::String& macroId) { return "macro:" + macroId; }

    std::vector<SnapshotKnobDisplay::Control> controls() const override;
    void relayOut() override;
    juce::Point<float> glideOffset() const override;
    void focus(juce::Component* target) override;

    bool canSave() const override;
    const char* saveTip() const override;
    const char* cannotSaveTip() const override;
    LeftOut leftOut() const override;
    bool addFirst(juce::Point<float> at) override;
    void removeAll() override;

    void wireKnob(juce::Slider& knob, CardControlGestures& gestures, juce::RangedAudioParameter* param) override;
    void showParamMenu(juce::RangedAudioParameter* param, std::optional<juce::Rectangle<int>> screenArea) override;
    void showMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenArea) override;
    bool openModMenu(const juce::KeyPress& key, juce::Component& focused) override;
    juce::String armedParamId() const override;
    double armedSinceMs() const override;

    void glideCableEnds() override;
    void syncParkedDots() override;

private:
    struct AmountDrag {
        NodeID attenuverter;
        int lastY = 0;
        std::shared_ptr<void> undo, hand;
    };
    void refresh() const;
    /** The face is being laid out by hand. */
    bool refusesEdit() const;
    NodeID nodeId() const { return current_.node; }
    int channelOf(const juce::RangedAudioParameter* param) const;
    NodeID firstAttenuverterOn(int channel) const;
    void amountGesture(int channel, const juce::MouseEvent& e, int phase);
    void openModMenuAt(int channel);

    MacroCardComponent& card_;
    GraphEditor& editor_;
    const juce::String macroId_;
    SnapshotsCard* snapshots_ = nullptr;
    std::shared_ptr<MacroSnapshotsModule> draft_; // the empty map of a macro with nothing saved
    Map current_;
    std::unique_ptr<ModDotButton> dot_;
    std::optional<int> dotPress_; // the channel whose depth a drag of the dot changes
    std::unique_ptr<AmountDrag> amount_;
    mutable bool stale_ = true;
    mutable bool canSave_ = false;
    mutable juce::StringArray stay_; // the modules the ring does not reach, by name
};

} // namespace synth::ui
