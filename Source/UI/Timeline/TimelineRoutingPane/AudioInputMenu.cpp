// Concern: the audio track Input row's words and menu (pure; see AudioInputMenu.h).
#include "UI/Timeline/TimelineRoutingPane/AudioInputMenu.h"
#include "AudioEngine/DeviceInputEnable.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/MenuSwitchRow.h"

namespace synth::ui {

namespace {
using Ids = AudioInputMenuIds;
using Kind = synth::AudioInputChoice::Kind;

juce::String dot() { return juce::String::fromUTF8(" \xC2\xB7 "); }

juce::String inputName(int first, int count) {
    return count > 1 ? "In " + juce::String(first + 1) + " + " + juce::String(first + 2)
                     : "In " + juce::String(first + 1);
}

// "Vocal mic (In 1)" for a named input, plain "In 1" otherwise.
juce::String namedInputLabel(const juce::String& name, int first, int count) {
    return name.isNotEmpty() ? name + " (" + inputName(first, count) + ")" : inputName(first, count);
}

// The inputs the menu lists: the device's own (capped at the model's range), or what the host passes in.
int listedInputs(const synth::AudioInputStatus& status) {
    const int count = status.hosted ? status.activeInputs : status.deviceInputs;
    return juce::jlimit(0, synth::AudioInputChoice::kMaxChannel, count);
}

juce::String deviceLabel(const synth::AudioInputStatus& status) {
    if (status.hosted)
        return "Host input";
    return status.deviceName.isNotEmpty() ? status.deviceName : juce::String("Audio input");
}

bool pickedOnOtherDevice(const synth::AudioInputChoice& choice, const synth::AudioInputStatus& status) {
    return !status.hosted && choice.inputName.isEmpty() && choice.deviceName.isNotEmpty() &&
           status.deviceName.isNotEmpty() && choice.deviceName != status.deviceName;
}

bool isTicked(const synth::AudioInputChoice& choice, const synth::AudioInputStatus& status, int first, int count) {
    if (choice.kind != Kind::Device)
        return false;
    const auto resolved = synth::resolveAudioInput(choice, status);
    return resolved.connected && resolved.firstChannel == first && resolved.numChannels == count;
}

// What a greyed input row says, so a grey row is never a mystery.
juce::String offWords() { return " (off)"; }

bool allActive(const synth::AudioInputStatus& status, int first, int count) {
    for (int channel = first; channel < first + count; ++channel)
        if (!status.isChannelActive(channel))
            return false;
    return true;
}

// Whether an input of `count` jacks from `first` gets a switch: the engine only turns on the device's first jacks.
bool canSwitch(const AudioInputSwitches* switches, const synth::AudioInputStatus& status, int first, int count) {
    return switches != nullptr && !status.hosted && first + count <= synth::kMaxEnabledDeviceInputs;
}

// The choice is this input, on or off: a switch row keeps the tick while its input is turned off.
bool isPicked(const synth::AudioInputChoice& choice, const synth::AudioInputStatus& status, int first, int count) {
    if (choice.kind != Kind::Device || pickedOnOtherDevice(choice, status))
        return false;
    const auto resolved = synth::resolveAudioInput(choice, status);
    return !resolved.nameMissing && resolved.firstChannel == first && resolved.numChannels == count;
}

// Reads and flips through `switches`; an interface that is no longer the one the menu listed makes it unavailable.
synth::ui::MenuSwitch inputSwitch(const AudioInputSwitches& switches, const synth::AudioInputStatus& status, int first,
                                  int count) {
    MenuSwitch control;
    control.read = [read = switches.status, device = status.deviceName, first, count] {
        const auto now = read();
        MenuSwitchState state;
        state.available = now.deviceName == device && first + count <= listedInputs(now);
        state.on = state.available && allActive(now, first, count);
        state.pickable = state.on;
        return state;
    };
    control.flip = [set = switches.set, first, count](bool on) { set(first, count, on); };
    control.tooltip = "Use this input for recording and monitoring";
    return control;
}

void addInputRow(juce::PopupMenu& menu, int itemId, int first, int count, const synth::AudioInputChoice& choice,
                 const synth::AudioInputStatus& status, const AudioInputSwitches* switches) {
    const auto name = namedInputLabel(status.nameOfInput(first, count), first, count);
    if (canSwitch(switches, status, first, count)) {
        addMenuSwitchRow(menu, itemId, name, isPicked(choice, status, first, count),
                         inputSwitch(*switches, status, first, count));
        return;
    }
    const bool on = allActive(status, first, count);
    menu.addItem(itemId, name + (on ? "" : offWords()), on, isTicked(choice, status, first, count));
}

// "Turn on ... inputs". With switches the menu stays open, so the row greys itself once nothing is off.
void addTurnOnRow(juce::PopupMenu& menu, const juce::String& text, const synth::AudioInputStatus& status,
                  const AudioInputSwitches* switches) {
    if (switches == nullptr) {
        menu.addItem(Ids::kTurnOnInputs, text);
        return;
    }
    MenuSwitch control;
    control.showSwitch = false;
    control.blockedTip = "Every input is already on";
    control.read = [read = switches->status, device = status.deviceName] {
        const auto now = read();
        MenuSwitchState state;
        state.available = now.deviceName == device && listedInputs(now) > 0;
        state.pickable =
            state.available && !allActive(now, 0, juce::jmin(listedInputs(now), synth::kMaxEnabledDeviceInputs));
        return state;
    };
    addMenuSwitchRow(menu, Ids::kTurnOnInputs, text, false, std::move(control));
}

void addDeviceInputs(juce::PopupMenu& menu, const synth::AudioInputChoice& choice,
                     const synth::AudioInputStatus& status, const AudioInputSwitches* switches) {
    const int inputs = listedInputs(status);
    if (inputs == 0) {
        menu.addItem(-1, status.hosted ? "The host passes no inputs to this plugin" : "No audio input device found",
                     false, false);
        return;
    }
    const bool allOff = !status.hosted && status.activeInputs == 0;
    if (allOff) {
        // With switches the rows below say it themselves, and stay true while the menu is open.
        if (switches == nullptr)
            menu.addItem(-1, "The inputs of " + deviceLabel(status) + " are turned off.", false, false);
        addTurnOnRow(menu, "Turn on its inputs", status, switches);
        if (switches == nullptr)
            return;
    }
    menu.addSectionHeader("Mono" + dot() + deviceLabel(status));
    // The way out of the greyed rows sits right under the header, where they are, not after the Stereo section.
    if (!allOff && !status.hosted && !allActive(status, 0, inputs))
        addTurnOnRow(menu, "Turn on all its inputs", status, switches);
    for (int channel = 0; channel < inputs; ++channel)
        addInputRow(menu, Ids::kFirstMono + channel, channel, 1, choice, status, switches);
    if (inputs >= 2) {
        menu.addSectionHeader("Stereo" + dot() + deviceLabel(status));
        for (int first = 0; first + 1 < inputs; first += 2)
            addInputRow(menu, Ids::kFirstStereo + first, first, 2, choice, status, switches);
    }
}

// Whether the track's choice is already a ticked switch row, so it needs no extra entry while turned off.
bool hasSwitchRow(const AudioInputSwitches* switches, const synth::AudioInputChoice& choice,
                  const synth::AudioInputStatus& status) {
    const int inputs = listedInputs(status);
    for (int channel = 0; channel < inputs; ++channel)
        if (canSwitch(switches, status, channel, 1) && isPicked(choice, status, channel, 1))
            return true;
    for (int first = 0; first + 1 < inputs; first += 2)
        if (canSwitch(switches, status, first, 2) && isPicked(choice, status, first, 2))
            return true;
    return false;
}

const AudioInputTrackSource* findSource(const std::vector<AudioInputTrackSource>& sources, synth::TrackId id) {
    for (const auto& source : sources)
        if (source.id == id)
            return &source;
    return nullptr;
}

AudioInputRowText describeTrackInput(const synth::AudioInputChoice& choice,
                                     const std::vector<AudioInputTrackSource>& sources) {
    AudioInputRowText row;
    const auto* source = findSource(sources, choice.sourceTrack);
    row.warning = !synth::isTrackInputConnected(choice, {source != nullptr, source != nullptr && source->hasChannel});
    if (source == nullptr) {
        row.text = "(track removed)";
        row.note = "The track this one recorded is gone. Pick another input to record again.";
    } else if (!source->hasChannel) {
        row.text = source->name + " (no mixer channel)";
        row.note = source->name + " does not reach a mixer channel, so there is nothing to record from it.";
    } else {
        row.text = source->name;
    }
    return row;
}

void addTrackSources(juce::PopupMenu& menu, const synth::AudioInputChoice& choice,
                     const std::vector<AudioInputTrackSource>& sources) {
    juce::PopupMenu sub;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        const auto& source = sources[i];
        sub.addItem(Ids::kFirstTrack + (int)i, source.hasChannel ? source.name : source.name + " (no mixer channel)",
                    source.hasChannel, choice.kind == Kind::Track && choice.sourceTrack == source.id);
    }
    menu.addSubMenu(sources.empty() ? "Another track (no other tracks)" : "Another track", sub, !sources.empty(),
                    nullptr, choice.kind == Kind::Track);
}
} // namespace

