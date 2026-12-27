#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TempoMap.h"
#include <algorithm>

// Where a beat of an audio clip is in its file, the way playback reads it (synth::sourcePositionForClipBeat): a clip
// that follows the song's tempo reads its own beats; any other reads the time the song takes, through every tempo
// change. Every edit that cuts or measures audio by beats goes through this.
namespace synth {

inline bool SongTempo::varies() const noexcept { return map != nullptr && map->hasTempoChanges(); }

inline double SongTempo::secondsPerBeatAt(double beat) const noexcept {
    return varies() ? 60.0 / map->bpmAtBeat(beat) : secondsPerBeat;
}

/** Seconds of `clip`'s file that play from `fromBeat` to `toBeat`. */
inline double clipSecondsBetween(const Clip& clip, double fromBeat, double toBeat, const SongTempo& song) noexcept {
    if (!(clip.sourceBpm > 0.0) && song.varies())
        return song.map->secondsFromBeat(toBeat) - song.map->secondsFromBeat(fromBeat);
    return (toBeat - fromBeat) * clipSecondsPerBeat(clip, song.secondsPerBeat);
}

/** The beat `seconds` of `clip`'s file after `fromBeat`: the inverse of clipSecondsBetween. */
inline double clipBeatAfter(const Clip& clip, double fromBeat, double seconds, const SongTempo& song) noexcept {
    if (!(clip.sourceBpm > 0.0) && song.varies())
        return song.map->beatFromSeconds(song.map->secondsFromBeat(fromBeat) + seconds);
    return fromBeat + seconds / clipSecondsPerBeat(clip, song.secondsPerBeat);
}

/** TimelineDoc::splitClipAtTempo at `beat` on the timeline, so the right half starts on exactly the audio that was
 *  under the cut. The new right half; invalid when nothing was cut. */
inline ClipId splitClipAtSongBeat(TimelineDoc& doc, ClipId id, double beat, const SongTempo& song) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr)
        return {};
    const double atBeat = beat - clip->startBeat;
    if (!(atBeat > 0.0 && atBeat < clip->lengthBeats))
        return {};
    return doc.splitClipAtTempo(id, atBeat, song).second;
}

/** TimelineDoc::splitClipAtRangeEdges, each cut at the song's tempo where it falls. */
inline ClipId splitClipAtSongEdges(TimelineDoc& doc, ClipId id, double startBeat, double endBeat,
                                   const SongTempo& song) {
    auto current = id;
    if (const auto right = splitClipAtSongBeat(doc, current, startBeat, song); right.isValid())
        current = right;
    splitClipAtSongBeat(doc, current, endBeat, song);
    return current;
}

} // namespace synth
