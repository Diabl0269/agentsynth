#include "TrackSwitches.h"

namespace synth::ui {

bool trackSwitchState(const synth::TimelineDoc& doc, const TrackChannelLinkSurface* link, synth::TrackId track,
                      TrackSwitch which) {
    if (link != nullptr && which != TrackSwitch::Arm)
        if (const auto linked =
                which == TrackSwitch::Mute ? link->linkedChannelMuted(track) : link->linkedChannelSoloed(track))
            return *linked;
    const auto* t = doc.getTrack(track);
    if (t == nullptr)
        return false;
    return which == TrackSwitch::Mute ? t->muted : which == TrackSwitch::Solo ? t->soloed : t->armed;
}

void setTrackSwitch(synth::TimelineDoc& doc, TrackChannelLinkSurface* link, synth::TrackId track, TrackSwitch which,
                    bool on, const std::function<void(const std::function<void()>&)>& performEdit) {
    const auto* t = doc.getTrack(track);
    if (t == nullptr || (which == TrackSwitch::Arm && t->kind == synth::TrackKind::Folder) ||
        trackSwitchState(doc, link, track, which) == on)
        return;
    if (link != nullptr && which == TrackSwitch::Mute && link->linkedChannelMuted(track).has_value()) {
        link->toggleLinkedChannelMuted(track);
        return;
    }
    if (link != nullptr && which == TrackSwitch::Solo && link->linkedChannelSoloed(track).has_value()) {
        link->toggleLinkedChannelSoloed(track);
        return;
    }
    performEdit([&doc, track, which, on] {
        if (which == TrackSwitch::Mute)
            doc.setTrackMuted(track, on);
        else if (which == TrackSwitch::Solo)
            doc.setTrackSoloed(track, on);
        else
            doc.setTrackArmed(track, on);
    });
}

} // namespace synth::ui
