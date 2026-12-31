#pragma once

// The app's MIDI clock output: the transport's clock, Start, Continue, Song Position and Stop sent to the hardware
// MIDI outputs the user switched "Send clock" on for (docs/control/midi-clock.md).
//
// Threads. The audio thread asks the generator for the block's events and pushes them, each with the wall-clock time
// it should leave at, into one lock-free ring (onBlock, never allocates, locks or logs). A dedicated sender thread
// queues each for every open port at its time plus that port's offset, and writes it when that comes. The message
// thread opens and closes the ports. A hosted plugin never calls onBlock: the host owns the clock.

#include "AudioEngine/SpscRing.h"
#include "Transport/MidiClockGenerator.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <juce_audio_devices/juce_audio_devices.h>
#include <memory>
#include <vector>

namespace synth {

/** A MIDI output device the clock goes to. */
struct MidiClockPort {
    juce::String identifier;
    juce::String name;
    int offsetMs = 0; // sent this much later than the audio is heard; negative is earlier
    /** The same device; the offset is not part of which port it is. */
    bool operator==(const MidiClockPort& other) const { return identifier == other.identifier && name == other.name; }
};

class MidiClockOut final : private juce::Thread {
public:
    /** Writes one MIDI message (1 to 3 bytes) to a port. */
    using Sink = std::function<void(const std::uint8_t* data, int size)>;
    /** Opens a port and returns its writer, or an empty function when it cannot be opened. A test hands in a fake. */
    using Opener = std::function<Sink(const MidiClockPort&)>;

    MidiClockOut();
    explicit MidiClockOut(Opener opener);
    ~MidiClockOut() override;

    // -- Message thread --------------------------------------------------------------------------------------------
    /** Sends clock to exactly these ports, each with its offset: opens the new ones (a port that fails stays listed and
     * is retried on the next call), closes the others after a Stop so a synth that was following does not keep running.
     */
    void setPorts(const std::vector<MidiClockPort>& ports);
    /** Retries every port that could not be opened and reopens the rest (a device was plugged in or out). */
    void reopen();
    /** Ports currently opened. */
    int numOpenPorts() const noexcept { return openCount_.load(std::memory_order_acquire); }

    // -- Audio thread ----------------------------------------------------------------------------------------------
    /** Generates this block's clock events and queues them. `wallMs` is juce::Time::getMillisecondCounterHiRes() at
     *  the start of the device callback, `sampleOffset` where `block` starts inside that callback, and `latencyMs` how
     *  long after the callback the block is heard. */
    void onBlock(const BlockTimeInfo& block, double wallMs, int sampleOffset, double latencyMs) noexcept;

private:
    struct Slot {
        double dueMs = 0.0;     // when the block it belongs to is heard
        double latencyMs = 0.0; // how early a port may be: not before the audio callback
        std::uint8_t data[3] = {0, 0, 0};
        std::uint8_t size = 1;
    };
    struct OpenPort {
        explicit OpenPort(Sink s)
            : sink(std::move(s)) {
            queue.reserve(64);
        }
        const Sink sink;
        std::atomic<int> offsetMs{0};
        juce::CriticalSection sendLock; // sender and message thread: nothing is sent once `closed`
        bool closed = false;
        std::vector<Slot> queue; // sender thread; due times carry the offset
    };
    struct Entry {
        MidiClockPort port;
        std::shared_ptr<OpenPort> open; // null when it could not be opened
    };
    using OpenList = std::vector<std::shared_ptr<OpenPort>>;

    void run() override;
    void publish();
    static Sink openReal(const MidiClockPort& port);

    Opener opener_;
    std::vector<Entry> entries_; // message thread
    juce::CriticalSection openLock_;
    std::shared_ptr<const OpenList> open_ = std::make_shared<const OpenList>();
    std::atomic<int> openCount_{0};
    std::atomic<bool> resync_{false};

    MidiClockGenerator generator_; // audio thread
    bool wasActive_ = false;       // audio thread
    std::array<MidiClockEvent, MidiClockGenerator::kMaxEventsPerBlock> scratch_{};
    SpscRing<Slot> ring_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiClockOut)
};

} // namespace synth
