// MorphNoteDots.h -- where each voice's note is on a morph map now, for the map's named dots. The audio thread stores
// it once per block; any thread reads it without a lock. Shared by the Custom filter's notes and by module snapshots.
#pragma once

#include <array>
#include <atomic>

namespace synth {

class MorphVoiceCursors;

struct MorphNoteDot {
    std::array<float, 6> position{0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f}; // X, Y, depth, Morph 4..6
    int shape = -1;        // the shape or snapshot the note went to; -1 while it follows the ring
    int note = -1;         // MIDI note; -1 when the voice has no pitch
    bool sounding = false; // false: draw no dot
};

/** Each field crosses on its own, so a read during a write may mix two neighbouring blocks: fine for a dot. */
class MorphNoteDots {
public:
    static constexpr int kVoices = 8;
    using Dots = std::array<MorphNoteDot, (size_t)kVoices>;

    /** Voice `voice` where `cursors` has it. Audio thread. */
    void store(int voice, const MorphVoiceCursors& cursors, bool sounding) noexcept;
    /** No dot for any voice. Any thread. */
    void clear() noexcept;
    /** Any thread. */
    Dots read() const noexcept;

private:
    struct Voice {
        std::array<std::atomic<float>, 6> position{};
        std::atomic<int> shape{-1};
        std::atomic<int> note{-1};
        std::atomic<bool> sounding{false};
    };
    std::array<Voice, (size_t)kVoices> voices_{};
};

} // namespace synth
