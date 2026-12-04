#pragma once

#include "AudioEngine/MidiInputSources.h"
#include "Music/MusicalScale.h"
#include "Timeline/Melody/LiveHumFollower.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TransportService.h"
#include "Transport/VoiceNoteTable.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace synth {

/** The MidiInputSources identifier of a voice track's lane: its hummed notes are recorded from it. */
inline juce::String voiceLaneName(TrackId id) { return "voice:" + juce::String((juce::int64)id.value); }

/**
 * @brief Plays an instrument from a voice: pitch-tracks the device input of every MIDI track that has one.
 *
 * Once per render pass (runPass, audio thread) each voice track the monitor rule says is listening (the same rule an
 * Audio track monitors by) runs its input through a LiveHumFollower. The notes go to the pass's VoiceNoteTable, which
 * the track's Track In node merges, and to the sourced MIDI block on the track's voice lane, so MidiRecorder records
 * them like a keyboard. Whatever stops the voice (disarm, input removed, mode or snap change, track removed) sends its
 * owed note-off in the same pass. At most kMaxSlots voice tracks follow at once. docs/architecture/audio-engine.md.
 *
 * Threads: prepare() message thread with the device stopped; runPass() audio thread; the rest any thread.
 */
class LiveHumMonitor {
public:
    static constexpr int kMaxSlots = VoiceNoteTable::kMaxTracks;
    /** Hummed notes needed (seconds of notes held 0.15 s or more) before a key is suggested. */
    static constexpr double kMinKeySeconds = 1.0;

    LiveHumMonitor() = default;

    void prepare(double sampleRate);

    /** Runs this render pass; `inputSampleOffset` is where the pass sits in the device callback. */
    void runPass(const TransportService& transport, MidiInputSources::Block& sourced, int inputSampleOffset,
                 int numSamples) noexcept;

    /** This pass's notes, for TransportService::setVoiceNotesForBlock. */
    const VoiceNoteTable& table() const noexcept { return table_; }

    /** The key the track's hummed notes best fit, once enough were sung. */
    std::optional<MusicalScale> suggestedVoiceKey(TrackId track) const;
    /** Forgets the notes the suggestion was built from (takes effect on the next pass). */
    void clearVoiceKeyWeights(TrackId track);
    /** The track's sounding voice pitch, -1 for none. */
    int soundingPitch(TrackId track) const noexcept;
    /** Note-ons and note-offs sent for the track since it was claimed (tests, diagnostics). */
    int noteOnCount(TrackId track) const noexcept;
    int noteOffCount(TrackId track) const noexcept;

private:
    struct Slot {
        melody::LiveHumFollower follower;
        std::atomic<std::int64_t> trackId{0};
        std::atomic<int> sounding{-1};
        std::atomic<int> noteOns{0};
        std::atomic<int> noteOffs{0};
        mutable std::atomic<bool> clearRequested{false}; // set by clearVoiceKeyWeights
        std::array<std::atomic<double>, 12> weights{};
        bool claimed = false;
        bool seen = false;
        bool running = false; // the follower holds audio of a listening track
        int lane = MidiInputSources::kNoSource;
        std::uint32_t snapConfig = 0; // the packed song key when snapping, else 0
        std::uint32_t publishedVersion = 0;
        std::array<std::int8_t, 128> snapTable{};
    };

    Slot* claim(std::int64_t trackId) noexcept;
    const Slot* find(TrackId track) const noexcept;
    void runTrack(Slot& slot, const TimelineSnapshot::TrackInfo& track, const TransportService& transport,
                  MidiInputSources::Block& sourced, int passOffset, int numSamples) noexcept;
    void stop(Slot& slot, MidiInputSources::Block& sourced, int passOffset, VoiceNoteTable::Entry* entry) noexcept;
    void emit(Slot& slot, const melody::LiveNoteEvent* events, int count, MidiInputSources::Block& sourced,
              int passOffset, VoiceNoteTable::Entry* entry) noexcept;
    void publishWeights(Slot& slot) noexcept;

    std::array<Slot, kMaxSlots> slots_;
    VoiceNoteTable table_;
    bool prepared_ = false;
};

} // namespace synth
