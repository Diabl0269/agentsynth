#pragma once

// SnapshotsHost.h -- what SnapshotsCard needs from the card it sits on, so one button and one panel serve a module card
// and a folded macro alike. Message thread only. See docs/modules/snapshots.md#on-the-card.
#include "SnapshotKnobDisplay.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

class AppUndoManager;
class GraphEditor;
class ModuleBase;
class ModuleComponent;

namespace synth {
class ModuleSnapshots;
}

namespace synth::ui {

class CardControlGestures;

class SnapshotsHost {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    /** The map the card shows now. */
    struct Map {
        NodeID node; // invalid for a macro with nothing saved
        ModuleBase* module = nullptr;
        ModuleSnapshots* snapshots = nullptr;
        /** Holds the module while the panel is bound to it; null when its card always goes first. */
        std::shared_ptr<void> keepAlive;
    };
    /** Texts for what the panel cannot reach. */
    struct LeftOut {
        juce::String line, tooltip; // both empty when the ring moves everything
        bool operator==(const LeftOut& other) const { return line == other.line && tooltip == other.tooltip; }
        bool operator!=(const LeftOut& other) const { return !(*this == other); }
    };

    virtual ~SnapshotsHost() = default;

    virtual juce::Component& card() const = 0;
    virtual GraphEditor& editor() const = 0;
    virtual AppUndoManager* undo() const = 0;
    virtual Map map() = 0;
    virtual juce::String title() const = 0;
    /** The same for a card rebuilt after an undo or a load. */
    virtual juce::String key() const = 0;
    /** Null for a macro. */
    virtual ModuleComponent* moduleCard() const { return nullptr; }

    /** The card's own controls a snapshot may drive. */
    virtual std::vector<SnapshotKnobDisplay::Control> controls() const = 0;
    /** A control with nothing between two choices changed: the card's layout may depend on it. */
    virtual void relayOut() {}
    /** Where the card is drawn against its place while it glides. */
    virtual juce::Point<float> glideOffset() const = 0;
    /** Moves the keys to `target`; to the card itself when null. */
    virtual void focus(juce::Component* target) = 0;

    // ---- saving ----
    virtual bool canSave() const = 0;
    virtual const char* saveTip() const = 0;
    virtual const char* cannotSaveTip() const = 0;
    virtual LeftOut leftOut() const = 0;
    /** The first snapshot, with the ring on it, where the map does not exist yet; false when it does, and the panel
     *  adds the snapshot itself. */
    virtual bool addFirst(juce::Point<float> /*at*/) { return false; }
    /** Every snapshot goes, with the cables and lanes on the ring: one undo step. */
    virtual void removeAll() = 0;

    // ---- the ring's knobs ----
    virtual void wireKnob(juce::Slider& knob, CardControlGestures& gestures, juce::RangedAudioParameter* param) = 0;
    virtual void showParamMenu(juce::RangedAudioParameter* param, std::optional<juce::Rectangle<int>> screenArea) = 0;
    virtual void showMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenArea) = 0;
    virtual bool openModMenu(const juce::KeyPress& key, juce::Component& focused) = 0;
    virtual juce::String armedParamId() const = 0;
    virtual double armedSinceMs() const = 0;

    // ---- the ring's cables ----
    virtual void glideCableEnds() = 0;
    /** The Tab stop on the button's modulation dot. */
    virtual void syncParkedDots() = 0;
};

} // namespace synth::ui
