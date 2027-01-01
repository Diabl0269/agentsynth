// Concern: the switched-off MIDI input list and re-finding a track's saved input among the connected devices.
#include "MidiInputChoices.h"

#include "AudioEngine/CanvasMidiSources.h"

namespace synth {

namespace {
bool isConnected(const juce::String& identifier, const juce::Array<juce::MidiDeviceInfo>& available) {
    for (const auto& device : available)
        if (device.identifier == identifier)
            return true;
    return false;
}
} // namespace

bool MidiInputChoices::matches(const juce::MidiDeviceInfo& entry, const juce::MidiDeviceInfo& device,
                               const juce::Array<juce::MidiDeviceInfo>& available) {
    if (entry.identifier == device.identifier)
        return true;
    // Two devices can share a name: the name only counts once the entry's own device is gone.
    return entry.name.isNotEmpty() && entry.name == device.name && !isConnected(entry.identifier, available);
}

bool MidiInputChoices::isOff(const juce::MidiDeviceInfo& device,
                             const juce::Array<juce::MidiDeviceInfo>& available) const {
    for (const auto& entry : off_)
        if (matches(entry, device, available))
            return true;
    return false;
}

bool MidiInputChoices::setOff(const juce::MidiDeviceInfo& device, bool off,
                              const juce::Array<juce::MidiDeviceInfo>& available) {
    if (off) {
        if (isOff(device, available))
            return false;
        off_.add(device);
        return true;
    }
    bool changed = false;
    for (int i = off_.size(); --i >= 0;)
        if (matches(off_.getReference(i), device, available)) {
            off_.remove(i);
            changed = true;
        }
    return changed;
}

juce::String MidiInputChoices::toJson() const {
    juce::Array<juce::var> list;
    for (const auto& entry : off_) {
        auto* object = new juce::DynamicObject();
        object->setProperty("name", entry.name);
        object->setProperty("identifier", entry.identifier);
        list.add(juce::var(object));
    }
    return juce::JSON::toString(juce::var(list), true);
}

void MidiInputChoices::loadJson(const juce::String& json) {
    off_.clear();
    const auto parsed = juce::JSON::fromString(json);
    if (const auto* list = parsed.getArray())
        for (const auto& item : *list) {
            const auto identifier = item.getProperty("identifier", {}).toString();
            if (identifier.isNotEmpty())
                off_.add({item.getProperty("name", {}).toString(), identifier});
        }
}

MidiInputPlan planMidiInputs(const juce::Array<juce::MidiDeviceInfo>& available,
                             const juce::Array<juce::MidiDeviceInfo>& open, const MidiInputChoices& choices,
                             const std::function<bool(const juce::String&)>& wanted, bool closeUnplugged) {
    juce::StringArray openIds;
    for (const auto& device : open)
        openIds.add(device.identifier);

    MidiInputPlan plan;
    for (const auto& device : available)
        if (!openIds.contains(device.identifier) && wanted(device.identifier) && !choices.isOff(device, available)) {
            plan.open.add(device);
            openIds.add(device.identifier); // a driver that lists a device twice still opens it once
        }
    for (const auto& device : open)
        if ((closeUnplugged && !isConnected(device.identifier, available)) || choices.isOff(device, available))
            plan.close.add(device.identifier);
    return plan;
}

juce::String resolveMidiInputId(const juce::String& storedId, const juce::String& storedName,
                                const juce::Array<juce::MidiDeviceInfo>& available) {
    if (storedId.isEmpty() || canvasMidiSourceUuid(storedId).isNotEmpty() || isConnected(storedId, available))
        return storedId;
    juce::String found;
    for (const auto& device : available)
        if (storedName.isNotEmpty() && device.name == storedName) {
            if (found.isNotEmpty())
                return storedId; // two of them: no telling which one the track meant
            found = device.identifier;
        }
    return found.isNotEmpty() ? found : storedId;
}

} // namespace synth
