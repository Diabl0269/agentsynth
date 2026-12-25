#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <functional>
#include <juce_core/juce_core.h>
#include <vector>

// Take comping (docs/timeline/take-comping.md). A loop-recording keeps each pass as its own TAKE; the takes of one
// recording form a TakeSet on the track, and a COMP says which take plays for each stretch of beats. The comp is
// materialised as ordinary audio clips on the track (one per stretch, overlapping a little at every seam so the
// existing clip crossfade, `synth::crossfadedFades`, joins them without a click), so playback, the snapshot and the
// engine never learn about takes. Everything here is pure: no document, no UI.
namespace synth {

class TempoMapData; // Source/Transport/TempoMap.h

// Every function below that takes `secondsPerBeat` and `map` reads time through `map` when the song's tempo changes
// along it, and `secondsPerBeat` otherwise (no map, or one tempo throughout).

/** The crossfade between two comp stretches, in beats, split across the seam. */
inline constexpr double kCompCrossfadeBeats = 1.0 / 64.0;

/** One audio clip of the materialised comp. */
struct CompClip {
    double startBeat = 0.0;
    double lengthBeats = 0.0;
    double sourceStartSeconds = 0.0;
    int take = 0;
};

/** `comp` with [fromBeat, toBeat) now playing from `take`, limited to the part of that range the take covers. Same
 *  list back when nothing changes (empty range, take out of range, or the stretch already plays that take). */
std::vector<CompSegment> paintComp(const std::vector<CompSegment>& comp, const std::vector<Take>& takes,
                                   double fromBeat, double toBeat, int take);

/** The comp a fresh set starts with: every take painted in recording order, so the latest pass wins where passes
 *  overlap and an earlier one fills what a short last pass left. */
std::vector<CompSegment> initialComp(const std::vector<Take>& takes);

/** The clips that play `set.comp`: one per segment, each extended by half the crossfade over a seam where the next
 *  stretch is another take (never past either take's own audio), so neighbours overlap partway as
 *  `synth::crossfadedFades` expects. */
std::vector<CompClip> compClips(const TakeSet& set, double secondsPerBeat, const TempoMapData* map = nullptr);

/** How long [fromBeat, toBeat) of a take's file lasts. */
double takeSecondsBetween(double fromBeat, double toBeat, double secondsPerBeat, const TempoMapData* map) noexcept;

/** Which take plays at `beat`, or -1 in a gap. */
int takeAtBeat(const TakeSet& set, double beat) noexcept;

/** One recorded pass cut out of a take that ran across loop wraps. */
struct PassSpan {
    double startBeat = 0.0;
    double lengthBeats = 0.0;
    double sourceStartSeconds = 0.0;
};

/** A recording that rolled over the loop: the committed clip's window cut at every wrap. The first pass runs from the
 *  clip start to the loop end (the transport wraps only when it crosses the end from inside the loop, so a start at or
 *  past the end never wraps), the rest are whole loops from the loop start, the last one as long as the recording
 *  lasted. One entry (the clip itself) when the loop is off, the recording never wrapped, or it is the only pass. A
 *  last pass shorter than `minLengthBeats` is dropped. `wrapsAt` (unset: always) says whether the playhead really
 *  folded back at a wrap, given in seconds of the file; from the first one where it did not, the pass runs on past the
 *  loop end to the end of the recording. */
std::vector<PassSpan> splitIntoPasses(double clipStartBeat, double clipLengthBeats, double sourceStartSeconds,
                                      bool looping, double loopStartBeat, double loopEndBeat, double secondsPerBeat,
                                      double minLengthBeats, const TempoMapData* map = nullptr,
                                      const std::function<bool(double)>& wrapsAt = {});

// ---- The document side: each one is a single notification batch, so the caller's undo step is one step. ----

/** Adds `takes` as a new set on audio track `track`, with its initial comp materialised as clips. The new set's id,
 *  or 0 when refused (not an audio track, fewer than two takes, a bad ref or range, too many takes). */
int addTakeSet(TimelineDoc& doc, TrackId track, std::vector<Take> takes, double secondsPerBeat,
               const TempoMapData* map = nullptr);

/** One swipe: [fromBeat, toBeat) of the set's comp now plays from `take`, and the track's comp clips are rebuilt. True
 *  when something changed. */
bool swipeTakeComp(TimelineDoc& doc, TrackId track, int setId, double fromBeat, double toBeat, int take,
                   double secondsPerBeat, const TempoMapData* map = nullptr);

/** Keeps the composite: forgets the set, so its takes are no longer listed and the clips stay as plain clips. */
bool keepTakeComposite(TimelineDoc& doc, TrackId track, int setId);

/** Solos take `take` of the set (it plays alone over its own span instead of the composite), or, when it is the one
 *  already soloed, goes back to the composite. Only one take is soloed per set. False when nothing changed (no such
 *  set or take). The saved comp and the comp clips stay as they are. */
bool toggleSoloTake(TimelineDoc& doc, TrackId track, int setId, int take);

/** The set of `track` whose take is soloed and of which `clip` is a comp clip, or null: such a clip is not played
 *  while the take plays alone (the snapshot swaps it). */
const TakeSet* soloedSetOf(const Track& track, const Clip& clip) noexcept;

/** What a soloed set plays in place of its comp clips: one clip of the soloed take over its own span, with the gain,
 *  fade-in and fade-out of the comp it replaces (the first comp clip's gain and fade-in, the last one's fade-out). */
Clip soloClipOf(const Track& track, const TakeSet& set);

/** The label a clip draws: its name, except a comp clip of a set with a take soloed, which reads "Take 2 (solo)". */
juce::String clipLabelOf(const Track& track, const Clip& clip);

/** The track's clips as they play: its own clips, except that each soloed set's comp clips give way to that set's
 *  `soloClipOf`. Sorted by start like the doc's (stable). */
std::vector<Clip> clipsAsPlayed(const Track& track);

/** The display name of a take as the comp clips carry it: its own name, else "Take N". */
juce::String takeClipName(const TakeSet& set, int take);

/** True when a clip with this asset and start is one of `set`'s comp clips (the rule that survives a split, a
 *  duplicate and a section stamp, none of which carry an id list along). */
bool isCompClipOf(const TakeSet& set, const juce::String& assetRef, double startBeat) noexcept;

} // namespace synth
