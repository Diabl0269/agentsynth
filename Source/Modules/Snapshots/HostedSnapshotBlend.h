// HostedSnapshotBlend.h -- the audio-thread half of a plugin card's snapshots: SnapshotBlend for parameters that belong
// to a plugin instance, which comes and goes. See docs/modules/snapshots.md#a-hosted-plugins-parameters.
#pragma once

#include "SnapshotBlend.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace synth {

/** One parameter's hold. Kept by parameter id for the module's whole life, so an address handed to an automation lane
 *  or the audio thread never dangles, whatever happens to the plugin. */
struct HostedSlot : SnapshotBlend::Hold {
    std::atomic<bool> reassert{false}; // something that was no edit moved the parameter: write the blend again
    std::atomic<float> played{-1.0f};  // the value the blend last asked for
    // Audio thread only.
    float readBack = -1.0f;          // what the plugin made of it
    const void* writtenTo = nullptr; // the modulation slot's base, or null for the parameter itself
    unsigned epoch = 0;              // the last table it was in
};

/** What the audio thread reads. Names its parameters by index in one instance, never by pointer. Immutable. */
struct HostedSnapshotTable {
    const juce::AudioPluginInstance* instance = nullptr; // compared, never followed
    unsigned binding = 0;                                // tells two instances apart that had the same address
    SnapshotTable core;
    std::vector<HostedSlot*> slots;           // per parameter
    std::vector<int> params;                  // per parameter: its index in the instance
    std::vector<std::pair<int, int>> byParam; // (index in the instance, parameter), ascending
};

class HostedSnapshotBlend {
public:
    explicit HostedSnapshotBlend(int maxParameters);
    ~HostedSnapshotBlend();

    /** A modulation slot bound to parameter `param` (-1: free). A cable adds to `base`, so the blend writes there. */
    struct ModSlot {
        int param = -1;
        std::atomic<float>* base = nullptr;
        bool driven = false; // out: the blend or a hand set `base` this block
    };

    // -- message thread ------------------------------------------------------------------------------------
    void publish(std::unique_ptr<HostedSnapshotTable> table);
    void dropHolds() noexcept { dropHolds_.store(true, std::memory_order_release); }
    /** Not while the audio thread runs. */
    void prepare(double sampleRate) noexcept;

    // -- any thread ----------------------------------------------------------------------------------------
    /** Rises when the blend gives a parameter a new value. */
    unsigned writes() const noexcept { return writes_.load(std::memory_order_acquire); }
    /** The millisecond counter when the blend or a lane last wrote. */
    juce::uint32 lastWriteMs() const noexcept { return lastWriteMs_.load(std::memory_order_relaxed); }

    // -- audio thread --------------------------------------------------------------------------------------
    bool isActive() const noexcept { return active_.load(std::memory_order_acquire); }
    /** First in every block: takes the newest table. True when it wrote to a parameter it let go of. */
    bool adopt(juce::AudioPluginInstance& instance, std::span<const ModSlot> modSlots) noexcept;
    /** Something else may have moved the parameters: the next process() compares with what they are. */
    void lookAgain() noexcept { forceAll_ = true; }
    /** `ring` and `threeD` are the module's own; a share of a macro's map reads the macro's (SnapshotTable::ring). */
    void process(juce::AudioPluginInstance& instance, std::array<float, 3> ring, bool threeD, int numSamples,
                 std::span<ModSlot> modSlots) noexcept;

private:
    struct Playing {
        HostedSlot* slot = nullptr;
        int param = -1;
    };
    bool adoptTable(juce::AudioPluginInstance& instance, const HostedSnapshotTable& table,
                    std::span<const ModSlot> modSlots) noexcept;
    bool play(juce::AudioProcessorParameter& param, HostedSlot& slot, bool stepped, float target, double blockSec,
              ModSlot* mod, bool force) noexcept;

    const std::unique_ptr<LockFreeHandoff<HostedSnapshotTable>> handoff_;
    std::atomic<bool> active_{false};
    std::atomic<bool> dropHolds_{false};
    std::atomic<unsigned> writes_{0};
    std::atomic<juce::uint32> lastWriteMs_{0};
    std::atomic<double> sampleRate_{44100.0};
    // Audio thread only, sized once.
    std::vector<float> targets_;
    std::vector<ModSlot*> modOf_;  // per parameter of the table
    std::vector<Playing> playing_; // what the last adopted table drove
    int numPlaying_ = 0;
    unsigned playingBinding_ = 0;
    unsigned epoch_ = 0;
    std::array<float, 3> lastRing_{-1.0f, -1.0f, -1.0f};
    bool lastThreeD_ = false;
    bool forceAll_ = false;
    bool adopted_ = false; // since the last process()
};

} // namespace synth
