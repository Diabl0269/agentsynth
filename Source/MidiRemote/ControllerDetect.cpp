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

    const bool hasMessageName = it->name == detectedControlName(it->message); // a type's "Fader 1" is kept
    it->encoding = msbFirst ? Encoding::abs14 : Encoding::abs14LsbFirst;
    it->message.number = msbFirst ? previous.number : incoming;
    if (hasMessageName)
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

void placeInKindRow(Control& control, const std::vector<Control>& existing) {
    int kindRow = -1;
    int lastRow = -1;
    for (const auto& c : existing) {
        if (c.id == control.id)
            continue;
        lastRow = std::max(lastRow, c.layout.row);
        if (c.kind == control.kind)
            kindRow = std::max(kindRow, c.layout.row);
    }
    if (kindRow >= 0) {
        int nextCol = 0;
        for (const auto& c : existing)
            if (c.id != control.id && c.layout.row == kindRow)
                nextCol = std::max(nextCol, c.layout.col + 1);
        if (nextCol < kAutoLayoutColumns) {
            control.layout.col = nextCol;
            control.layout.row = kindRow;
            return;
        }
    }
    control.layout.col = 0;
    for (int row = 0; row <= lastRow + 1; ++row) {
        const bool empty = std::none_of(existing.begin(), existing.end(),
                                        [&](const Control& c) { return c.id != control.id && c.layout.row == row; });
        if (empty) {
            control.layout.row = row;
            return;
        }
    }
}

namespace {
juce::String kindWord(ControlKind kind) {
    switch (kind) {
    case ControlKind::fader:
        return "Fader";
    case ControlKind::button:
        return "Button";
    case ControlKind::pad:
        return "Pad";
    case ControlKind::encoder:
        return "Encoder";
    case ControlKind::wheel:
        return "Wheel";
    case ControlKind::knob:
    default:
        return "Knob";
    }
}
} // namespace

juce::String numberedControlName(ControlKind kind, const std::vector<Control>& existing) {
    for (int n = 1;; ++n) {
        const auto name = kindWord(kind) + " " + juce::String(n);
        if (std::none_of(existing.begin(), existing.end(), [&](const Control& c) { return c.name == name; }))
            return name;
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

Control makeDetectedControl(const RemoteEvent& event, const std::vector<Control>& existing,
                            std::optional<ControlKind> chosenKind) {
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
        control.kind = ControlKind::button;
        break;
    case MessageType::nrpn:
        control.kind = ControlKind::knob;
        control.encoding = Encoding::abs14; // two data-entry bytes form one value
        break;
    case MessageType::cc:
        control.kind = isButtonValue(event.rawValue) ? ControlKind::button : ControlKind::knob;
        break;
    default:
        control.kind = ControlKind::knob;
        break;
    }
    if (chosenKind.has_value()) {
        control.kind = *chosenKind;
        control.name = numberedControlName(*chosenKind, existing);
    }
    placeInKindRow(control, existing);
    return control;
}

} // namespace synth::midi
