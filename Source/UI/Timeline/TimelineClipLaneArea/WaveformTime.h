// WaveformTime.h
//
// Where along a drawn audio clip each part of its file sits. A clip that follows the song's tempo, or any clip in a
// song of one tempo, reads its file evenly from edge to edge; any other reads it in real time, so under a tempo change
// the picture is denser where the beats are longer. The same mapping as playback (Timeline/ClipSourceTime.h).
#pragma once

#include "Timeline/ClipSourceTime.h"

#include <algorithm>

namespace synth::ui {

struct WaveformTime {
    const synth::Clip& clip; // as drawn: its start, length and source offset
    synth::SongTempo song;
    double bpm = 120.0;    // the one tempo that covers the clip in its own time, for the even reading
    double playRate = 1.0; // file seconds per second of song: above or below 1 only while a stretch is previewed

    /** True when the file does not run evenly across the clip. */
    bool bends() const noexcept { return song.varies() && !(clip.sourceBpm > 0.0) && clip.lengthBeats > 0.0; }

    /** The second of the file drawn `share` (0 = left edge, 1 = right edge) of the way across a bent clip. */
    double fileSecondsAt(double share) const noexcept {
        return std::max(0.0, clip.sourceStartSeconds) +
               playRate *
                   synth::clipSecondsBetween(clip, clip.startBeat, clip.startBeat + share * clip.lengthBeats, song);
    }

    /** The inverse of fileSecondsAt. */
    double shareAt(double fileSeconds) const noexcept {
        const double played = (fileSeconds - std::max(0.0, clip.sourceStartSeconds)) / playRate;
        return (synth::clipBeatAfter(clip, clip.startBeat, played, song) - clip.startBeat) / clip.lengthBeats;
    }
};

} // namespace synth::ui
