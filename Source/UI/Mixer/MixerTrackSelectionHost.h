// MixerTrackSelectionHost.h: what the mixer strips need from the timeline's track selection (one shared model, ids
// are TrackIds, UI/Timeline/TrackSelectionModel.h) and from the delete and move that act on it. MainComponent fills it;
// a panel with no host (tests, the bare panel) has no selection and its strips act one at a time.
#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/** A track switch that a press on one selected strip or row sets on all of them. */
enum class TrackSwitch { Mute, Solo, Arm };

struct MixerTrackSelectionHost {
    std::function<bool(synth::TrackId)> isSelected;
    /** A click or key on a strip's track: plain resets the selection to it, Cmd/Ctrl toggles, Shift extends.
     *  An invalid id drops the selection. */
    std::function<void(synth::TrackId, const juce::ModifierKeys&)> select;
    /** The delete key and the menu's Delete: the selected set when `track` is one of several, else `track`. The host
     *  asks first (the timeline's question and its "ask before deleting" setting) and deletes in one undo step. */
    std::function<void(synth::TrackId track, bool fromMenu)> deleteTracks;
    /** A keyboard move: each of `tracks` past the next track that way (TimelineDoc::stepTracks); one undo step. */
    std::function<void(const std::vector<synth::TrackId>& tracks, int direction)> moveTracks;
    /** Every selected track, in timeline order. */
    std::function<std::vector<synth::TrackId>()> selected;
    /** M, S or Arm on a selected strip: runs `actOnStrip` (the pressed strip's own toggle), then gives every other
     *  selected track the state that one ended in, all as one undo step. `fromKey` matters only with
     *  kTrackButtonsClickedOnlyKey on: a press then changes this strip alone, a key flips every selected track. */
    std::function<void(synth::TrackId, TrackSwitch, const std::function<void()>& actOnStrip, bool fromKey)>
        switchSelected;
    /** A short sentence for a key that had nothing to act on (the link key with fewer than two strips selected),
     *  shown on the surface the mixer sits with. */
    std::function<void(const juce::String&)> hint;
};

} // namespace synth::ui
