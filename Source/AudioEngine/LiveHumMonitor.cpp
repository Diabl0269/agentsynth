#include "AudioEngine/LiveHumMonitor.h"

#include "Timeline/Melody/MelodyQuantize.h"
#include "Timeline/TimelineSnapshot.h"
#include "Timeline/TrackAudioInput.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr std::uint32_t kSongKeyBit = 1u << 16;

// The same device rule an Audio track's monitor uses: a choice picked on another device plays nothing.
bool onOpenDevice(const TimelineSnapshot::TrackInfo& track,
                  const TransportService::InputMonitorContext& context) noexcept {
    return track.inputDeviceHash == 0 || context.inputDeviceHash == 0 ||
           track.inputDeviceHash == context.inputDeviceHash;
}
} // namespace

void LiveHumMonitor::prepare(double sampleRate) {
    sampleRate_ = sampleRate;
    constexpr std::size_t kCapacity = (std::size_t)(kMaxTakeSeconds * kTakeFramesPerSecond);
    for (auto& slot : slots_) {
        slot.takeTracker.reset(sampleRate);
        slot.takeFrames.assign(kCapacity, melody::PitchFrame{});
        slot.takeScratch.clear();
        slot.takeScratch.reserve(64);
        slot.takeSerial.store(0, std::memory_order_relaxed);
        slot.takeCount.store(0, std::memory_order_relaxed);
        slot.takeRunning = false;
        slot.follower.prepare(sampleRate);
        slot.follower.clearKeyWeights();
        slot.trackId.store(0, std::memory_order_relaxed);
        slot.sounding.store(-1, std::memory_order_relaxed);
        slot.noteOns.store(0, std::memory_order_relaxed);
        slot.noteOffs.store(0, std::memory_order_relaxed);
        slot.clearRequested.store(false, std::memory_order_relaxed);
        for (auto& weight : slot.weights)
            weight.store(0.0, std::memory_order_relaxed);
        slot.claimed = slot.seen = slot.running = false;
        slot.lane = MidiInputSources::kNoSource;
        slot.snapConfig = 0;
        slot.publishedVersion = slot.follower.keyWeightsVersion();
    }
    table_.count = 0;
    prepared_ = true;
}

// A track keeps its slot (and so its key weights and counters) for as long as it stays a voice track; a slot whose
// track is gone is stopped and left unclaimed, still named by its last track until another one needs the room.
LiveHumMonitor::Slot* LiveHumMonitor::claim(std::int64_t trackId) noexcept {
    Slot* spare = nullptr;
    for (auto& slot : slots_) {
        if (slot.trackId.load(std::memory_order_relaxed) == trackId) {
            slot.claimed = true;
            return &slot;
        }
        if (!slot.claimed && spare == nullptr)
            spare = &slot;
    }
    if (spare == nullptr)
        return nullptr;
    spare->follower.reset();
    spare->follower.clearKeyWeights();
    for (auto& weight : spare->weights)
        weight.store(0.0, std::memory_order_relaxed);
    spare->publishedVersion = spare->follower.keyWeightsVersion();
    spare->sounding.store(-1, std::memory_order_relaxed);
    spare->noteOns.store(0, std::memory_order_relaxed);
    spare->noteOffs.store(0, std::memory_order_relaxed);
    spare->running = false;
    spare->takeRunning = false;
    spare->takeClaimed.store(false, std::memory_order_relaxed);
    spare->takeCount.store(0, std::memory_order_release);
    spare->snapConfig = 0;
    spare->claimed = true;
    spare->trackId.store(trackId, std::memory_order_relaxed);
    return spare;
}

