#pragma once

#include <array>
#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>
#include <utility>
#include <vector>

// DirectOutBus.h (docs/mixer/output-pairs.md#how-the-sound-gets-there): the engine-owned buffers a channel strip
// routed past Main writes its sound into, and the post-graph sum of them into the device's other outputs. One slot per
// routed strip; a slot is allocated on the message thread and never freed, so a pointer a strip holds is always valid.
namespace synth {

class DirectOutBus {
public:
    static constexpr int kMaxSlots = 256;
    static constexpr int kNoSlot = -1;

    DirectOutBus();
    ~DirectOutBus();

    /** Message thread, with no render running (a device start). Sizes every slot for blocks up to `blockSize`. */
    void prepare(int blockSize);

    /** Message thread. The slot `owner` writes into, made on first use; kNoSlot once all kMaxSlots are taken. */
    int acquire(const void* owner);
    /** Message thread. The slot `owner` already has, or kNoSlot. */
    int slotOf(const void* owner) const noexcept;
    /** Message thread. Stops summing the slot; it is handed to a new owner only after `graceTicks` tick() calls. */
    void release(int slot, int graceTicks = 5);
    /** Message thread, once per engine timer tick: counts released slots down to reusable. */
    void tick();
    /** Message thread. The buffer a strip of slot `slot` writes into (two channels). */
    juce::AudioBuffer<float>* buffer(int slot) noexcept;
    /** Message thread. Where slot `slot` sums to: buffer channel `index` (and `index + 1` for a pair), or -1 for none.
     *  `mono` sums both legs into the one channel. */
    void setTarget(int slot, int index, bool mono) noexcept;
    /** Message thread. Each live slot with its owner, for a sweep of strips that left the graph. */
    std::vector<std::pair<int, const void*>> owners() const;

    /** Audio thread, before the graph renders a pass of `numSamples`: silences every slot. */
    void beginPass(int numSamples) noexcept;
    /** Audio thread, after the graph: adds every slot into `out`'s channels below `numOutputs`. A target that moved
     *  since the last pass crossfades from the old channels to the new ones over the pass. */
    void mixInto(juce::AudioBuffer<float>& out, int numOutputs) noexcept;

    int usedSlotsForTest() const noexcept { return used_.load(std::memory_order_relaxed); }

private:
    struct Slot;
    static int packTarget(int index, bool mono) noexcept { return index < 0 ? -1 : index * 2 + (mono ? 1 : 0); }
    static void addTo(juce::AudioBuffer<float>& out, int numOutputs, const juce::AudioBuffer<float>& from, int packed,
                      int numSamples, float startGain, float endGain) noexcept;

    std::array<std::atomic<Slot*>, kMaxSlots> slots_{};
    std::array<std::unique_ptr<Slot>, kMaxSlots> owned_;
    std::atomic<int> used_{0};
    int blockCapacity_ = 4096;
    int passSamples_ = 0; // audio thread
};

} // namespace synth
