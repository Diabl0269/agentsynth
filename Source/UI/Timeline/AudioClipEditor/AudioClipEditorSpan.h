#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <vector>

// The stretch of one track the audio clip editor shows: the clip it was opened on. Every clip piece lying inside it is
// shown, so a cut leaves both halves on screen; docs/timeline/clips.md "The audio clip editor". Pure of components.
namespace synth::ui {

struct AudioClipSpan {
    synth::TrackId track;
    double start = 0.0;
    double end = 0.0;
    double length() const noexcept { return end - start; }
    bool operator==(const AudioClipSpan& o) const noexcept {
        return track.value == o.track.value && start == o.start && end == o.end;
    }
};

namespace audiospan {

/** The span `clip` (on `track`) covers. */
AudioClipSpan of(synth::TrackId track, const synth::Clip& clip) noexcept;
/** Whether `clip` lies wholly inside `span` (on whatever track the caller took it from). */
bool holds(const AudioClipSpan& span, const synth::Clip& clip) noexcept;
/** The audio clips of the span's track that lie wholly inside it, by start beat. */
std::vector<synth::ClipId> piecesIn(const synth::TimelineDoc& doc, const AudioClipSpan& span);

struct Followed {
    AudioClipSpan span;
    synth::ClipId current; // invalid: nothing is left to show
};
/** The span and current piece after a document change. A current piece that moved or grew out of the span takes the
 *  span with it; one that is gone hands over to the piece now under `currentStart`, else the nearest. */
Followed follow(const synth::TimelineDoc& doc, AudioClipSpan span, synth::ClipId current, double currentStart);

/** Why gluing `right` onto `left` would change what plays (gluing keeps only `left`'s settings), as the message to
 *  show; empty when the two play exactly as one clip. */
juce::String glueRefusal(const synth::TimelineDoc& doc, synth::ClipId left, synth::ClipId right,
                         double songSecondsPerBeat);

} // namespace audiospan
} // namespace synth::ui