void LiveHumMonitor::runPass(const TransportService& transport, MidiInputSources::Block& sourced, int inputSampleOffset,
                             int numSamples) noexcept {
    table_.count = 0;
    if (!prepared_)
        return;
    for (auto& slot : slots_)
        slot.seen = false;

    const auto* snapshot = transport.getCurrentTimelineSnapshot();
    if (snapshot != nullptr)
        for (const auto& track : snapshot->tracks) {
            if (track.kind != static_cast<int>(TrackKind::Midi) || track.inputNumChannels <= 0)
                continue;
            if (auto* slot = claim(track.trackId)) {
                slot->seen = true;
                runTrack(*slot, track, transport, sourced, inputSampleOffset, numSamples);
            }
        }

    // A track that is no longer a voice track owes its note-off now; its Track In node (if any) is released by the
    // missing table entry.
    for (auto& slot : slots_)
        if (slot.claimed && !slot.seen) {
            stop(slot, sourced, inputSampleOffset, nullptr);
            slot.claimed = false;
        }
}

void LiveHumMonitor::runTrack(Slot& slot, const TimelineSnapshot::TrackInfo& track, const TransportService& transport,
                              MidiInputSources::Block& sourced, int passOffset, int numSamples) noexcept {
    if (track.voiceSourceLane != MidiInputSources::kNoSource)
        slot.lane = track.voiceSourceLane;
    if (slot.clearRequested.exchange(false, std::memory_order_acq_rel)) {
        slot.follower.clearKeyWeights();
        publishWeights(slot);
    }

    VoiceNoteTable::Entry* entry =
        table_.count < VoiceNoteTable::kMaxTracks ? &table_.entries[(std::size_t)table_.count] : nullptr;
    if (entry != nullptr) {
        entry->trackId = track.trackId;
        entry->count = 0;
        entry->sounding = -1;
    }

    const auto& context = transport.getInputMonitorContext();
    const auto& block = transport.getCurrentBlockInfo();
    const float* input = transport.getDeviceInputForDeviceChannel(track.inputFirstChannel);
    const int samples = std::min(numSamples, transport.getNumDeviceInputSamples());
    const bool usable = onOpenDevice(track, context) && input != nullptr && samples > 0;
    const bool hears = usable && monitorHearsInput(static_cast<MonitorMode>(track.monitorMode), track.armed,
                                                   block.playing, context.recording);
    // Monitor Off still records, like an Audio track: an armed track follows the voice into its take lane while the
    // transport records, and only the Track In node (the table entry) waits for the monitor.
    const bool captures = usable && track.armed && context.recording;
    VoiceNoteTable::Entry* nodeEntry = hears ? entry : nullptr;

    // Snapping follows the song key; a change of either (or of the key itself) ends the note on the old setting.
    const std::uint32_t packed = transport.getSongKeyPacked();
    const bool snapping = track.voiceSnap && (packed & kSongKeyBit) != 0;
    const std::uint32_t config = snapping ? packed : 0u;
    if (config != slot.snapConfig) {
        stop(slot, sourced, passOffset, entry);
        slot.snapConfig = config;
        if (snapping) {
            MusicalScale scale;
            scale.rootPitchClass = (int)((packed >> 12) & 0xF);
            scale.mask = (std::uint16_t)(packed & 0xFFF);
            slot.snapTable = scale.snapTable();
        }
    }

    captureTake(slot, block, input, samples, captures && block.playing);

    if (!hears && !captures) {
        stop(slot, sourced, passOffset, entry);
    } else {
        slot.running = true;
        melody::LiveNoteEvent events[VoiceNoteTable::kMaxEvents];
        const int count = slot.follower.process(input, samples, snapping ? slot.snapTable.data() : nullptr, events,
                                                VoiceNoteTable::kMaxEvents);
        emit(slot, events, count, sourced, passOffset, nodeEntry);
    }

    if (slot.follower.keyWeightsVersion() != slot.publishedVersion)
        publishWeights(slot);
    const int sounding = slot.follower.soundingPitch();
    slot.sounding.store(sounding, std::memory_order_relaxed);
    if (nodeEntry != nullptr && (nodeEntry->count > 0 || sounding >= 0)) {
        nodeEntry->sounding = sounding;
        ++table_.count;
    }
}

