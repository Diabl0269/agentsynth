#pragma once

// The one owner of the app's hardware MIDI outputs: the clock (MidiClockOut) and the notes of every Hardware module
// leave through here, so a port both use is opened once (docs/control/hardware-midi-out.md).
//
// Threads. The audio thread pushes timed events into two lock-free rings and reads one atomic generation per note
// source; it never takes `lock_`. The sender thread moves the rings into per-port queues and writes each message when
// it is due. Everything else may be called with no audio running: a release sends what is owed before it returns.
//
// No note may hang. The held table lives here, beside the port, because this is the only place that knows what was
// really sent. Releasing a source bumps its generation, so nothing it queued earlier can sound a note afterwards.

#include "AudioEngine/MidiPortNames.h"
#include "AudioEngine/SpscRing.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <juce_audio_devices/juce_audio_devices.h>
#include <memory>
#include <vector>

namespace synth {

class MidiOutPorts final : private juce::Thread {
public:
    /** Writes one MIDI message (1 to 3 bytes) to a port. */
    using Sink = std::function<void(const std::uint8_t* data, int size)>;
    /** The system's MIDI outputs; a test hands in a fake. */
    struct Backend {
        /** The outputs there are now. Empty function: every port asked for is tried as it is. */
        std::function<std::vector<MidiPortRef>()> available;
        /** Opens a port, or returns an empty function when it cannot be opened. */
        std::function<Sink(const MidiPortRef&)> open;
        /** A test's clock. With one set no sender thread runs: the test calls serviceForTest(). */
        std::function<double()> testClock;
    };
    /** A port the clock goes to. */
    struct ClockPort {
        MidiPortRef port;
        int offsetMs = 0;
    };

    static constexpr int kMaxSources = 256;

    explicit MidiOutPorts(Backend backend);
    ~MidiOutPorts() override;
    static Backend systemBackend();

    // -- Message thread --------------------------------------------------------------------------------------------
    std::vector<MidiPortRef> availablePorts() const;
    /** Sends clock to exactly these ports. A port that loses only its clock gets a Stop and stays open for notes. */
    void setClockPorts(std::vector<ClockPort> ports);
    /** Opens every clock port afresh, and retries the ones that could not be opened. */
    void reopenClockPorts();
    /** Starts note source `source` (0 to kMaxSources - 1) on a port; its notes go nowhere until that port is there. A
     *  source that changes port releases what it holds on the old one. */
    void setNotePort(int source, const MidiPortRef& port);
    /** Closes ports that have gone and opens wanted ones that came back; any other port is not touched. */
    void devicesChanged();
    bool isNotePortOpen(int source) const;

    // -- Any thread but the audio thread ---------------------------------------------------------------------------
    /** Lets go of every note and pedal `source` holds, now, and drops what it still had queued. */
    void releaseSource(int source);
    void releaseAllSources();
    /** Releases `source` for good: nothing it sends is taken until setNotePort() starts it again. Its port closes on
     *  the next change of ports. */
    void retireSource(int source);

    // -- Audio thread ----------------------------------------------------------------------------------------------
    int numClockPorts() const noexcept { return clockPorts_.load(std::memory_order_acquire); }
    bool takeClockResync() noexcept { return clockResync_.exchange(false, std::memory_order_acq_rel); }
    /** `latencyMs` is how early a port's offset may move it. */
    void pushClock(const std::uint8_t* data, int size, double dueMs, double latencyMs) noexcept;
    /** Changes whenever `source` was released; an event is only taken with the generation that is current. Read it
     *  once before the block renders. */
    std::uint32_t generation(int source) const noexcept;
    /** A message of `source`, at most 3 bytes. An event that finds the ring full releases the source instead. */
    void pushNote(int source, std::uint32_t generation, const std::uint8_t* data, int size, double dueMs) noexcept;
    /** Events of `source` were lost, or it stopped rendering: the sender thread releases it. */
    void panic(int source) noexcept;

    /** What the sender thread does over and over. Returns when the next message is due. */
    double serviceForTest() { return service(); }

private:
    struct Port;
    struct Event {
        double dueMs = 0.0;
        double latencyMs = 0.0; // clock only
        std::uint32_t generation = 0;
        std::int16_t source = -1; // -1 for the clock
        std::uint8_t size = 1;
        std::uint8_t data[3] = {0, 0, 0};
    };
    struct Source {
        MidiPortRef wanted;
        std::shared_ptr<Port> port;
        double lastDueMs = 0.0;
        bool active = false;
    };
    struct Wish; // a port that should be open, and for whom

    void run() override;
    double service();
    double now() const;
    std::vector<Wish> collectWishes(const std::vector<MidiPortRef>& available) const;
    void applyPorts(bool reopenClock);
    void startOrStopSender();
    void drainLocked();
    void releaseLocked(int source);
    static void writeNote(Port& port, const Event& event);
    static void letGo(Port& port, int source, int channel, int pitch, std::uint8_t velocity);
    static void liftPedal(Port& port, int source, int channel);
    static bool valid(int source) noexcept { return source >= 0 && source < kMaxSources; }

    const Backend backend_;
    std::vector<ClockPort> clockWanted_; // message thread

    mutable juce::CriticalSection lock_; // everything down to the atomics
    std::vector<std::shared_ptr<Port>> ports_;
    std::array<Source, kMaxSources> sources_;

    std::array<std::atomic<std::uint32_t>, kMaxSources> generation_{}; // written under lock_
    std::array<std::atomic<bool>, kMaxSources> panic_{};
    std::atomic<bool> anyPanic_{false};
    std::atomic<int> clockPorts_{0};
    std::atomic<int> notePorts_{0};
    std::atomic<bool> clockResync_{false};
    SpscRing<Event> clockRing_;
    SpscRing<Event> noteRing_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiOutPorts)
};

} // namespace synth
