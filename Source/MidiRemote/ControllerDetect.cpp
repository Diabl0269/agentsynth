// Concern: Detect mode's event -> control mapping (docs/control/midi-remote-ui.md#detect-mode).

#include "MidiRemote/ControllerDetect.h"
#include "Music/NoteNames.h"

#include <algorithm>
#include <juce_audio_basics/juce_audio_basics.h> // juce::MidiMessage::getMidiNoteName

namespace synth::midi {

MessageSpec specFromEvent(const RemoteEvent& event) {
    MessageSpec spec;
    spec.type = static_cast<MessageType>(event.specType);
    spec.channel = event.specChannel;
    spec.number = event.specNumber;
    return spec;
}

bool specMatchesEvent(const MessageSpec& spec, const RemoteEvent& event) {
    if (static_cast<std::uint8_t>(spec.type) != event.specType)
        return false;
    if (spec.channel != 0 && spec.channel != event.specChannel)
        return false;
    return spec.number == event.specNumber;
}

namespace {

bool isPairedCc(const Control& control) {
    return isPairedEncoding(control.encoding) && control.message.type == MessageType::cc;
}

} // namespace

bool controlMatchesEvent(const Control& control, const RemoteEvent& event) {
    if (specMatchesEvent(control.message, event))
        return true;
    return isPairedCc(control) && event.specType == static_cast<std::uint8_t>(MessageType::cc) &&
           (control.message.channel == 0 || control.message.channel == event.specChannel) &&
           event.specNumber == control.message.number + kPairedLsbOffset;
}

bool controlClaimsSpec(const Control& control, const MessageSpec& spec) {
    if (control.message == spec)
        return true;
    return isPairedCc(control) && spec.type == MessageType::cc &&
           (control.message.channel == 0 || spec.channel == control.message.channel) &&
           spec.number == control.message.number + kPairedLsbOffset;
}

const Control* findControlForEvent(const std::vector<Control>& controls, const RemoteEvent& event) {
    for (const auto& control : controls)
        if (controlMatchesEvent(control, event))
            return &control;
    return nullptr;
}

bool foldIntoPairedControl(std::vector<Control>& controls, const DetectedCc& previous, const RemoteEvent& event) {
    if (!previous.valid || event.specType != static_cast<std::uint8_t>(MessageType::cc) ||
        event.specChannel != previous.channel)
        return false;
    const int elapsedMs = static_cast<std::uint16_t>(event.timeMs - previous.timeMs);
    if (elapsedMs > kPairedHalvesWindowMs)
        return false;

    const int incoming = event.specNumber;
    const bool msbFirst = previous.number < kPairedLsbOffset && incoming == previous.number + kPairedLsbOffset;
    const bool lsbFirst = incoming < kPairedLsbOffset && previous.number == incoming + kPairedLsbOffset;
    if (!msbFirst && !lsbFirst)
        return false;

    const auto it = std::find_if(controls.begin(), controls.end(), [&](const Control& c) {
        return c.id == previous.controlId && c.message.type == MessageType::cc && c.encoding == Encoding::abs7;
    });
    if (it == controls.end())
        return false;

    it->encoding = msbFirst ? Encoding::abs14 : Encoding::abs14LsbFirst;
    it->message.number = msbFirst ? previous.number : incoming;
    it->name = detectedControlName(it->message);
    return true;
}

void placeAtNextFreeCell(Control& control, const std::vector<Control>& existing) {
    for (int row = 0;; ++row) {
        for (int col = 0; col < kAutoLayoutColumns; ++col) {
            const bool taken = std::any_of(existing.begin(), existing.end(), [&](const Control& c) {
                return c.layout.col == col && c.layout.row == row;
            });
            if (!taken) {
                control.layout.col = col;
                control.layout.row = row;
                return;
            }
        }
    }
}

bool isDetectCandidate(const RemoteEvent& event) {
    if (event.kind == RemoteEventKind::learnCandidate || event.kind == RemoteEventKind::buttonRelease)
        return false;
    // An osc event carries a snapshot-local id, not an address, so the Detect surface can never name its control.
    const auto type = static_cast<MessageType>(event.specType);
    return type != MessageType::programChange && type != MessageType::osc;
}

juce::String detectedControlName(const MessageSpec& spec) {
    switch (spec.type) {
    case MessageType::note:
        // Same note-name convention SequencerModule uses (C3 = MIDI 60).
        return synth::noteNameWithOctave(spec.number);
    case MessageType::pitchBend:
        return "Pitch Bend";
    case MessageType::channelPressure:
        return "Channel Pressure";
    case MessageType::programChange:
        return "Program " + juce::String(spec.number);
    case MessageType::nrpn:
        return "NRPN " + juce::String(spec.number);
    case MessageType::mmc:
        return "MMC " + juce::String(spec.number);
    case MessageType::cc:
    default:
        return "CC " + juce::String(spec.number);
    }
}

Control makeDetectedControl(const RemoteEvent& event, const std::vector<Control>& existing) {
    Control control;
    control.message = specFromEvent(event);
    control.id = juce::Uuid().toDashedString();
    control.name = detectedControlName(control.message);
    switch (control.message.type) {
    case MessageType::note:
        control.kind = ControlKind::pad;
        break;
    case MessageType::pitchBend:
        control.kind = ControlKind::wheel;
        break;
    case MessageType::mmc:
        // A single discrete command, exactly like a program change -- always a button.
        control.kind = ControlKind::button;
        break;
    case MessageType::nrpn:
        // Detect can only see an NRPN whose address CCs it recognised; its value is a CC 6 / CC 38
        // pair, so the control starts as the 14-bit encoding (the inspector can drop it to CC 6 only).
        control.kind = ControlKind::knob;
        control.encoding = Encoding::abs14;
        break;
    default:
        control.kind = ControlKind::knob;
        break;
    }
    placeAtNextFreeCell(control, existing);
    return control;
}

} // namespace synth::midi
