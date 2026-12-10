// The voice half of a Track In node: merges the notes the live hum monitor played for the node's track into the node's
// MIDI output, and owes exactly one note-off for the note it started however the voice ends (the monitor stopping,
// the node bypassed, the track lost or muted). Audio thread only; allocation-free.
#pragma once

#include "Transport/VoiceNoteTable.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace synth {

class TrackInVoice {
public:
    /** Merges this pass's notes. `entry` is the monitor's table entry for the node's track (null when it made none and
     *  holds none); `play` false (bypassed, muted, track lost) releases whatever is held instead. */
    void apply(const VoiceNoteTable::Entry* entry, bool play, int numSamples, juce::MidiBuffer& midi) noexcept {
        if (!play) {
            release(midi, 0);
            return;
        }
        if (entry != nullptr)
            for (int i = 0; i < entry->count; ++i)
                applyEvent(entry->events[(std::size_t)i], numSamples, midi);
        // The table is the truth at the end of the pass: a note it no longer holds is not left sounding here.
        if (held_ && (entry == nullptr || entry->sounding != pitch_))
            release(midi, 0);
    }

    /** Releases the held note at `offset`; nothing when none is held. */
    void release(juce::MidiBuffer& midi, int offset) noexcept {
        if (!held_)
            return;
        midi.addEvent(juce::MidiMessage::noteOff(kChannel, pitch_), offset);
        held_ = false;
    }

    bool isHeld() const noexcept { return held_; }

private:
    static constexpr int kChannel = 1;

    void applyEvent(const VoiceNoteTable::Event& event, int numSamples, juce::MidiBuffer& midi) noexcept {
        const int offset = juce::jlimit(0, juce::jmax(0, numSamples - 1), event.sampleOffset);
        if (event.noteOn) {
            release(midi, offset);
            midi.addEvent(
                juce::MidiMessage::noteOn(kChannel, event.pitch, (juce::uint8)juce::jlimit(1, 127, event.velocity)),
                offset);
            held_ = true;
            pitch_ = event.pitch;
        } else if (held_ && event.pitch == pitch_) {
            release(midi, offset);
        }
    }

    bool held_ = false;
    int pitch_ = 0;
};

} // namespace synth