// Feeds the take's own tracker (Convert to MIDI's settings). A take starts when capturing begins and ends, for this
// purpose, when it stops: the frames stay for the message thread until the next start.
void LiveHumMonitor::captureTake(Slot& slot, const BlockTimeInfo& block, const float* input, int samples,
                                 bool capturing) noexcept {
    if (!capturing) {
        slot.takeRunning = false;
        return;
    }
    if (!slot.takeRunning) {
        slot.takeRunning = true;
        slot.takeSerial.fetch_add(1, std::memory_order_acq_rel); // odd: resetting
        slot.takeTracker.reset(sampleRate_);
        slot.takeCount.store(0, std::memory_order_relaxed);
        slot.takeClaimed.store(false, std::memory_order_relaxed);
        const double beatsPerSample = block.beatsPerSample();
        // The audio take's placement rule (computeTakePlacement): the capture was played `latency` earlier, and the
        // clip window starts at the punch-in at the earliest and never before the timeline's start. Analysis starts
        // there, so its frames fall on the same samples as Convert to MIDI on the clip's file.
        double clipStartBeat = block.startPpq;
        slot.takeSkip = 0;
        if (beatsPerSample > 0.0) {
            const double samplesPerBeat = 1.0 / beatsPerSample;
            const auto playedStart = (std::int64_t)std::llround(block.startPpq * samplesPerBeat) -
                                     (std::int64_t)anchorLatencySamples_.load(std::memory_order_relaxed);
            const auto punch = std::max<std::int64_t>(
                0, (std::int64_t)std::llround(anchorPunchBeat_.load(std::memory_order_relaxed) * samplesPerBeat));
            const auto clipStart = std::max<std::int64_t>({punch, playedStart, 0});
            slot.takeSkip = clipStart - playedStart;
            clipStartBeat = (double)clipStart / samplesPerBeat;
        }
        slot.takeStartBeat.store(clipStartBeat, std::memory_order_relaxed);
        slot.takeSecondsPerBeat.store(beatsPerSample > 0.0 ? 1.0 / (beatsPerSample * sampleRate_) : 0.5,
                                      std::memory_order_relaxed);
        slot.takeSerial.fetch_add(1, std::memory_order_release); // even: settled
    }
    constexpr int kChunk = 4096;
    int count = slot.takeCount.load(std::memory_order_relaxed);
    const int capacity = (int)slot.takeFrames.size();
    const int skipped = (int)std::min<std::int64_t>(slot.takeSkip, samples);
    slot.takeSkip -= skipped;
    for (int done = skipped; done < samples; done += kChunk) {
        slot.takeScratch.clear();
        slot.takeTracker.push(input + done, std::min(kChunk, samples - done), slot.takeScratch);
        for (const auto& frame : slot.takeScratch)
            if (count < capacity)
                slot.takeFrames[(std::size_t)count++] = frame;
    }
    slot.takeCount.store(count, std::memory_order_release);
}

void LiveHumMonitor::setTakeAnchor(double punchBeat, int latencySamples) noexcept {
    anchorPunchBeat_.store(punchBeat, std::memory_order_relaxed);
    anchorLatencySamples_.store(std::max(0, latencySamples), std::memory_order_relaxed);
}

bool LiveHumMonitor::claimTakeFrames(TrackId track, TakeFrames& out) const {
    const auto* slot = find(track);
    if (slot == nullptr)
        return false;
    const auto serial = slot->takeSerial.load(std::memory_order_acquire);
    const int count = slot->takeCount.load(std::memory_order_acquire);
    if ((serial & 1u) != 0 || count <= 0 || slot->takeClaimed.load(std::memory_order_relaxed))
        return false;
    out.startBeat = slot->takeStartBeat.load(std::memory_order_relaxed);
    out.secondsPerBeat = slot->takeSecondsPerBeat.load(std::memory_order_relaxed);
    out.frames.assign(slot->takeFrames.begin(), slot->takeFrames.begin() + count);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (slot->takeSerial.load(std::memory_order_relaxed) != serial)
        return false;
    slot->takeClaimed.store(true, std::memory_order_relaxed);
    return true;
}