std::vector<AudioInputTrackSource> listAudioInputTrackSources(const synth::TimelineDoc& doc, synth::TrackId target,
                                                              const std::function<bool(synth::TrackId)>& hasChannel) {
    std::vector<AudioInputTrackSource> sources;
    for (const auto& track : doc.getTracks())
        if (track.id != target && track.kind != synth::TrackKind::Automation)
            sources.push_back({track.id, track.name, hasChannel && hasChannel(track.id)});
    return sources;
}

AudioInputRowText describeAudioInput(const synth::AudioInputChoice& choice, const synth::AudioInputStatus& status,
                                     const std::vector<AudioInputTrackSource>& sources) {
    AudioInputRowText row;
    if (choice.kind == Kind::None) {
        row.text = "No input";
        row.muted = true;
        return row;
    }
    if (choice.kind == Kind::WholeMix) {
        row.text = "Whole mix";
        return row;
    }
    if (choice.kind == Kind::Track)
        return describeTrackInput(choice, sources);
    const auto resolved = synth::resolveAudioInput(choice, status);
    if (resolved.nameMissing) {
        row.text = choice.inputName + " (not on this interface)";
        row.warning = true;
        row.note = "This track records and plays nothing until you pick one of this interface's inputs here.";
        return row;
    }
    const auto name = choice.inputName.isNotEmpty()
                          ? namedInputLabel(choice.inputName, resolved.firstChannel, resolved.numChannels)
                          : inputName(resolved.firstChannel, resolved.numChannels);
    if (pickedOnOtherDevice(choice, status)) {
        row.text = name + " (" + choice.deviceName + " not connected)";
        row.warning = true;
        row.note = "This track records and plays nothing until " + choice.deviceName + " is connected.";
        return row;
    }
    if (!synth::isAudioInputConnected(choice, status)) {
        row.text = name + " (turned off)";
        row.warning = true;
        row.note = status.hosted ? juce::String("The host does not pass this input to the plugin.")
                                 : juce::String("This input is turned off. Turn it on from this menu or in Audio "
                                                "settings.");
        return row;
    }
    row.text = choice.inputName.isNotEmpty() || resolved.numChannels > 1 ? name : name + " (mono)";
    return row;
}

