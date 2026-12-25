#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/TrackAudioInput.h"
#include <optional>

// TrackAudioInputSurface.h (docs/timeline/tracks.md#the-input-row): what the routing pane's audio Input row needs
// from the app -- the inputs on offer, their levels, turning them on and the Audio settings. Reached through ONE
// accessor on TrackHeaderHost (getAudioInputSurface(), null by default), like TrackChannelLinkSurface, so the host
// interface does not grow a method per input feature. MainComponent answers it from its AudioEngine.
namespace synth::ui {

/** What a voice track's live monitor is doing now, for the pane's key suggestion and test mode. */
struct VoiceMonitorInfo {
    int pitch = -1;                                  // the sounding MIDI note, -1 for none
    int noteOns = 0;                                 // note-ons sent since the track began following its voice
    std::optional<synth::MusicalScale> suggestedKey; // the key the hummed notes best fit, once enough were sung
};

struct TrackAudioInputSurface {
    virtual ~TrackAudioInputSurface() = default;

    /** The inputs on offer now. May probe the audio driver: call it on a refresh, never from a meter tick. */
    virtual synth::AudioInputStatus getAudioInputStatus() = 0;
    /** The loudest sample on 0-based input `channel` since the last read (reading resets it); 0 when it is off. */
    virtual float readInputPeak(int channel) = 0;
    /** "Turn on its inputs": asks for microphone access, then turns on the device's inputs. Lands asynchronously, as
     *  a device change; the app refreshes the pane then. */
    virtual void enableDeviceInputs() = 0;
    /** Turns `numJacks` device inputs from 0-based `firstJack` on or off (a menu row's switch). Turning on may ask for
     *  microphone access first, so the change can land later. */
    virtual void setDeviceInputsUsed(int firstJack, int numJacks, bool used) = 0;
    /** Opens Settings on its Audio tab. Not offered in a plugin, which has no such tab. */
    virtual void openAudioSettings() = 0;
    /** Whether track `id`'s sound reaches a mixer channel, i.e. whether another track can record it. A surface that
     *  cannot tell says yes. */
    virtual bool trackHasMixerChannel(synth::TrackId id) {
        juce::ignoreUnused(id);
        return true;
    }
    /** Voice tracks (MIDI tracks with a device input): the live monitor's state for `id`. Cheap; a surface without a
     *  monitor answers "silent, no suggestion". */
    virtual VoiceMonitorInfo getVoiceMonitorInfo(synth::TrackId id) {
        juce::ignoreUnused(id);
        return {};
    }
    /** Forgets the notes `id`'s key suggestion was built from. */
    virtual void clearVoiceKeyWeights(synth::TrackId id) { juce::ignoreUnused(id); }
    /** The song key now (nullopt = No key), and a way to set it: the same undoable path the transport bar's Key field
     *  uses (the transport records the change as one undo step). */
    virtual std::optional<synth::MusicalScale> getSongKey() { return std::nullopt; }
    virtual void setSongKey(const std::optional<synth::MusicalScale>& key) { juce::ignoreUnused(key); }
};

} // namespace synth::ui
