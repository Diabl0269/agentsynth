// ClipSequencerLink -- the clip lanes' side of copying between a sequencer card and a clip: the Copy to sequencer menu,
// a clip dragged onto a card, and a card's Put in the song button dragged onto a track. The lane says what and where;
// the app makes the copy. Message thread only. docs/modules/drum-sequencer.md#put-in-the-song.
#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "UI/Layout/PatternDrag.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth::ui {

class TimelineClipLaneArea;

class ClipSequencerLink final : public PatternDropTarget {
public:
    /** One entry of the menu: a card on the canvas, or a new one of `newType` when `node` is 0. */
    struct Target {
        juce::uint32 node = 0;
        juce::String newType;
        juce::String name;
    };
    /** Where a clip can go; `whyNone` says why when `cards` is empty. */
    struct Targets {
        std::vector<Target> cards;
        juce::String whyNone;
    };

    explicit ClipSequencerLink(TimelineClipLaneArea& lane)
        : lane_(lane) {}

    // -- Set by the app; the menu and both drags are absent while unset. --------------------------------------------
    std::function<Targets(synth::ClipId)> targets;
    std::function<void(synth::ClipId, const Target&)> copyTo;
    /** A dragged clip is over this place on the screen (none: the drag ended). True over a sequencer card, which the
     *  app lights when the clip fits it. */
    std::function<bool(synth::ClipId, std::optional<juce::Point<int>> screen)> clipOver;
    /** The clip was let go over a sequencer card. */
    std::function<void(synth::ClipId, juce::Point<int> screen)> clipDropped;
    /** A sequencer's pattern was let go on a track (none: under the last one, for a new track) at `startBeat`. */
    std::function<void(juce::uint32 sequencer, std::optional<synth::TrackId>, double startBeat)> patternDroppedAt;

    /** Copy to sequencer, with the cards that fit under it; greyed with the reason in its text when there is none. */
    void addMenuItem(juce::PopupMenu& menu, synth::ClipId clip);

    /** The move drag's own hook: true while the pointer is over a sequencer card, where the clip is copied, not moved.
     */
    bool dragOver(synth::ClipId clip, juce::Point<int> screen);
    void dragEnded();

    /** The clip that was just made grows out of `button`, and an undo sends it back there. */
    void growFrom(synth::ClipId clip, juce::Component& button);
    /** Where the clip rests in the lane; empty when it is on no visible row. */
    juce::Rectangle<int> restingRect(synth::ClipId clip) const;

    void patternDragMove(std::optional<juce::Point<int>> at) override;
    void patternDropped(juce::uint32 sequencer, juce::Point<int> at) override;

private:
    TimelineClipLaneArea& lane_;
    bool overCard_ = false;
};

} // namespace synth::ui
