#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <juce_core/juce_core.h>
#include <vector>

// Take comping (docs/timeline/take-comping.md). A loop-recording keeps each pass as its own TAKE; the takes of one
// recording form a TakeSet on the track, and a COMP says which take plays for each stretch of beats. The comp is
// materialised as ordinary audio clips on the track (one per stretch, overlapping a little at every seam so the
// existing clip crossfade, `synth::crossfadedFades`, joins them without a click), so playback, the snapshot and the
// engine never learn about takes. Everything here is pure: no document, no UI.
namespace synth {

class TimelineDoc;

/** One recorded pass: a window onto an audio file that starts at `startBeat` and covers `lengthBeats`. */
struct Take {
    juce::String assetRef;           // bundle-relative, the same rule as Clip::assetRef
    double sourceStartSeconds = 0.0; // where in the file `startBeat` is
    double startBeat = 0.0;
    double lengthBeats = 0.0;
    juce::String name; // empty reads "Take N"
    double endBeat() const noexcept { return startBeat + lengthBeats; }
    bool operator==(const Take&) const = default;
};

/** Beats [startBeat, endBeat) play from take `take` (an index into TakeSet::takes). */
struct CompSegment {
    double startBeat = 0.0;
    double endBeat = 0.0;
    int take = 0;
    bool operator==(const CompSegment&) const = default;
};

/** The takes of one recording and the comp built from them. `comp` is sorted, disjoint, and every segment lies inside
 *  its take's span. Ids are per track. */
struct TakeSet {
    static constexpr int kMaxTakes = 64;
    int id = 0;
    std::vector<Take> takes;
    std::vector<CompSegment> comp;
    double startBeat() const noexcept;
    double endBeat() const noexcept;
    bool operator==(const TakeSet&) const = default;
};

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
std::vector<CompClip> compClips(const TakeSet& set, double secondsPerBeat);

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
 *  last pass shorter than `minLengthBeats` is dropped. */
std::vector<PassSpan> splitIntoPasses(double clipStartBeat, double clipLengthBeats, double sourceStartSeconds,
                                      bool looping, double loopStartBeat, double loopEndBeat, double secondsPerBeat,
                                      double minLengthBeats);

// ---- The document side: each one is a single notification batch, so the caller's undo step is one step. ----

/** Adds `takes` as a new set on audio track `track`, with its initial comp materialised as clips. The new set's id,
 *  or 0 when refused (not an audio track, fewer than two takes, a bad ref or range, too many takes). */
int addTakeSet(TimelineDoc& doc, TrackId track, std::vector<Take> takes, double secondsPerBeat);

/** One swipe: [fromBeat, toBeat) of the set's comp now plays from `take`, and the track's comp clips are rebuilt. True
 *  when something changed. */
bool swipeTakeComp(TimelineDoc& doc, TrackId track, int setId, double fromBeat, double toBeat, int take,
                   double secondsPerBeat);

/** Keeps the composite: forgets the set, so its takes are no longer listed and the clips stay as plain clips. */
bool keepTakeComposite(TimelineDoc& doc, TrackId track, int setId);

/** True when a clip with this asset and start is one of `set`'s comp clips (the rule that survives a split, a
 *  duplicate and a section stamp, none of which carry an id list along). */
bool isCompClipOf(const TakeSet& set, const juce::String& assetRef, double startBeat) noexcept;

} // namespace synth
