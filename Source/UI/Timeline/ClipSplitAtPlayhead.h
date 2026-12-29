#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <vector>

class AppUndoManager;

namespace synth {
struct SongTempo;
}

namespace synth::ui {

class TrackFreezeUi;

// "Split at playhead" (the rebindable action timelineSplitAtPlayhead, also in the clip menu and the command
// palette): the same TimelineDoc cut as the Split tool, at the playhead's exact beat (no snap), for the selected clips
// or, when nothing is selected, for every clip the playhead is inside. Pure of components so the key, the menu and
// the palette share it. See docs/timeline/clips.md#split-at-playhead.
namespace splitatplayhead {

enum class Outcome {
    Cut,               // at least one clip was cut; one undo step
    NothingAtPlayhead, // no candidate clip has the playhead strictly inside it
    FrozenTrack        // a candidate sits on a frozen track: nothing was cut
};

struct Result {
    Outcome outcome = Outcome::NothingAtPlayhead;
    int clipsCut = 0;
};

/** The clips a split at `beat` would cut: those of `selected` (every clip when it is empty) that have `beat`
 *  strictly inside them. */
std::vector<synth::ClipId> targetsAt(const synth::TimelineDoc& doc, const std::vector<synth::ClipId>& selected,
                                     double beat);

/** Cuts every target of targetsAt() at `beat` as one undo step (`undo` may be null: cut without history). A right
 *  half of an audio clip keeps playing the audio that was under it (`song` is the song's tempo). A frozen
 *  track's clip refuses the whole split through `freeze`. */
Result splitAt(synth::TimelineDoc& doc, const std::vector<synth::ClipId>& selected, double beat,
               const synth::SongTempo& song, AppUndoManager* undo, TrackFreezeUi* freeze);

/** The toast for a result that cut nothing, empty for Cut and FrozenTrack (the freeze refusal says its own). */
juce::String messageFor(const Result& result);

} // namespace splitatplayhead
} // namespace synth::ui
