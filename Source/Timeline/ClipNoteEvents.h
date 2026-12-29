// Turns one clip's notes into the events that play. The timeline snapshot and the Drum Sequencer both use it, so a
// pattern sounds the same in either.
#pragma once

#include "Timeline/TimelineSnapshot.h"
#include <cstdint>
#include <vector>

namespace synth {

/** One playable event and the hit it came from. A hit is one repetition of one note: its repeats and its grace hit
 *  share `noteId` and `repetition`, so whatever decides whether the hit plays can decide it once for all of them. */
struct ClipNoteEvent {
    TimelineSnapshot::NoteEvent event;
    std::int64_t noteId = 0;
    int repetition = 0;       ///< which repeat of the drum's own shorter pattern; 0 without one
    double drawnStart = 0.0;  ///< clip-relative, before swing, nudge and humanise
    double swing = 0.5;       ///< the swing already in the event's times (Clip::kStraightSwing = none)
    double offBeatCell = 0.0; ///< length in beats of the cell swing delays; 0 when swing leaves this hit alone
};

/** Start order only; use a stable sort or merge, so events that tie keep their order. */
bool noteEventLess(const TimelineSnapshot::NoteEvent& a, const TimelineSnapshot::NoteEvent& b) noexcept;

/** The clip's audible events in absolute beats, sorted by start: note mute, drum mute and solo, per-drum length, swing,
 *  nudge, humanise, repeat and flam applied; chance and conditions left to TimelineSnapshot::notePlays. Clip::muted is
 *  the caller's to check. `linkIndex` is the clip's place among its linked copies, `meter` may be null. Allocates. */
std::vector<ClipNoteEvent> clipNoteEvents(const Clip& clip, double beatsPerBar, int linkIndex,
                                          const TempoMapData* meter);

/** Adds the same events to the end of `out`, without the hit data. */
void appendClipNotes(std::vector<TimelineSnapshot::NoteEvent>& out, const Clip& clip, double beatsPerBar, int linkIndex,
                     const TempoMapData* meter);

} // namespace synth
