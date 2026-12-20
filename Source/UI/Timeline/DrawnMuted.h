// DrawnMuted.h (docs/timeline/tracks.md#muted-looks): the one rule for when the timeline and the mixer draw a track or
// a clip as silent. Every surface that dims a track's colour (header stripe and swatch, clips, the folder row, take
// lanes, automation lanes, the audio clip editor, the mixer strip) reads it, so a track never looks muted in one place
// and live in another.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <cstdint>
#include <juce_graphics/juce_graphics.h>
#include <map>

namespace synth::ui {

struct TrackChannelLinkSurface;
class RestoredColourGlide;

/** Why a track is silent. A linked track's own mute and solo are its channel's. */
struct TrackSilence {
    bool own = false;           ///< its own M
    bool folder = false;        ///< its folder's M
    bool soloElsewhere = false; ///< another track is soloed and this one is not
    bool any() const noexcept { return own || folder || soloElsewhere; }
    bool operator==(const TrackSilence& o) const noexcept {
        return own == o.own && folder == o.folder && soloElsewhere == o.soloElsewhere;
    }
};

/** Every track's silence, read in one pass (solo elsewhere depends on the whole list). */
class DrawnMuteStates {
public:
    /** `link` (may be null) answers a linked track's channel mute and solo; without it the doc's flags are used. */
    static DrawnMuteStates read(const synth::TimelineDoc& doc, TrackChannelLinkSurface* link);

    TrackSilence of(synth::TrackId track) const;
    bool trackMuted(synth::TrackId track) const { return of(track).any(); }
    bool clipMuted(synth::TrackId track, const synth::Clip& clip) const { return clip.muted || trackMuted(track); }

private:
    std::map<std::int64_t, TrackSilence> silence_;
};

/** Whether a colour change eases (RestoredColourGlide::note's `restored`): an undo or redo, or a change of the drawn
 *  muted state, which fades on every edit and never switches in one frame. */
inline bool easesColour(bool restored, bool wasMuted, bool nowMuted) noexcept {
    return restored || wasMuted != nowMuted;
}

/** True when `now` is `was` muted or unmuted (TrackColour.h's dimmedForMute), for a surface that keeps only colours. */
bool isMuteFlip(juce::Colour was, juce::Colour now) noexcept;

/** The one tween rule for a track colour: `glide` eases a restore or a mute flip and lands any other change. */
void noteTrackColour(RestoredColourGlide& glide, std::int64_t key, juce::Colour was, juce::Colour now, bool restored);

/** The colour a track's stripe, lane and clips rest at: its colour, dimmed when drawn muted. */
juce::Colour drawnTrackColour(const synth::Track& track, int trackIndex, bool drawnMuted);

} // namespace synth::ui
