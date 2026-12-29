// Everything a drum pattern might play: the hits as drawn, and the ones Density and Variation may add. Built once on
// the message thread, for the Drum Sequencer and for the timeline's drum clips; the audio thread asks DrumDensity.h
// which of them sound. docs/modules/drum-sequencer.md.
#pragma once

#include "Timeline/DrumDensity.h"
#include "Timeline/TimelineSnapshot.h"
#include <vector>

namespace synth {

/** One hit and its events (a flam's grace hit and a roll's repeats stay together). */
struct DrumCandidateHit {
    DrumHitRule rule;
    double startBeat = 0.0; ///< of its first event, clip-relative like every beat here
    int firstEvent = 0;     ///< range into DrumCandidates::events
    int numEvents = 0;
    int pitch = 0;
    bool drawn = true;
    double drawnStart = 0.0;  ///< before swing, nudge and humanise
    double swing = 0.5;       ///< already in the events
    double offBeatCell = 0.0; ///< beats; 0 when swing leaves the hit alone
};

struct DrumCandidates {
    double lengthBeats = 4.0;
    std::vector<DrumCandidateHit> hits;              ///< sorted by startBeat
    std::vector<TimelineSnapshot::NoteEvent> events; ///< each hit's run sorted by start
};

/** The grid added hits land on and an unswung pattern swings by, in beats: 1/16, or finer or triplets when the drawn
 *  hits need it. Read from the hits, never from the grid on screen, so changing the view never changes the sound. */
double drumFillStep(const Clip& clip);

/** The clip's hits from beat 0 (its startBeat is ignored). At 50% Density the drawn hits are exactly what the clip
 *  plays. A drum with no audible hit gets no added ones. */
DrumCandidates buildDrumCandidates(const Clip& clip, double beatsPerBar);

/** The hits of a clip in the song, ranked as appendDrumClipNotes ranks them, for a display that marks what a pass adds
 *  and skips. `drawnStart` is clip-relative; the events hold absolute beats. */
DrumCandidates drumClipHits(const Clip& clip, double beatsPerBar, const TempoMapData* meter);

/** Whether the clip has a Density, Chance or Variation of its own. */
bool hasOwnDrumAmounts(const Clip& clip) noexcept;

/** What tells one clip's variations from another's: the same for the audio and the marks on screen, and kept by a
 *  save. */
std::uint32_t drumClipSeed(ClipId id) noexcept;

/** Adds the clip's drawn events to `snapshot.notes`, in the order and at the times appendClipNotes gives them, and the
 *  candidates Density may add, all sorted by start; each points at its entry in `snapshot.drumHits`. The drums' own
 *  Chance is already in the events. */
void appendDrumClipNotes(TimelineSnapshot& snapshot, const Clip& clip, double beatsPerBar, int linkIndex,
                         const TempoMapData* meter);

/** How much later the hit starts when `extraSwing` (0..1) is added to the swing already in it; 0 adds nothing. */
double addedSwingDelay(const DrumCandidateHit& hit, double extraSwing, double lengthBeats) noexcept;

} // namespace synth