juce::PopupMenu buildVoiceInputMenu(const synth::AudioInputChoice& choice, const synth::AudioInputStatus& status,
                                    const AudioInputSwitches* switches) {
    juce::PopupMenu menu;
    menu.addItem(Ids::kNoInput, "No input", true, choice.kind == Kind::None);
    menu.addSeparator();
    addDeviceInputs(menu, choice, status, switches);
    if (choice.kind == Kind::Device && !synth::isAudioInputConnected(choice, status) &&
        !hasSwitchRow(switches, choice, status))
        menu.addItem(Ids::kNotConnected, describeAudioInput(choice, status).text, true, true);
    if (!status.hosted) {
        menu.addSeparator();
        menu.addItem(Ids::kAudioSettings, "Audio settings...");
    }
    return menu;
}

juce::PopupMenu buildAudioInputMenu(const synth::AudioInputChoice& choice, const synth::AudioInputStatus& status,
                                    const std::vector<AudioInputTrackSource>& sources,
                                    const AudioInputSwitches* switches) {
    juce::PopupMenu menu;
    menu.addItem(Ids::kNoInput, "No input", true, choice.kind == Kind::None);
    menu.addSeparator();
    addDeviceInputs(menu, choice, status, switches);
    // The track's own choice stays on the menu, ticked, while it cannot be picked from the list above.
    if (choice.kind == Kind::Device && !synth::isAudioInputConnected(choice, status) &&
        !hasSwitchRow(switches, choice, status))
        menu.addItem(Ids::kNotConnected, describeAudioInput(choice, status).text, true, true);
    menu.addSeparator();
    addTrackSources(menu, choice, sources);
    // A source deleted since the pick stays on the menu, ticked, like a device that is not connected.
    if (choice.kind == Kind::Track && findSource(sources, choice.sourceTrack) == nullptr)
        menu.addItem(Ids::kTrackRemoved, describeAudioInput(choice, status, sources).text, true, true);
    menu.addSeparator();
    menu.addItem(Ids::kWholeMix, "Whole mix", true, choice.kind == Kind::WholeMix);
    if (!status.hosted) {
        menu.addSeparator();
        menu.addItem(Ids::kAudioSettings, "Audio settings...");
    }
    return menu;
}

