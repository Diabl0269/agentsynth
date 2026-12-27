#pragma once

#include "Timeline/ClipSourceTime.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <optional>
#include <vector>

// The stretch of one track the audio clip editor shows: the clip it was opened on. Every piece cut from that clip is
// shown, so a cut leaves both halves on screen; a separate clip lying over it is not one of them.
// docs/timeline/clips.md "The audio clip editor". Pure of components.
namespace synth::ui {

struct AudioClipSpan {
    synth::TrackId track;
    double start = 0.0;
    double end = 0.0;
    /** Separate clips of the track that lie inside the span: not pieces, and no edit here touches them. */
    std::vector<synth::ClipId> outsiders = {};
    /** The take lane of `track` the clip sits on; invalid for the track's own clips. */
    synth::TakeLaneId lane = {};

    synth::ClipRow row() const noexcept { return {track, lane}; }

    double length() const noexcept { return end - start; }
    bool operator==(const AudioClipSpan& o) const noexcept {
        return row() == o.row() && start == o.start && end == o.end;
    }
};

namespace audiospan {

/** The span `clip` (in `row`) covers. */
AudioClipSpan of(synth::ClipRow row, const synth::Clip& clip) noexcept;
/** Whether `clip` lies wholly inside `span` (on whatever track the caller took it from). */
bool holds(const AudioClipSpan& span, const synth::Clip& clip) noexcept;
/** The span of the clip being opened, with every other clip then inside it marked as an outsider. */
AudioClipSpan opened(const synth::TimelineDoc& doc, synth::ClipRow row, const synth::Clip& clip);
/** The clip `id` as `track` holds it, its take lanes included, or null. */
const synth::Clip* clipIn(const synth::Track& track, synth::ClipId id) noexcept;
/** The audio clips of the span's row that lie wholly inside it and are not outsiders, by start beat. */
std::vector<synth::ClipId> piecesIn(const synth::TimelineDoc& doc, const AudioClipSpan& span);

struct Followed {
    AudioClipSpan span;
    synth::ClipId current; // invalid: nothing is left to show
};
/** The span and current piece after a document change. A current piece that moved or grew out of the span takes the
 *  span with it; one that is gone hands over to the piece now under `currentStart`, else the nearest. A clip not in
 *  `known` (the pieces before the change) that lies over one that is can only be a separate clip, as cuts never
 *  overlap: an undo brought it back. */
Followed follow(const synth::TimelineDoc& doc, AudioClipSpan span, synth::ClipId current, double currentStart,
                const std::vector<synth::ClipId>& known);

struct PartContents {
    bool audio = false;        // some piece reaches into the part
    bool audioOutside = false; // some piece, or some of one, lies outside it
    bool cutsAPiece = false;   // an edge of the part falls inside a piece
};
/** What the part [part.start, part.end) of `span` holds; an edge on a piece's own edge cuts nothing. */
PartContents contentsOf(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part);
/** Whether the track has room for the clips the cuts at the part's edges would add (TimelineDoc::kMaxClipsPerTrack).
 */
bool hasRoomToCut(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part);
/** Splits the span's pieces at the part's edges, leaving every other clip of the track alone, and returns the pieces
 *  then inside the part by start beat; none at all when a cut failed, so nothing is taken for inside that is not.
 *  Call it inside one undo step. */
std::optional<std::vector<synth::ClipId>> cutAtEdges(synth::TimelineDoc& doc, const AudioClipSpan& span,
                                                     const AudioClipSpan& part, const synth::SongTempo& song);

/** The pieces `cutAtEdges` would leave inside the part, in its order, each as the clip it would then be (where it
 *  starts, how long, where in its audio), without cutting anything. */
std::vector<synth::Clip> partsOf(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part,
                                 const synth::SongTempo& song);

/** Why gluing `right` onto `left` would change what plays (gluing keeps only `left`'s settings), as the message to
 *  show; empty when the two play exactly as one clip. */
juce::String glueRefusal(const synth::TimelineDoc& doc, synth::ClipId left, synth::ClipId right,
                         const synth::SongTempo& song);

} // namespace audiospan
} // namespace synth::ui
