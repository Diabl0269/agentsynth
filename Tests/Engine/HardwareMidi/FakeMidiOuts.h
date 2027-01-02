#pragma once

// Fake MIDI outputs on a fake clock for the hardware MIDI out tests: what each port was sent, and how often it opened.

#include "AudioEngine/MidiOutPorts.h"
#include <map>
#include <utility>
#include <vector>

namespace synth::test {

using Bytes = std::vector<std::uint8_t>;

struct FakeMidiOuts {
    std::vector<MidiPortRef> plugged{{"a", "Synth A"}, {"b", "Synth B"}};
    std::map<juce::String, std::vector<Bytes>> sent; // by identifier
    std::map<juce::String, int> opens;
    double nowMs = 1000.0;

    MidiOutPorts::Backend backend() {
        return {[this] { return plugged; },
                [this](const MidiPortRef& port) -> MidiOutPorts::Sink {
                    ++opens[port.identifier];
                    return [this, id = port.identifier](const std::uint8_t* data, int size) {
                        sent[id].push_back(Bytes(data, data + size));
                    };
                },
                [this] { return nowMs; }};
    }

    /** What `id` was sent since the last call. */
    std::vector<Bytes> take(const juce::String& id) { return std::exchange(sent[id], {}); }

    /** The notes still sounding after `messages`, as channel * 128 + pitch. */
    static std::vector<int> sounding(const std::vector<Bytes>& messages) {
        std::map<int, int> held;
        for (const auto& m : messages) {
            const int key = (m[0] & 0x0f) * 128 + (m.size() > 1 ? m[1] : 0);
            if ((m[0] & 0xf0) == 0x90 && m[2] > 0)
                ++held[key];
            else if ((m[0] & 0xf0) == 0x80)
                --held[key];
        }
        std::vector<int> left;
        for (const auto& [key, count] : held)
            if (count > 0)
                left.push_back(key);
        return left;
    }
};

} // namespace synth::test
