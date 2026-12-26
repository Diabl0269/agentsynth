// TrackSwitches.h: one track's Mute, Solo and Arm as they stand and as they are set, for a command on several selected
// tracks (the timeline rows and the mixer strips). A linked track's Mute and Solo are its channel strip's.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Mixer/MixerTrackSelectionHost.h"
#include "UI/Timeline/TrackChannelLinkSurface.h"

namespace synth::ui {

/** False for a track that is gone. `link` may be null. */
bool trackSwitchState(const synth::TimelineDoc& doc, const TrackChannelLinkSurface* link, synth::TrackId track,
                      TrackSwitch which);

/** Puts `track`'s switch in `on`; does nothing when it is there already, and a folder has no arm. A linked channel is
 *  written through `link`; a document write goes through `performEdit` (one track edit and its undo step). */
void setTrackSwitch(synth::TimelineDoc& doc, TrackChannelLinkSurface* link, synth::TrackId track, TrackSwitch which,
                    bool on, const std::function<void(const std::function<void()>&)>& performEdit);

} // namespace synth::ui
