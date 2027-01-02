// ClipColourGlide.h -- the clip lane's colour glide: each clip's body colour (its track's colour, dimmed when it is
// drawn muted, DrawnMuted.h) eases from the one drawn to the one an undo or redo restores, and on any mute change.
// Keyed by clip id; the lane syncs it at the end of every refresh from the doc (TimelineClipLaneRestoreGlide.cpp) and
// paints through glide.drawn(). It also keeps the drawn-muted states that sync read, so paint asks the same answer, and
// the fade of the stretches of a take lane the track plays (LitSpanGlide.h).
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineClipLaneArea/LitSpanGlide.h"
#include "UI/Timeline/TrackColour.h"
#include <map>

namespace synth::ui {

struct ClipColourGlide {
    explicit ClipColourGlide(juce::Component& owner)
        : glide(owner)
        , lit(owner) {}

    struct Seen {
        juce::Colour colour;
        bool muted = false;
    };

    RestoredColourGlide glide;
    LitSpanGlide lit;
    /** The colour each clip rested at at the last sync, to tell which clips changed colour. */
    std::map<std::int64_t, Seen> seen;
    /** The drawn-muted states the last sync read. */
    DrawnMuteStates muteStates;
    /** Answers a linked track's channel mute and solo; null reads the doc only. */
    TrackChannelLinkSurface* link = nullptr;

    /** The drawn colour of `track` itself, for the surfaces that belong to no clip yet (a take being recorded, a
     * ghost): dimmed when muted, and easing with its clips. */
    juce::Colour trackColour(const synth::TimelineDoc& doc, synth::TrackId track) const {
        const auto& tracks = doc.getTracks();
        for (int i = 0; i < (int)tracks.size(); ++i)
            if (tracks[(size_t)i].id == track)
                return glide.drawn(trackKey(track),
                                   drawnTrackColour(tracks[(size_t)i], i, muteStates.trackMuted(track)));
        return trackPaletteColour(0);
    }

    /** Reads every clip's resting colour from `doc`: a clip whose colour changed eases (restore or mute change) or
     * lands (any other change); a clip that is gone is forgotten. `time` places the lit stretches. */
    void sync(const synth::TimelineDoc& doc, bool restored, const synth::TakeTime& time) {
        muteStates = DrawnMuteStates::read(doc, link);
        std::map<std::int64_t, Seen> now;
        LitSpanGlide::Lit litNow;
        for (const auto& row : everyClipRowOf(doc))
            for (const auto& clip : *row.clips) {
                const bool muted = muteStates.clipMuted(row.track->id, clip);
                now[clip.id.value] = {drawnTrackColour(*row.track, row.ref.track, muted), muted};
                if (row.lane != nullptr)
                    litNow[clip.id.value] = litStretches(row, clip, time);
            }
        const auto& tracks = doc.getTracks();
        for (int i = 0; i < (int)tracks.size(); ++i) {
            const bool muted = muteStates.trackMuted(tracks[(size_t)i].id);
            now[trackKey(tracks[(size_t)i].id)] = {drawnTrackColour(tracks[(size_t)i], i, muted), muted};
        }
        lit.sync(std::move(litNow));
        for (const auto& [id, rest] : now)
            if (const auto was = seen.find(id); was != seen.end())
                glide.note(id, was->second.colour, rest.colour, easesColour(restored, was->second.muted, rest.muted));
        for (const auto& [id, rest] : seen)
            if (now.find(id) == now.end())
                glide.forget(id);
        seen = std::move(now);
    }

    // A track's own entry sits beside the clips' in `seen` and `glide`, below zero so no clip id can meet it.
    static std::int64_t trackKey(synth::TrackId track) { return -track.value; }
};

} // namespace synth::ui
