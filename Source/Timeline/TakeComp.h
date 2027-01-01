#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <functional>
#include <juce_core/juce_core.h>
#include <vector>

// Take comping (docs/timeline/take-comping.md). An audio track has take lanes, rows of ordinary clips that are heard
// only when picked. The COMP is the track's own clips: picking a stretch of a lane cuts those bars out of the track and
// puts the lane's audio there, the later clip starting a little early at every seam so the clip crossfade
// (`synth::crossfadedFades`) joins them without a click. The lit parts of a lane are read back from the track's clips,
// so they can never disagree with the sound; `Clip::pickedLane` only says which of two lanes with the same sound it
// was.
namespace synth {

class TempoMapData; // Source/Transport/TempoMap.h

/** How beats turn into file time: through `map` when the song's tempo changes along it, else `secondsPerBeat`. */
struct TakeTime {
    double secondsPerBeat = 0.5;
    const TempoMapData* map = nullptr;
};

/** The crossfade between two comp stretches, in beats; it ends at the seam. */
inline constexpr double kCompCrossfadeBeats = 1.0 / 64.0;

struct LitSpan {
    double startBeat = 0.0;
    double endBeat = 0.0;
    bool operator==(const LitSpan&) const = default;
};

/** Makes `played` (a track's clips) play the audio `lane`, the clips of `laneId`, has in [fromBeat, toBeat); where the
 *  lane is empty nothing changes. Other clips keep their moves, gains and fades outside that stretch. True when
 * something changed. */
bool compInto(std::vector<Clip>& played, const std::vector<Clip>& lane, TakeLaneId laneId, double fromBeat,
              double toBeat, const TakeTime& time, const std::function<ClipId()>& freshId);

/** Gives every clip of `played` whose picked lane is unset, gone or no longer holds its sound the lane litSpansOf
 * lights for it, so a comp from before lanes were remembered is edited as it looks. */
void settlePickedLanes(const Track& track, std::vector<Clip>& played, const TakeTime& time);

/** The stretches of `clip`, a clip of `lane`, that the track plays now. Of lanes holding the same sound one is lit: the
 *  one it was picked from, else the first. */
std::vector<LitSpan> litSpansOf(const Track& track, const TakeLane& lane, const Clip& clip, const TakeTime& time);

/** True when a lane of the track holds the clip's file in the same bars (it needs no tempo, so a tempo change made
 *  after comping does not matter). */
bool comesFromTakeLane(const Track& track, const Clip& clip) noexcept;

/** How long [fromBeat, toBeat) of a take's file lasts. */
double takeSecondsBetween(double fromBeat, double toBeat, double secondsPerBeat, const TempoMapData* map) noexcept;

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

/** One recorded pass: a window onto an audio file. An empty name reads as its lane's. */
struct Take {
    juce::String assetRef; // bundle-relative, the same rule as Clip::assetRef
    double sourceStartSeconds = 0.0;
    double startBeat = 0.0;
    double lengthBeats = 0.0;
    juce::String name;
    double endBeat() const noexcept { return startBeat + lengthBeats; }
};

/** Puts each pass on a take lane of its own, going down from `firstLane` (the top when invalid) to the next lane free
 * in those bars or a new one, and has the track play the latest. Track clips that came from no lane stay. One
 *  notification. False when refused (not an audio track, frozen, a bad ref or range). */
bool addTakes(TimelineDoc& doc, TrackId track, std::vector<Take> takes, const TakeTime& time,
              TakeLaneId firstLane = {});

/** Solos the lane, or plays the track again when it was the soloed one. */
bool toggleSoloLane(TimelineDoc& doc, TakeLaneId lane);

/** True for a track clip that is not heard because a lane is soloed: it came from a lane, or the soloed lane has audio
 *  in its bars. */
bool silencedBySoloLane(const Track& track, const Clip& clip) noexcept;

/** The clips that share a row with `clip`: its take lane's, or the track's own. */
const std::vector<Clip>& rowClipsOf(const Track& track, const Clip& clip) noexcept;

/** The label a track's clip draws: its name, or "Take 2 (solo)" while a soloed lane is heard instead of it. */
juce::String clipLabelOf(const Track& track, const Clip& clip);

/** The clips a track plays, sorted by start: its own, or with a lane soloed that lane's and the clips it leaves. */
std::vector<Clip> clipsAsPlayed(const Track& track);

} // namespace synth
