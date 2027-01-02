#pragma once

// The app's MIDI clock output: the transport's clock, Start, Continue, Song Position and Stop sent to the hardware
// MIDI outputs the user switched "Send clock" on for (docs/control/midi-clock.md).
//
// Threads. The audio thread asks the generator for the block's events and hands them, each with the wall-clock time
// it should leave at, to MidiOutPorts (onBlock, never allocates, locks or logs), whose sender thread writes each to
// every clock port at its time plus that port's offset. The message thread picks the ports. A hosted plugin never
// calls onBlock: the host owns the clock.

#include "AudioEngine/MidiOutPorts.h"
#include "Transport/MidiClockGenerator.h"
#include <array>
#include <cstdint>
#include <functional>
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

class MidiClockOut final {
public:
    /** Writes one MIDI message (1 to 3 bytes) to a port. */
    using Sink = MidiOutPorts::Sink;
    /** Opens a port and returns its writer, or an empty function when it cannot be opened. A test hands in a fake. */
    using Opener = std::function<Sink(const MidiClockPort&)>;

    MidiClockOut();
    explicit MidiClockOut(Opener opener);
    /** Sends through ports shared with the Hardware modules' notes; `ports` outlives this. */
    explicit MidiClockOut(MidiOutPorts& ports);
    ~MidiClockOut();

    // -- Message thread --------------------------------------------------------------------------------------------
    /** Sends clock to exactly these ports, each with its offset: opens the new ones (a port that fails stays listed and
     * is retried on the next call), closes the others after a Stop so a synth that was following does not keep running.
     */
    void setPorts(const std::vector<MidiClockPort>& ports);
    /** Retries every port that could not be opened and reopens the rest (a device was plugged in or out). */
    void reopen();
    /** Ports the clock currently goes to. */
    int numOpenPorts() const noexcept { return ports_.numClockPorts(); }

    // -- Audio thread ----------------------------------------------------------------------------------------------
    /** Generates this block's clock events and queues them. `wallMs` is juce::Time::getMillisecondCounterHiRes() at
     *  the start of the device callback, `sampleOffset` where `block` starts inside that callback, and `latencyMs` how
     *  long after the callback the block is heard. */
    void onBlock(const BlockTimeInfo& block, double wallMs, int sampleOffset, double latencyMs) noexcept;

private:
    explicit MidiClockOut(std::unique_ptr<MidiOutPorts> ports);

    std::unique_ptr<MidiOutPorts> owned_;
    MidiOutPorts& ports_;
    MidiClockGenerator generator_; // audio thread
    bool wasActive_ = false;       // audio thread
    std::array<MidiClockEvent, MidiClockGenerator::kMaxEventsPerBlock> scratch_{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiClockOut)
};

} // namespace synth
