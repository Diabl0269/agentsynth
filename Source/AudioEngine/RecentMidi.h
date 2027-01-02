#pragma once

// The last messages one MIDI input delivered, for asking "did this message just come from there?". The input's
// one driver thread writes, any thread reads without taking anything out; nothing locks or allocates.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace synth {

class RecentMidi {
public:
    /** A channel message of 2 or 3 bytes. A note-on with velocity 0 counts as the note-off it is. */
    void note(const std::uint8_t* data, int size, double nowMs) noexcept {
        const auto packed = pack(data, size);
        if (packed == 0)
            return;
        const auto index = next_.load(std::memory_order_relaxed);
        entries_[index % kCapacity].store((std::uint64_t)packed << 32 | milliseconds(nowMs), std::memory_order_release);
        next_.store(index + 1, std::memory_order_release); // after the entry: a reader never meets an unwritten newest
    }

    /** True when the same message arrived within `windowMs` of `nowMs`, before it or a little after. */
    bool heard(const std::uint8_t* data, int size, double nowMs, double windowMs) const noexcept {
        const auto packed = pack(data, size);
        if (packed == 0)
            return false;
        const auto end = next_.load(std::memory_order_acquire);
        const auto now = milliseconds(nowMs);
        const auto window = (std::int32_t)windowMs + 1;
        for (std::uint32_t back = 1; back <= kCapacity; ++back) {
            const auto entry = entries_[(end - back) % kCapacity].load(std::memory_order_acquire);
            if (entry == 0)
                return false; // never written: nor is anything older
            const auto age = (std::int32_t)(now - (std::uint32_t)entry);
            if (age > window)
                return false; // the rest is older still
            if ((std::uint32_t)(entry >> 32) == packed && age >= -window)
                return true;
        }
        return false;
    }

private:
    static constexpr std::uint32_t kCapacity = 256;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

    static std::uint32_t milliseconds(double ms) noexcept { return (std::uint32_t)(std::uint64_t)ms; }

    // Never 0 for a channel message: its status byte has the top bit set.
    static std::uint32_t pack(const std::uint8_t* data, int size) noexcept {
        if (size < 2 || size > 3 || data[0] < 0x80 || data[0] >= 0xF0)
            return 0;
        auto status = (std::uint32_t)data[0];
        auto value = size == 3 ? (std::uint32_t)data[2] : 0u;
        if ((status & 0xF0) == 0x90 && value == 0)
            status = 0x80 | (status & 0x0F);
        if ((status & 0xF0) == 0x80)
            value = 0;
        return status << 16 | (std::uint32_t)data[1] << 8 | value;
    }

    std::array<std::atomic<std::uint64_t>, kCapacity> entries_{};
    std::atomic<std::uint32_t> next_{0};
};

} // namespace synth
