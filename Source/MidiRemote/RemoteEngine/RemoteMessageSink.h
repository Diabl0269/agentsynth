#pragma once

// The one seam AudioEngine gains for MIDI Remote (docs/control/midi-remote.md#the-engine). Deliberately a
// small interface in its own header so Source/AudioEngine/ depends on *this* and never on
// RemoteEngine.h — the engine, its snapshot machinery and the whole MidiRemote model stay out of
// the audio engine's translation units.
//
// THREADING: handleMessage is called on a MIDI driver thread (standalone, one thread per open
// juce::MidiInput, several of which may run concurrently) or on the audio thread (HostMode::Hosted,
// per message from processHostBlock's input buffer). Implementations must be lock-free,
// allocation-free and logging-free. See Source/CLAUDE.md's MIDI-path tripwire.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <cstdint>

namespace synth::midi {

/** What became of a message offered by a port that a surface shares with the engine. */
enum class SinkOutcome : std::uint8_t {
    ignored,         // not a message, or not a source, the engine routes
    learning,        // a learn is armed and has seen it
    mapped,          // one of the user's own assignments took it
    mappedAndPassed, // the same, and its profile also passes mapped messages to the patch
    unmapped         // nothing the user assigned is on this control
};

/** Consulted by AudioEngine::handleIncomingMidiMessage *before* the MidiMessageCollector push and
 *  the ExternalMidiModule fan-out. */
class RemoteMessageSink {
public:
    virtual ~RemoteMessageSink() = default;

    /** MIDI/AUDIO THREAD. Returns true if the message was consumed by the remote engine, in which
     *  case the caller must not forward it anywhere else
     * (docs/control/midi-remote.md#are-mapped-messages-consumed-or-also-forwarded-to-the-graph). A profile with
     *  passMapped == true applies the message and still returns false. `sourceKey` is the
     *  juce::MidiInput device *identifier* (standalone) or kHostSourceKey (hosted). */
    virtual bool handleMessage(const juce::String& sourceKey, const juce::MidiMessage& message) noexcept = 0;

    /** MIDI THREAD. handleMessage() for a port shared with a surface's automatic jobs, telling why. With
     *  `skipFollowing`, a control that only follows the selection (the focus bank) counts as unmapped. */
    virtual SinkOutcome offerMessage(const juce::String& sourceKey, const juce::MidiMessage& message,
                                     bool skipFollowing) noexcept {
        juce::ignoreUnused(skipFollowing);
        return handleMessage(sourceKey, message) ? SinkOutcome::mapped : SinkOutcome::unmapped;
    }
};

/** The single pseudo-controller source key in HostMode::Hosted
 * (docs/control/midi-remote.md#the-plugin-build-vst3au-inside-a-host). A function-local static, never a temporary:
 * constructing a juce::String on the MIDI path would allocate. */
const juce::String& hostSourceKey() noexcept;

} // namespace synth::midi
