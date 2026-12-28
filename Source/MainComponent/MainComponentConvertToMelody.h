#pragma once

// "Convert to MIDI" on an audio clip's menu: the off-thread analysis and the one-undo-step result. A friend of
// MainComponent, so each takes the component first. Message thread only, except the analysis it launches.

#include "Timeline/Melody/MelodyQuantize.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <memory>
#include <optional>
#include <vector>

class MainComponent;

namespace synth::melody {
struct HumTake;
}

struct MainComponentConvertToMelody {
    /** Analyses audio clip `id` in the background, then adds an instrument track holding the melody as one undo step
     * and opens it with present(). */
    static void request(MainComponent& mc, synth::ClipId id, bool snapToKey);
    /** The message-thread half: adds the track and clip for `notes` as one undo step and selects the clip. Changes
     *  nothing when the clip is gone, or when `notes` is empty (a tip at the audio clip says so). `clipKey` goes on the
     * new clip when set (the song has no key of its own), and `take` is kept on it. Returns the new clip, or an invalid
     * id. */
    static synth::ClipId apply(MainComponent& mc, synth::ClipId audioClip,
                               const std::vector<synth::melody::MelodyNote>& notes,
                               const std::optional<synth::MusicalScale>& clipKey,
                               std::shared_ptr<const synth::melody::HumTake> take = nullptr);
    /** Shows the user a new melody clip: once its track has eased in, its editor opens with the fixes that would help
     *  lit (`snapped`: only Functions). A user who has gone on to something else is left there, with a tip at the clip;
     *  the lights then wait for the clip to be opened. */
    static void present(MainComponent& mc, synth::ClipId melody, bool snapped);
    /** present() without the wait for the track. */
    static void openWithLights(MainComponent& mc, synth::ClipId melody, bool snapped);
};
