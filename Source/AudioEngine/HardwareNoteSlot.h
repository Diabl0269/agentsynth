#pragma once

// Where one Hardware module leaves a block's MIDI for the engine to send (docs/control/hardware-midi-out.md). Modules
// render in parallel, so none of them touches the sender: each writes only its own slot, and the engine empties them
// all once the graph is done. Everything here is the render's alone except `ownInputs`.

#include <array>
#include <atomic>
#include <cstdint>

namespace synth {

class MidiInputSources;

struct HardwareNoteSlot {
    static constexpr int kCapacity = 1024;

    struct Event {
        int sample = 0; // from the start of the pass
        std::uint8_t data[3] = {0, 0, 0};
        std::uint8_t size = 0;
    };

    // Set before the graph renders.
    bool sending = false;         // this pass reaches the hardware; otherwise the module has nothing to do
    std::uint32_t generation = 0; // a new one: whatever the module was holding has been let go already
    double nowMs = 0.0;           // wall time of the device callback
    double windowMs = 0.0;        // how long ago a live message in this block can have arrived
    const MidiInputSources* inputs = nullptr;
    std::atomic<std::uint32_t> ownInputs{0}; // message thread writes: the input sources of the module's own device

    // Set by the module.
    bool rendered = false;
    bool overflowed = false;
    int count = 0;
    std::array<Event, kCapacity> events;

    void add(int sample, const std::uint8_t* data, int size) noexcept {
        if (count >= kCapacity) {
            overflowed = true;
            return;
        }
        auto& event = events[(std::size_t)count++];
        event.sample = sample;
        event.size = (std::uint8_t)size;
        for (int i = 0; i < size; ++i)
            event.data[i] = data[i];
    }

    bool renderedLastPass = false; // the engine's
};

/** What a Hardware module tells the engine; the module keeps only a weak reference. */
class HardwareMidiLink {
public:
    virtual ~HardwareMidiLink() = default;
    /** The module's port was chosen again. */
    virtual void portChosen() = 0;
    /** The module (its instance serial) is being deleted: whatever it holds is let go now. Message thread. */
    virtual void moduleGone(std::uint64_t module) = 0;
};

} // namespace synth