// Ends whatever the track is playing at the pass's first sample and forgets its audio, so a later start is fresh.
void LiveHumMonitor::stop(Slot& slot, MidiInputSources::Block& sourced, int passOffset,
                          VoiceNoteTable::Entry* entry) noexcept {
    melody::LiveNoteEvent events[2];
    const int count = slot.follower.release(0, events, 2);
    emit(slot, events, count, sourced, passOffset, entry);
    if (slot.running)
        slot.follower.reset();
    slot.running = false;
    slot.sounding.store(-1, std::memory_order_relaxed);
}

void LiveHumMonitor::emit(Slot& slot, const melody::LiveNoteEvent* events, int count, MidiInputSources::Block& sourced,
                          int passOffset, VoiceNoteTable::Entry* entry) noexcept {
    for (int i = 0; i < count; ++i) {
        const auto& event = events[i];
        (event.noteOn ? slot.noteOns : slot.noteOffs).fetch_add(1, std::memory_order_relaxed);
        if (entry != nullptr && entry->count < VoiceNoteTable::kMaxEvents)
            entry->events[(std::size_t)entry->count++] = {event.sampleOffset, event.noteOn, event.pitch,
                                                          event.velocity};
        if (slot.lane != MidiInputSources::kNoSource && sourced.count < MidiInputSources::kMaxEventsPerBlock) {
            auto& out = sourced.events[(std::size_t)sourced.count++];
            out.samplePosition = passOffset + event.sampleOffset;
            out.source = slot.lane;
            out.bytes[0] = event.noteOn ? 0x90 : 0x80;
            out.bytes[1] = (std::uint8_t)event.pitch;
            out.bytes[2] = (std::uint8_t)(event.noteOn ? std::max(1, event.velocity) : 0);
        }
    }
}

void LiveHumMonitor::publishWeights(Slot& slot) noexcept {
    const auto& weights = slot.follower.keyWeights();
    for (std::size_t i = 0; i < 12; ++i)
        slot.weights[i].store(weights[i], std::memory_order_relaxed);
    slot.publishedVersion = slot.follower.keyWeightsVersion();
}

const LiveHumMonitor::Slot* LiveHumMonitor::find(TrackId track) const noexcept {
    for (const auto& slot : slots_)
        if (track.value != 0 && slot.trackId.load(std::memory_order_relaxed) == track.value)
            return &slot;
    return nullptr;
}

std::optional<MusicalScale> LiveHumMonitor::suggestedVoiceKey(TrackId track) const {
    const auto* slot = find(track);
    if (slot == nullptr)
        return std::nullopt;
    std::array<double, 12> weights{};
    double total = 0.0;
    for (std::size_t i = 0; i < 12; ++i) {
        weights[i] = slot->weights[i].load(std::memory_order_relaxed);
        total += weights[i];
    }
    if (total < kMinKeySeconds)
        return std::nullopt;
    return melody::detectKeyFromWeights(weights);
}

void LiveHumMonitor::clearVoiceKeyWeights(TrackId track) {
    if (const auto* slot = find(track))
        slot->clearRequested.store(true, std::memory_order_release);
}

int LiveHumMonitor::soundingPitch(TrackId track) const noexcept {
    const auto* slot = find(track);
    return slot != nullptr ? slot->sounding.load(std::memory_order_relaxed) : -1;
}

int LiveHumMonitor::noteOnCount(TrackId track) const noexcept {
    const auto* slot = find(track);
    return slot != nullptr ? slot->noteOns.load(std::memory_order_relaxed) : 0;
}

int LiveHumMonitor::noteOffCount(TrackId track) const noexcept {
    const auto* slot = find(track);
    return slot != nullptr ? slot->noteOffs.load(std::memory_order_relaxed) : 0;
}

} // namespace synth
