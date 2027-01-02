#pragma once

// The engine's side of hardware MIDI out (docs/control/hardware-midi-out.md): the shared output ports, the clock on
// them, and one note slot for every Hardware module in the graph. It picks each module's port up, tells the module
// whether that port is there, and after every live pass sends what the modules left in their slots.

#include "AudioEngine/HardwareNoteSlot.h"
#include "AudioEngine/MidiClockOut.h"
#include "AudioEngine/MidiOutPorts.h"
#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <vector>

class HardwareModule;

namespace synth {

class HardwareMidiOut final
    : public HardwareMidiLink
    , public std::enable_shared_from_this<HardwareMidiOut>
    , private juce::AsyncUpdater {
public:
    /** The open MIDI inputs as (identifier, name), for finding the one on a port's own device. */
    using InputList = std::function<std::vector<MidiPortRef>()>;

    HardwareMidiOut(juce::AudioProcessorGraph& graph, MidiInputSources& sources, InputList inputs);
    ~HardwareMidiOut() override;

    // -- Message thread --------------------------------------------------------------------------------------------
    /** Until this is allowed no port is offered or opened. The engine allows it for the app with a real audio device:
     *  never in a host, an automation launch (see useStandInBackend) or a test. */
    void setPortsAllowed(bool allowed);
    /** A test's ports. Call before anything else. */
    void setBackendForTest(MidiOutPorts::Backend backend, bool allowed = true);
    /** An automation launch's made-up ports, in place of the system's for good: they are allowed whatever the engine
     *  says, and no real port can be reached. Call before the engine is initialised. */
    void useStandInBackend(MidiOutPorts::Backend backend);

    MidiClockOut& clock() noexcept { return *clock_; }
    MidiOutPorts& ports() noexcept { return *ports_; }
    /** The ports a Hardware module may be set to. */
    std::vector<MidiPortRef> offerablePorts() const;
    /** Brings slots, ports, statuses and loop guards in line with the Hardware modules in the graph. */
    void refresh();
    /** The system's list of MIDI devices changed. */
    void devicesChanged();

    /** Lets go of every note at once, with no audio needed. Any thread but the audio thread. */
    void releaseAllNotes() { ports_->releaseAllSources(); }
    void portChosen() override { triggerAsyncUpdate(); }
    void moduleGone(std::uint64_t module) override;

    // -- Audio thread ----------------------------------------------------------------------------------------------
    /** A live device callback of `numSamples` begins at `wallMs`. */
    void beginCallback(double wallMs, int numSamples, double sampleRate) noexcept;
    /** Before the graph renders a pass. Nothing is sent from a pass that is not `live`. */
    void beginPass(bool live) noexcept;
    /** After the graph: queues every slot. `passStartMs` is when sample 0 of the pass is heard. */
    void finishPass(double passStartMs, double msPerSample) noexcept;

private:
    struct Owner {
        std::uint64_t module = 0; // its instance serial; 0 for a free slot
        MidiPortRef wanted;
        bool started = false;
    };

    void handleAsyncUpdate() override { refresh(); }
    MidiOutPorts::Backend guarded(MidiOutPorts::Backend backend);
    std::vector<HardwareModule*> hardwareModules() const;
    int slotFor(std::uint64_t module);
    void freeSlot(int index);
    void retireMissing(const std::vector<HardwareModule*>& modules);
    std::uint32_t ownInputsOf(const MidiPortRef& port, const std::vector<MidiPortRef>& inputs) const;

    juce::AudioProcessorGraph& graph_;
    MidiInputSources& sources_;
    const InputList inputs_;
    std::shared_ptr<std::atomic<bool>> allowed_ = std::make_shared<std::atomic<bool>>(false);
    std::unique_ptr<MidiOutPorts> ports_;
    std::unique_ptr<MidiClockOut> clock_; // borrows ports_
    std::unique_ptr<juce::MidiDeviceListConnection> deviceList_;

    bool standIn_ = false;             // message thread: the ports are an automation launch's made-up ones
    std::vector<MidiPortRef> outputs_; // message thread: as of the last devicesChanged()

    // Message thread. A slot is handed out again only after every other one was: the audio thread may still be inside
    // a pass that renders its last owner.
    std::array<Owner, MidiOutPorts::kMaxSources> owners_;
    std::array<std::shared_ptr<HardwareNoteSlot>, MidiOutPorts::kMaxSources> ownedSlots_;
    std::deque<int> freeSlots_;

    std::array<std::atomic<HardwareNoteSlot*>, MidiOutPorts::kMaxSources> slots_{};
    std::atomic<int> slotCount_{0};
    double wallMs_ = 0.0;   // audio thread
    double windowMs_ = 0.0; // audio thread
    bool live_ = false;     // audio thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HardwareMidiOut)
};

} // namespace synth
