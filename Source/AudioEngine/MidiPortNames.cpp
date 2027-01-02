// Concern: what a MIDI port's name says (editor-only, remembered port, the input beside an output).
#include "AudioEngine/MidiPortNames.h"

#include <algorithm>

namespace synth {

bool isEditorOnlyMidiPort(const juce::String& name) {
    juce::StringArray words;
    words.addTokens(name, " \t()[]", "");
    words.removeEmptyStrings();
    return !words.isEmpty() && words[words.size() - 1].equalsIgnoreCase("VST");
}

void stripEditorOnlyMidiPorts(juce::XmlElement& deviceSetup) {
    for (auto* child = deviceSetup.getFirstChildElement(); child != nullptr;) {
        auto* next = child->getNextElement();
        if (child->hasTagName("MIDIINPUT") && isEditorOnlyMidiPort(child->getStringAttribute("name")))
            deviceSetup.removeChildElement(child, true);
        child = next;
    }
    if (isEditorOnlyMidiPort(deviceSetup.getStringAttribute("defaultMidiOutput"))) {
        deviceSetup.removeAttribute("defaultMidiOutput");
        deviceSetup.removeAttribute("defaultMidiOutputDevice");
    }
}

std::optional<MidiPortRef> resolveMidiPort(const std::vector<MidiPortRef>& available, const MidiPortRef& wanted) {
    if (wanted.isEmpty())
        return std::nullopt;
    for (const auto& port : available)
        if (wanted.identifier.isNotEmpty() && port.identifier == wanted.identifier)
            return port;
    for (const auto& port : available)
        if (wanted.name.isNotEmpty() && port.name == wanted.name)
            return port;
    return std::nullopt;
}

namespace {
// Windows calls a device's further ports "MIDIIN2 (Name)" and "MIDIOUT2 (Name)"; others end a port's name in "In" or
// "Out". Both halves of one port come out equal.
juce::String deviceKey(const juce::String& name) {
    auto key = name.trim().toLowerCase();
    for (const auto* prefix : {"midiin", "midiout"}) {
        if (!key.startsWith(prefix))
            continue;
        const auto rest = key.substring(juce::String(prefix).length());
        const auto number = rest.upToFirstOccurrenceOf("(", false, false).trim();
        if (rest.containsChar('(') && number.containsOnly("0123456789"))
            return rest.fromFirstOccurrenceOf("(", false, false).upToLastOccurrenceOf(")", false, false).trim() + "#" +
                   number;
    }
    for (const auto* suffix : {" input", " output", " in", " out"})
        if (key.endsWith(suffix))
            return key.dropLastCharacters(juce::String(suffix).length()).trim();
    return key;
}

std::vector<int> portsWithKey(const std::vector<MidiPortRef>& ports, const juce::String& key) {
    std::vector<int> found;
    for (int i = 0; i < (int)ports.size(); ++i)
        if (deviceKey(ports[(std::size_t)i].name) == key)
            found.push_back(i);
    return found;
}
} // namespace

std::vector<int> inputsPairedWithOutput(const MidiPortRef& output, const std::vector<MidiPortRef>& outputs,
                                        const std::vector<MidiPortRef>& inputs) {
    const auto key = deviceKey(output.name);
    if (key.isEmpty())
        return {};
    const auto sameIn = portsWithKey(inputs, key);
    const auto sameOut = portsWithKey(outputs, key);
    if (sameIn.size() != sameOut.size())
        return sameIn;
    for (std::size_t i = 0; i < sameOut.size(); ++i)
        if (outputs[(std::size_t)sameOut[i]].identifier == output.identifier)
            return {sameIn[i]};
    return sameIn;
}

} // namespace synth
