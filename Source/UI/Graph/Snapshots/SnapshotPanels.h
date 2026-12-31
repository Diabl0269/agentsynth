#pragma once

// SnapshotPanels.h -- what a canvas knows about its cards' snapshot panels: which one is open (one at a time), what it
// covers, and the dot a cable leaves on a card's Snapshots button. The panels themselves belong to their cards
// (SnapshotsCard.h). Message thread only. See docs/modules/snapshots.md.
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

class CableRetractAnimator;

namespace synth {
class TimelineDoc;
}

namespace synth::ui {

class SnapshotsCard;

/** The picture of a panel whose module was removed: it goes back into the button as a closing panel does. */
class LeavingSnapshotsPanel final : public juce::Component {
public:
    /** `picture` at `bounds`, shrinking into `button`; both in the parent's coordinates. */
    LeavingSnapshotsPanel(juce::Image picture, juce::Rectangle<int> bounds, juce::Point<int> button);

    static double durationMs();
    /** 0 is the panel as it stood, 1 is gone. */
    void setProgress(float t);
    void paint(juce::Graphics& g) override;

private:
    juce::Image picture_;
    juce::Point<int> button_;
};

class SnapshotPanels {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    /** `canvas` holds the cards and the panels; it outlives this. */
    SnapshotPanels(GraphEditor& editor, juce::Component& canvas);
    ~SnapshotPanels();
    /** `editor`'s own; null while the editor is still being built. */
    static SnapshotPanels* of(GraphEditor& editor) noexcept;
    /** What the cards ask `editor`'s engine: its graph, and whether the song plays. */
    static juce::AudioProcessorGraph& graphOf(GraphEditor& editor);
    static bool isPlaying(GraphEditor& editor);

    /** Takes every snapshot of a node (a macro's too) away with the cables on its ring, as one undo step. */
    void removeSnapshots(NodeID node);
    /** The first snapshot of a macro: the node that holds them, with the ring at `at` and the snapshot under it, as one
     *  undo step. */
    void addToMacro(const juce::String& macroId, juce::Point<float> at);
    /** From here on the lanes on the ring go in that step too. Both outlive this. */
    void removeLanesToo(TimelineDoc& doc, AppUndoManager& undo);

    /** `card`'s panel opened: any other one closes. */
    void opened(SnapshotsCard& card);
    void closed(SnapshotsCard& card);
    /** `card` is going away with its panel open, drawn as `picture` at `bounds` (canvas): a card built for the same
     *  node opens it again, and a removed module's panel shrinks away. */
    void cardGone(SnapshotsCard& card, juce::Image picture, juce::Rectangle<int> bounds, juce::Point<int> button,
                  bool hadFocus);
    /** A panel closed because its card is hidden: `picture` of it at `bounds` (canvas) shrinks away. */
    void leave(juce::Image picture, juce::Rectangle<int> bounds, juce::Point<int> button);
    /** The macro of a card that went with its panel open is gone: nothing is left to open it again. */
    void macroGone(const juce::String& macroId);
    /** After every canvas reconcile. */
    void cardsRebuilt();
    SnapshotsCard* openCard() const noexcept { return open_; }

    /** The open panel's shape lies over `screenPos`; `except` names a card whose own panel does not count. */
    bool covers(juce::Point<int> screenPos, const ModuleComponent* except = nullptr) const;
    /** Keeps what the canvas draws over its cards (cables in front, end dots, names) off the open panel. */
    void excludeFromClip(juce::Graphics& g) const;
    /** Draws the end of a cable parked on a Snapshots button, on its way there while the cable grows back; false for
     * any other cable. */
    bool paintButtonDot(juce::Graphics& g, const graph_editor_types::VisibleCable& cable,
                        const CableRetractAnimator& motion) const;
    /** The same dots of cables just removed, riding their wires' ends back to the source. */
    void paintLeavingButtonDots(juce::Graphics& g, const CableRetractAnimator& motion) const;
    /** A cable was let go at `screenPos`; `drives` when it comes from an audio or CV output. True when a Snapshots
     *  button or the open panel was there and dealt with it, refusal included, so no other drop rule runs. */
    bool offerDrop(ModuleComponent& source, int sourceJack, bool drives, juce::Point<int> screenPos);
    /** The macro whose folded card's Snapshots button, or open panel, a cable from an audio or CV output would land on;
     *  it lights there, and every other macro's goes out. True when there is one. */
    bool dragOverMacro(juce::Point<int> screenPos, bool drives);
    /** True when a drop there is a folded macro card's Snapshots button's. */
    bool overMacroButton(juce::Point<int> screenPos) const;
    /** Esc or Cmd+W with the keys on the canvas: closes the open panel; false when none is open. */
    bool handleKey(const juce::KeyPress& key);
    /** The snapshots of the card showing `node`, a folded macro's for the node that holds them, or null. */
    SnapshotsCard* cardFor(NodeID node) const;

private:
    TimelineDoc* lanes_ = nullptr; // removeLanesToo(), both
    AppUndoManager* lanesUndo_ = nullptr;

    void showLeaving();
    void removeFromMacro(const juce::String& macroId);
    /** The macro whose snapshots `node` holds, or empty. */
    juce::String macroOf(NodeID node) const;
    /** The snapshots whose button is at `screenPos` on the top card there, `except` aside; null elsewhere. */
    SnapshotsCard* buttonAt(juce::Point<int> screenPos, const ModuleComponent* except) const;

    static juce::String uuidOf(const SnapshotsCard& card);

    GraphEditor& editor_;
    juce::Component& canvas_;
    SnapshotsCard* open_ = nullptr;
    juce::String openUuid_; // kept while its card is rebuilt
    bool openHadFocus_ = false;
    juce::Image picture_;
    juce::Rectangle<int> pictureBounds_;
    juce::Point<int> pictureAnchor_; // where the button was: the picture shrinks into it
    std::unique_ptr<LeavingSnapshotsPanel> leaving_;
    std::unique_ptr<juce::VBlankAnimatorUpdater> leavingUpdater_;
    AnimationDriver leavingDriver_;
};

} // namespace synth::ui
