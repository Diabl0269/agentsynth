// Concern: the saved MIDI clock ports (parse, format, switch one on or off).
#include "AudioEngine/MidiClockPorts.h"

#include <algorithm>

namespace synth {

std::vector<MidiClockPort> parseMidiClockPorts(const juce::String& text) {
    std::vector<MidiClockPort> ports;
    const auto parsed = juce::JSON::parse(text);
    if (const auto* list = parsed.getArray())
        for (const auto& item : *list)
            if (item.isObject()) {
                MidiClockPort port{item.getProperty("id", {}).toString(), item.getProperty("name", {}).toString()};
                if (port.identifier.isNotEmpty() || port.name.isNotEmpty())
                    ports.push_back(std::move(port));
            }
    return ports;
}

juce::String formatMidiClockPorts(const std::vector<MidiClockPort>& ports) {
    juce::Array<juce::var> list;
    for (const auto& port : ports) {
        auto* object = new juce::DynamicObject();
        object->setProperty("id", port.identifier);
        object->setProperty("name", port.name);
        list.add(juce::var(object));
    }
    return juce::JSON::toString(juce::var(list), true);
}

bool midiClockPortOn(const std::vector<MidiClockPort>& saved, const juce::String& identifier,
                     const juce::String& name) {
    return std::any_of(saved.begin(), saved.end(), [&](const MidiClockPort& port) {
        return port.identifier == identifier || (name.isNotEmpty() && port.name == name);
    });
}

std::vector<MidiClockPort> withMidiClockPort(std::vector<MidiClockPort> saved, const juce::String& identifier,
                                             const juce::String& name, bool on) {
    saved.erase(std::remove_if(saved.begin(), saved.end(),
                               [&](const MidiClockPort& port) {
                                   return port.identifier == identifier || (name.isNotEmpty() && port.name == name);
                               }),
                saved.end());
    if (on)
        saved.push_back({identifier, name});
    return saved;
}

} // namespace synth
