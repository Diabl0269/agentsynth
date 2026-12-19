#pragma once

// "Convert to MIDI" on an audio clip's menu: the off-thread analysis and the one-undo-step result. A friend of
// MainComponent, so each takes the component first. Message thread only, except the analysis it launches.

#include "Timeline/Melody/MelodyQuantize.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

class MainComponent;

struct MainComponentConvertToMelody {
    /** Analyses audio clip `id` in the background, then adds an instrument track holding the melody as one undo step.
     */
    /** The shortest note step Convert's snapped notes use: the timeline's division, never coarser than 1/16. */
    static double noteGridBeats(MainComponent& mc);
    /** What a voice track's recorded take is built from: the take's frames from the live monitor, run through the
     *  same rules as Convert to MIDI (the track's Notes setting, the song key, the grid), on the take's own
     *  clip window (LiveHumMonitor::setTakeAnchor), so it holds what Convert to MIDI finds in the recorded file. For
     *  MidiRecorder::setVoiceTakeSource. */
    static synth::MidiRecorder::VoiceTakeSource voiceTakeSource(MainComponent& mc);
    static void request(MainComponent& mc, synth::ClipId id, bool snapToKey);
    /** The message-thread half: adds the track and clip for `notes` as one undo step and selects the clip. Says so
     *  in the status bar, and changes nothing, when `notes` is empty or the clip is gone. `clipKey` goes on the new
     *  clip when set (the song has no key of its own). Returns the new clip, or an invalid id. */
    static synth::ClipId apply(MainComponent& mc, synth::ClipId audioClip,
                               const std::vector<synth::melody::MelodyNote>& notes,
                               const std::optional<synth::MusicalScale>& clipKey);
};
