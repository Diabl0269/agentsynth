// DrawnMuted.cpp -- see DrawnMuted.h.
#include "UI/Timeline/DrawnMuted.h"
#include "Timeline/TrackFolders.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/TrackChannelLinkSurface.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::ui {

namespace {
bool playsSound(const synth::Track& track) {
    return track.kind == synth::TrackKind::Midi || track.kind == synth::TrackKind::Audio;
}
} // namespace

// A linked track's M and S are its channel's (the doc flags stay off once the link takes them over), so the channel
// is read when there is one; the folder's state is always the doc's. A solo anywhere silences every other track that
// plays, which is what the snapshot does, so it dims them too. Folder and automation rows never count as soloed
// tracks themselves: a soloed folder solos its members.
DrawnMuteStates DrawnMuteStates::read(const synth::TimelineDoc& doc, TrackChannelLinkSurface* link) {
    DrawnMuteStates states;
    const ChannelLinkBatch batch(link); // one channel map for the whole pass
    struct Own {
        bool muted = false, soloed = false;
    };
    std::map<std::int64_t, Own> own;
    bool anySoloed = false;
    for (const auto& track : doc.getTracks()) {
        Own o{track.muted, synth::isSoloedWithFolder(doc, track)};
        if (link != nullptr && playsSound(track))
            if (const auto info = link->getChannelInfo(track.id); info.linked) {
                o.muted = info.channelMuted || track.muted;
                o.soloed = o.soloed || info.channelSoloed;
            }
        anySoloed = anySoloed || (playsSound(track) && o.soloed);
        own[track.id.value] = o;
    }
    for (const auto& track : doc.getTracks()) {
        TrackSilence s;
        const auto& o = own[track.id.value];
        s.own = o.muted;
        if (const auto* folder = synth::folderOf(doc, track))
            s.folder = folder->muted;
        s.soloElsewhere = anySoloed && playsSound(track) && !o.soloed;
        states.silence_[track.id.value] = s;
    }
    return states;
}

TrackSilence DrawnMuteStates::of(synth::TrackId track) const {
    const auto it = silence_.find(track.value);
    return it != silence_.end() ? it->second : TrackSilence{};
}

bool isMuteFlip(juce::Colour was, juce::Colour now) noexcept {
    return was != now && (now == dimmedForMute(was) || was == dimmedForMute(now));
}

void noteTrackColour(RestoredColourGlide& glide, std::int64_t key, juce::Colour was, juce::Colour now, bool restored) {
    glide.note(key, was, now, restored || isMuteFlip(was, now));
}

juce::Colour drawnTrackColour(const synth::Track& track, int trackIndex, bool drawnMuted) {
    return resolveTrackColour(track.colourArgb, trackIndex, drawnMuted);
}

} // namespace synth::ui
