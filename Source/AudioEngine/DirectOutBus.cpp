// Concern: the direct-out slots -- per-strip buffers summed into the device outputs past Main.
#include "AudioEngine/DirectOutBus.h"
#include <algorithm>

namespace synth {

struct DirectOutBus::Slot {
    juce::AudioBuffer<float> buffer;
    const void* owner = nullptr; // message thread only; null while free or in its grace period
    int graceTicks = 0;          // message thread only
    std::atomic<int> target{-1}; // packTarget(); written on the message thread, read each pass
    int current = -1;            // audio thread: where the last pass summed to
};

DirectOutBus::DirectOutBus() = default;
DirectOutBus::~DirectOutBus() = default;

// Grows only: a slot never shrinks below what a strip may already write, and a block wider than the capacity has its
// tail dropped by the strip rather than overrun.
void DirectOutBus::prepare(int blockSize) {
    blockCapacity_ = std::max({blockCapacity_, blockSize, 1});
    for (int i = 0; i < used_.load(std::memory_order_relaxed); ++i)
        if (auto* slot = slots_[(size_t)i].load(std::memory_order_relaxed))
            slot->buffer.setSize(2, blockCapacity_, false, true, true);
}

int DirectOutBus::slotOf(const void* owner) const noexcept {
    for (int i = 0; i < used_.load(std::memory_order_relaxed); ++i)
        if (const auto* slot = slots_[(size_t)i].load(std::memory_order_relaxed);
            slot != nullptr && slot->owner == owner)
            return i;
    return kNoSlot;
}

// A free slot past its grace period is reused before a new one is made. The new slot is fully built before it is
// published, so the audio thread never sees a half-made one.
int DirectOutBus::acquire(const void* owner) {
    if (owner == nullptr)
        return kNoSlot;
    if (const int existing = slotOf(owner); existing != kNoSlot)
        return existing;
    const int used = used_.load(std::memory_order_relaxed);
    for (int i = 0; i < used; ++i)
        if (auto* slot = slots_[(size_t)i].load(std::memory_order_relaxed);
            slot != nullptr && slot->owner == nullptr && slot->graceTicks <= 0) {
            slot->owner = owner;
            return i;
        }
    if (used >= kMaxSlots)
        return kNoSlot;
    owned_[(size_t)used] = std::make_unique<Slot>();
    auto* slot = owned_[(size_t)used].get();
    slot->buffer.setSize(2, blockCapacity_);
    slot->buffer.clear();
    slot->owner = owner;
    slots_[(size_t)used].store(slot, std::memory_order_release);
    used_.store(used + 1, std::memory_order_release);
    return used;
}

// The grace period covers a strip the graph still renders for a few blocks after it was removed: it may keep writing
// into the slot, which no longer sums anywhere, until its render sequence is rebuilt.
void DirectOutBus::release(int slot, int graceTicks) {
    if (slot < 0 || slot >= used_.load(std::memory_order_relaxed))
        return;
    auto* s = slots_[(size_t)slot].load(std::memory_order_relaxed);
    s->target.store(-1, std::memory_order_relaxed);
    s->owner = nullptr;
    s->graceTicks = graceTicks;
}

std::vector<std::pair<int, const void*>> DirectOutBus::owners() const {
    std::vector<std::pair<int, const void*>> live;
    for (int i = 0; i < used_.load(std::memory_order_relaxed); ++i)
        if (const auto* slot = slots_[(size_t)i].load(std::memory_order_relaxed); slot != nullptr && slot->owner)
            live.emplace_back(i, slot->owner);
    return live;
}

void DirectOutBus::tick() {
    for (int i = 0; i < used_.load(std::memory_order_relaxed); ++i)
        if (auto* slot = slots_[(size_t)i].load(std::memory_order_relaxed); slot != nullptr && slot->graceTicks > 0)
            --slot->graceTicks;
}

juce::AudioBuffer<float>* DirectOutBus::buffer(int slot) noexcept {
    if (slot < 0 || slot >= used_.load(std::memory_order_relaxed))
        return nullptr;
    return &slots_[(size_t)slot].load(std::memory_order_relaxed)->buffer;
}

void DirectOutBus::setTarget(int slot, int index, bool mono) noexcept {
    if (slot < 0 || slot >= used_.load(std::memory_order_relaxed))
        return;
    slots_[(size_t)slot]
        .load(std::memory_order_relaxed)
        ->target.store(packTarget(index, mono), std::memory_order_relaxed);
}

void DirectOutBus::beginPass(int numSamples) noexcept {
    passSamples_ = numSamples;
    const int used = used_.load(std::memory_order_acquire);
    for (int i = 0; i < used; ++i)
        if (auto* slot = slots_[(size_t)i].load(std::memory_order_acquire))
            slot->buffer.clear(0, std::min(numSamples, slot->buffer.getNumSamples()));
}

void DirectOutBus::addTo(juce::AudioBuffer<float>& out, int numOutputs, const juce::AudioBuffer<float>& from,
                         int packed, int numSamples, float startGain, float endGain) noexcept {
    if (packed < 0)
        return;
    const int index = packed / 2;
    const bool mono = (packed % 2) != 0;
    const int limit = std::min(numOutputs, out.getNumChannels());
    if (mono) {
        if (index >= limit)
            return;
        // Both legs into the one output, each at half, so a centred sound keeps its level.
        out.addFromWithRamp(index, 0, from.getReadPointer(0), numSamples, startGain * 0.5f, endGain * 0.5f);
        out.addFromWithRamp(index, 0, from.getReadPointer(1), numSamples, startGain * 0.5f, endGain * 0.5f);
        return;
    }
    if (index + 1 >= limit)
        return;
    out.addFromWithRamp(index, 0, from.getReadPointer(0), numSamples, startGain, endGain);
    out.addFromWithRamp(index + 1, 0, from.getReadPointer(1), numSamples, startGain, endGain);
}

// A strip switched from one pair straight to another would otherwise cut on one pair and start hard on the other;
// over the pass the old pair fades out while the new one fades in.
void DirectOutBus::mixInto(juce::AudioBuffer<float>& out, int numOutputs) noexcept {
    const int used = used_.load(std::memory_order_acquire);
    for (int i = 0; i < used; ++i) {
        auto* slot = slots_[(size_t)i].load(std::memory_order_acquire);
        if (slot == nullptr)
            continue;
        const int target = slot->target.load(std::memory_order_relaxed);
        const int numSamples = std::min({passSamples_, out.getNumSamples(), slot->buffer.getNumSamples()});
        if (numSamples <= 0) {
            slot->current = target;
            continue;
        }
        if (target == slot->current) {
            addTo(out, numOutputs, slot->buffer, target, numSamples, 1.0f, 1.0f);
            continue;
        }
        addTo(out, numOutputs, slot->buffer, slot->current, numSamples, 1.0f, 0.0f);
        addTo(out, numOutputs, slot->buffer, target, numSamples, 0.0f, 1.0f);
        slot->current = target;
    }
}

} // namespace synth
