#pragma once

// SnapshotPanels.h -- what a canvas knows about its cards' snapshot panels: which one is open (one at a time), what it
// covers, and the dot a cable leaves on a card's Snapshots button. The panels themselves belong to their cards
// (SnapshotsCard.h). Message thread only. See docs/modules/snapshots.md.
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class AppUndoManager;
class GraphEditor;
class ModuleComponent;
namespace graph_editor_types {
struct VisibleCable;
}

namespace synth {
class TimelineDoc;
}

namespace synth::ui {

class SnapshotsCard;

class SnapshotPanels {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    /** `canvas` holds the cards and the panels; it outlives this. */
    SnapshotPanels(GraphEditor& editor, juce::Component& canvas);
    ~SnapshotPanels();
    /** `editor`'s own; null while the editor is still being built. */
    static SnapshotPanels* of(GraphEditor& editor) noexcept;

    /** Takes every snapshot of a node away with the cables on its ring, as one undo step. */
    void removeSnapshots(NodeID node);
    /** From here on the lanes on the ring go in that step too. Both outlive this. */
    void removeLanesToo(TimelineDoc& doc, AppUndoManager& undo);

    /** `card`'s panel opened: any other one closes. */
    void opened(SnapshotsCard& card);
    void closed(SnapshotsCard& card);
    /** `card` is going away with its panel open, drawn as `picture` at `bounds` (canvas): a card built for the same
     *  node opens it again, and a removed module's panel shrinks away. */
    void cardGone(SnapshotsCard& card, juce::Image picture, juce::Rectangle<int> bounds, juce::Point<int> button,
                  bool hadFocus);
    /** After every canvas reconcile. */
    void cardsRebuilt();
    SnapshotsCard* openCard() const noexcept { return open_; }

    /** The open panel's shape lies over `screenPos`; `except` names a card whose own panel does not count. */
    bool covers(juce::Point<int> screenPos, const ModuleComponent* except = nullptr) const;
    /** Keeps what the canvas draws over its cards (cables in front, end dots, names) off the open panel. */
    void excludeFromClip(juce::Graphics& g) const;
    /** Draws the end of a cable parked on a Snapshots button; false for any other cable. */
    bool paintButtonDot(juce::Graphics& g, const graph_editor_types::VisibleCable& cable) const;
    /** A cable was let go at `screenPos`; `drives` when it comes from an audio or CV output. True when a Snapshots
     *  button or the open panel was there and dealt with it, refusal included, so no other drop rule runs. */
    bool offerDrop(ModuleComponent& source, int sourceJack, bool drives, juce::Point<int> screenPos);
    /** Esc or Cmd+W with the keys on the canvas: closes the open panel; false when none is open. */
    bool handleKey(const juce::KeyPress& key);
    /** The snapshots of the card showing `node`, or null. */
    SnapshotsCard* cardFor(NodeID node) const;

private:
    std::function<void(NodeID)> removeAll_; // removeLanesToo()

    void showGhost();

    static juce::String uuidOf(const SnapshotsCard& card);

    GraphEditor& editor_;
    juce::Component& canvas_;
    SnapshotsCard* open_ = nullptr;
    juce::String openUuid_; // kept while its card is rebuilt
    bool openHadFocus_ = false;
    juce::Image picture_;
    juce::Rectangle<int> pictureBounds_;
    juce::Point<int> pictureAnchor_; // where the button was: the picture shrinks into it
    std::unique_ptr<control_motion::ShrinkGhost> ghost_;
    std::unique_ptr<juce::VBlankAnimatorUpdater> ghostUpdater_;
    AnimationDriver ghostDriver_;
};

} // namespace synth::ui
