#pragma once

// What one open MIDI output keeps (MidiOutPorts.cpp, MidiOutPortsOpen.cpp only). Every field is under its owner's lock.

#include "AudioEngine/MidiOutPorts.h"
#include <bitset>

namespace synth {

struct MidiOutPorts::Port {
    using Holders = std::bitset<(std::size_t)MidiOutPorts::kMaxSources>;
    struct Key {
        Holders holders;
        std::uint8_t noteOns = 0; // sent since nobody held it
    };

    MidiPortRef ref; // the device that was opened
    Sink sink;
    bool wantsClock = false;
    int offsetMs = 0;
    std::vector<Event> clock; // due times carry the offset
    std::vector<Event> notes; // by due time, equal times in the order they came
    std::array<Key, 16 * 128> keys;
    std::array<Holders, 16> pedals;
};

struct MidiOutPorts::Wish {
    MidiPortRef ref;
    bool clock = false;
    int offsetMs = 0;
    std::vector<int> sources;
    std::shared_ptr<Port> port;
};

} // namespace synth
