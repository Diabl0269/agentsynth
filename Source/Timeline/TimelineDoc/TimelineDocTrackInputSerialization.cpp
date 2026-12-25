// Concern: what records into a track (MIDI input, audio or voice input, monitor mode, voice snap) in the toVar/fromVar
// JSON dialect.
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"
#include "TimelineDocVarReaders.h"

namespace synth {
namespace detail {

using namespace vars;

namespace {

// A track's MIDI input: absent keys keep "all inputs, any channel" (files written before the field existed). A
// channel is a recording filter, not display data, so one out of range fails the load instead of being clamped.
bool readTrackMidiInput(const juce::DynamicObject& tObj, Track& track) {
    if (!readOptionalString(tObj.getProperty("midiInputId"), track.midiInputId) ||
        !readOptionalString(tObj.getProperty("midiInputName"), track.midiInputName) ||
        !readOptionalInt(tObj.getProperty("midiInputChannel"), track.midiInputChannel))
        return false;
    return track.midiInputChannel >= 0 && track.midiInputChannel <= Track::kMaxMidiInputChannel;
}

// A track's audio input: absent = None (files written before the field existed). Like the MIDI channel it is a
// recording setting, so an unknown kind or channels out of range fail the load. Read only for Audio tracks. A
// "track" source is only checked to be a valid id: it may name a track deleted since, which the pane shows as removed.
bool readTrackAudioInput(const juce::DynamicObject& tObj, Track& track) {
    const juce::var v = tObj.getProperty("audioInput");
    if (v.isVoid() || (track.kind != TrackKind::Audio && track.kind != TrackKind::Midi))
        return true;
    const auto* obj = v.getDynamicObject();
    juce::String kind;
    if (obj == nullptr || !readString(obj->getProperty("kind"), kind))
        return false;
    AudioInputChoice choice;
    if (kind == "mix") {
        choice.kind = AudioInputChoice::Kind::WholeMix;
    } else if (kind == "track") {
        std::int64_t source = 0;
        if (!readId(obj->getProperty("track"), source))
            return false;
        choice.kind = AudioInputChoice::Kind::Track;
        choice.sourceTrack = TrackId{source};
    } else if (kind == "device") {
        int channel = 0;
        int channels = 1;
        if (!readInt(obj->getProperty("channel"), channel) ||
            !readOptionalInt(obj->getProperty("channels"), channels) ||
            !readOptionalString(obj->getProperty("device"), choice.deviceName) ||
            !readOptionalString(obj->getProperty("name"), choice.inputName))
            return false;
        if (channel < 1 || channel > AudioInputChoice::kMaxChannel)
            return false;
        choice.kind = AudioInputChoice::Kind::Device;
        choice.firstChannel = channel - 1;
        choice.numChannels = channels;
        if (!choice.isValid())
            return false;
    } else {
        return false;
    }
    if (track.kind == TrackKind::Midi && choice.kind != AudioInputChoice::Kind::Device)
        return false; // a MIDI track's only audio input is a device's (its voice)
    track.audioInput = choice;
    return true;
}

void writeTrackAudioInput(juce::DynamicObject& t, const Track& track) {
    const auto& input = track.audioInput;
    if (input.kind == AudioInputChoice::Kind::None)
        return; // left out at the default, like the MIDI input keys
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    if (input.kind == AudioInputChoice::Kind::WholeMix) {
        obj->setProperty("kind", "mix");
    } else if (input.kind == AudioInputChoice::Kind::Track) {
        obj->setProperty("kind", "track");
        obj->setProperty("track", static_cast<juce::int64>(input.sourceTrack.value));
    } else {
        obj->setProperty("kind", "device");
        obj->setProperty("channel", input.firstChannel + 1);
        obj->setProperty("channels", input.numChannels);
        obj->setProperty("device", input.deviceName);
        if (input.inputName.isNotEmpty())
            obj->setProperty("name", input.inputName);
    }
    t.setProperty("audioInput", juce::var(obj.get()));
}

// An Audio or voice-input MIDI track's monitor mode: absent = Auto; anything but "on"/"off" fails the load, like the
// input kind.
bool readTrackMonitorMode(const juce::DynamicObject& tObj, Track& track) {
    const juce::var v = tObj.getProperty("monitor");
    if (v.isVoid() || (track.kind != TrackKind::Audio && track.kind != TrackKind::Midi))
        return true;
    juce::String mode;
    if (!readString(v, mode))
        return false;
    if (mode == "on")
        track.monitorMode = MonitorMode::On;
    else if (mode == "off")
        track.monitorMode = MonitorMode::Off;
    else if (mode == "auto")
        track.monitorMode = MonitorMode::Auto;
    else
        return false;
    return true;
}

} // namespace

bool readTrackInputFields(const juce::DynamicObject& tObj, Track& track) {
    if (track.kind == TrackKind::Midi && !readOptionalBool(tObj.getProperty("voiceSnap"), track.voiceSnapToKey))
        return false;
    return readTrackMidiInput(tObj, track) && readTrackAudioInput(tObj, track) && readTrackMonitorMode(tObj, track);
}

void writeTrackInputFields(juce::DynamicObject& t, const Track& track) {
    writeTrackAudioInput(t, track);
    if (track.monitorMode != MonitorMode::Auto)
        t.setProperty("monitor", track.monitorMode == MonitorMode::On ? "on" : "off");
    if (track.voiceSnapToKey) // left out at the default
        t.setProperty("voiceSnap", true);
}

} // namespace detail
} // namespace synth
