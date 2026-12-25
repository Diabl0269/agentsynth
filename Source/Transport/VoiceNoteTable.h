// The notes the live hum monitor produced in one render pass, per track: the monitor writes it, each Track In node
// reads its own track's entry. Plain data in fixed arrays, audio thread only, set before the graph runs.
#pragma once

#include <array>
#include <cstdint>

namespace synth {

struct VoiceNoteTable {
    static constexpr int kMaxTracks = 8;
    static constexpr int kMaxEvents = 32;

    struct Event {
        int sampleOffset = 0; // inside this render pass
        bool noteOn = false;
        int pitch = 0;
        int velocity = 0;
    };
    struct Entry {
        std::int64_t trackId = 0;
        int sounding = -1; // the pitch sounding at the end of the pass, -1 for none
        int count = 0;
        std::array<Event, kMaxEvents> events;
    };

    std::array<Entry, kMaxTracks> entries;
    int count = 0;

    /** The entry for `trackId`, or null when the track made no notes and holds none this pass. */
    const Entry* find(std::int64_t trackId) const noexcept {
        for (int i = 0; i < count; ++i)
            if (entries[(std::size_t)i].trackId == trackId)
                return &entries[(std::size_t)i];
        return nullptr;
    }
};

} // namespace synth
