#pragma once

// "Hardware" -- plays an external synth: the notes cabled into it go out of a MIDI port of the computer, on one
// channel (docs/control/hardware-midi-out.md). Its audio outputs are for the synth's sound and are silent for now.
//
// It never sends anything itself: it writes the block's messages into the engine's HardwareNoteSlot. What it may not
// do is leave a note sounding, so it remembers every note it sent and lets go of it when the transport stops or
// jumps, on mute, bypass and a channel change; the sender does the same for everything that needs no audio block.

#include "AudioEngine/HardwareNoteSlot.h"
#include "AudioEngine/MidiPortNames.h"
#include "ModuleBase.h"
#include "Modules/Shapes/LockFreeHandoff.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace synth {
struct BlockTimeInfo;
}

class HardwareModule : public ModuleBase {
public:
    static constexpr int kRightBase = 4;
    static constexpr int kNumOutputs = kRightBase + 1;

    enum class PortStatus {
        None,         // no port chosen
        NotConnected, // chosen, but not there (or kept free for an editor plugin)
        Connected
    };
    /** Beats [start, end) in which only live playing is sent. */
    struct BeatSpan {
        double start = 0.0;
        double end = 0.0;
    };

    HardwareModule();
    ~HardwareModule() override;

    // -- Message thread --------------------------------------------------------------------------------------------
    /** The MIDI output the notes go to; an empty one is "none". Notifies portChanges(); the engine opens it shortly
     *  after. */
    void setPort(const synth::MidiPortRef& port);
    const synth::MidiPortRef& getPort() const noexcept { return port_; }
    PortStatus getPortStatus() const noexcept { return status_; }
    /** Calls its listeners (on the message thread, a moment later) when the port or its status changes. */
    juce::ChangeBroadcaster& portChanges() noexcept { return portChanges_; }
    /** Only live playing is sent inside these spans: a recording of the synth plays there instead. */
    void setSilentSpans(std::vector<BeatSpan> spans);

    // -- The engine ------------------------------------------------------------------------------------------------
    void connect(std::shared_ptr<synth::HardwareNoteSlot> slot, int slotIndex,
                 std::weak_ptr<synth::HardwareMidiLink> link);
    int getSlotIndex() const noexcept { return slotIndex_; }
    void setPortStatus(PortStatus status);

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::var getExtraState() const override;
    void setExtraState(const juce::var& state) override;

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    ModuleType getModuleType() const override { return ModuleType::Hardware; }
    int rightAudioLegChannel() const override { return kRightBase; }
    int getVisibleInputPortCount() const override { return 0; }
    int getVisibleOutputPortCount() const override { return isDualIO() ? 2 : 1; }
    juce::String getOutputPortLabel(int visibleJack) const override {
        return isDualIO() ? (visibleJack == 1 ? "Audio R" : "Audio L") : "Audio";
    }
    LogicalPort mapOutputChannel(int raw) const override;

private:
    struct Key {
        bool sent = false;        // a note-on went out and nothing has ended it
        bool live = false;        // that note-on was played on an input just now
        std::uint8_t dropped = 0; // note-ons the loop guard kept back and whose note-off is still to come
    };
    struct SampleRange {
        int start = 0;
        int end = 0;
    };
    struct Silence {
        std::array<SampleRange, 16> ranges;
        int count = 0;
        bool covers(int sample) const noexcept;
        void add(int start, int end, int numSamples) noexcept;
    };

    bool transportJumped() noexcept;
    Silence silenceInBlock(int numSamples) const noexcept;
    void sendBlock(synth::HardwareNoteSlot& slot, const juce::MidiBuffer& midi, int numSamples);
    void sendMessage(synth::HardwareNoteSlot& slot, const std::uint8_t* data, int size, int sample, bool silent);
    void sendNoteOn(synth::HardwareNoteSlot& slot, const std::uint8_t* data, int sample, bool echo, bool live,
                    bool silent);
    void sendNoteOff(synth::HardwareNoteSlot& slot, const std::uint8_t* data, int sample, bool echo);
    void release(synth::HardwareNoteSlot& slot, int sample, bool liveToo) noexcept;
    void releaseInputChannel(synth::HardwareNoteSlot& slot, int inputChannel, int sample) noexcept;
    void endKey(synth::HardwareNoteSlot& slot, int inputChannel, int pitch, std::uint8_t velocity, int sample) noexcept;
    void forgetKeys() noexcept;
    Key& key(int inputChannel, int pitch) noexcept { return keys_[(std::size_t)(inputChannel * 128 + pitch)]; }
    const synth::BlockTimeInfo* blockInfo() const noexcept;

    juce::AudioParameterChoice* channelParam_ = nullptr;
    juce::AudioParameterBool* ownKeysParam_ = nullptr;

    // Message thread.
    synth::MidiPortRef port_;
    PortStatus status_ = PortStatus::None;
    juce::ChangeBroadcaster portChanges_;
    std::shared_ptr<synth::HardwareNoteSlot> slotOwner_;
    std::weak_ptr<synth::HardwareMidiLink> link_;
    int slotIndex_ = -1;

    std::atomic<synth::HardwareNoteSlot*> slot_{nullptr};
    synth::LockFreeHandoff<std::vector<BeatSpan>> silentSpans_;

    // Render thread.
    std::array<Key, 16 * 128> keys_{};
    bool anyKey_ = false; // something in keys_ or the pedal is set
    bool pedalDown_ = false;
    bool pedalLive_ = false;
    int sentChannel_ = 0; // the output channel (0..15) everything in keys_ was sent on
    std::uint32_t generation_ = 0;
    bool wasPlaying_ = false;
    std::int64_t expectedStart_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HardwareModule)
};