AudioInputMenuAction resolveAudioInputMenuChoice(int menuId, const synth::AudioInputStatus& status,
                                                 const std::vector<AudioInputTrackSource>& sources) {
    AudioInputMenuAction action;
    const int inputs = listedInputs(status);
    auto pick = [&](int first, int count) {
        if (!allActive(status, first, count))
            return;
        action.kind = AudioInputMenuAction::Kind::Pick;
        action.choice.kind = Kind::Device;
        action.choice.firstChannel = first;
        action.choice.numChannels = count;
        action.choice.deviceName = status.hosted ? juce::String() : status.deviceName;
        action.choice.inputName = status.hosted ? juce::String() : status.nameOfInput(first, count);
    };
    if (menuId == Ids::kNoInput || menuId == Ids::kWholeMix) {
        action.kind = AudioInputMenuAction::Kind::Pick;
        action.choice.kind = menuId == Ids::kNoInput ? Kind::None : Kind::WholeMix;
    } else if (menuId == Ids::kTurnOnInputs && !status.hosted) {
        action.kind = AudioInputMenuAction::Kind::TurnOnInputs;
    } else if (menuId == Ids::kAudioSettings && !status.hosted) {
        action.kind = AudioInputMenuAction::Kind::OpenAudioSettings;
    } else if (menuId >= Ids::kFirstTrack && menuId < Ids::kFirstTrack + (int)sources.size()) {
        const auto& source = sources[(std::size_t)(menuId - Ids::kFirstTrack)];
        if (source.hasChannel) {
            action.kind = AudioInputMenuAction::Kind::Pick;
            action.choice.kind = Kind::Track;
            action.choice.sourceTrack = source.id;
        }
    } else if (menuId >= Ids::kFirstMono && menuId < Ids::kFirstMono + inputs) {
        pick(menuId - Ids::kFirstMono, 1);
    } else if (menuId >= Ids::kFirstStereo && menuId + 1 < Ids::kFirstStereo + inputs &&
               (menuId - Ids::kFirstStereo) % 2 == 0) {
        pick(menuId - Ids::kFirstStereo, 2);
    }
    return action;
}

} // namespace synth::ui
