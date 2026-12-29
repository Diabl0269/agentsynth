#pragma once

// What the Sampler's Granular engine tells the picture on its card: a lock-free queue of grain births plus a few
// atomics (one read line per held note, the played region, a sample clock). The audio thread writes, one reader on
// the message thread reads, and nothing here changes a sample of the sound.

#include "AudioEngine/SpscRing.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace synth::sampler {

/** One grain as it starts; under Unison, one for the whole set of copies. */
struct GrainBirth {
    std::int64_t time = 0;        // the feed's sample clock at the grain's first sample
    float start = 0.0f;           // where it reads first, a fraction of the whole sample
    float span = 0.0f;            // signed fraction of the sample it reads over its life (negative: backwards)
    float seconds = 0.0f;         // how long it sounds
    float semitones = 0.0f;       // pitch against the recording's own
    float pan = 0.0f;             // -1 left .. 1 right
    float gain = 1.0f;            // 1 for a centred single grain
    float detune = 0.0f;          // semitones between the outermost unison copies
    float spread = 0.0f;          // 0..1, how far to the sides the unison copies sit
    std::uint32_t generation = 0; // the voice slot's generation as it was born
    std::uint8_t voice = 0;       // 0 the single cloud, 1.. a held chord note
    std::uint8_t shape = 0;       // the GrainShape index
    std::uint8_t copies = 1;
};

/** One voice slot now: where its grains are read from and how loud it is. */
struct GrainVoiceState {
    float centre = 0.0f;          // fraction of the whole sample
    float level = 0.0f;           // its envelope, 0 when silent
    std::uint32_t generation = 0; // moves on when the slot's grains are thrown away
};

class GrainFeed {
public:
    static constexpr int kCapacity = 512;
    static constexpr int kVoices = 9; // the single cloud and eight chord notes

    // ---- Reader (message thread) ----
    /** While nothing is attached, no birth is queued. Each attach() needs one detach(). */
    void attach() noexcept { attached_.fetch_add(1, std::memory_order_relaxed); }
    void detach() noexcept { attached_.fetch_sub(1, std::memory_order_relaxed); }
    bool isAttached() const noexcept { return attached_.load(std::memory_order_relaxed) > 0; }
    /** Calls `fn(const GrainBirth&)` for every queued birth, oldest first. One reader thread only. */
    template <typename Fn>
    void drain(Fn&& fn) {
        ring_.drain(static_cast<Fn&&>(fn));
    }
    int getNumReady() const noexcept { return ring_.getNumReady(); }
    GrainVoiceState getVoice(int slot) const noexcept;
    /** The played region's end (fraction of the sample) and Spray's reach, both after their CV. */
    float getRegionEnd() const noexcept { return regionEnd_.load(std::memory_order_relaxed); }
    float getSpray() const noexcept { return spray_.load(std::memory_order_relaxed); }
    /** Samples rendered up to the last published block, that block's length and the engine's rate. */
    std::int64_t getClock() const noexcept { return clock_.load(std::memory_order_acquire); }
    int getBlockSamples() const noexcept { return blockSamples_.load(std::memory_order_relaxed); }
    double getSampleRate() const noexcept { return sampleRate_.load(std::memory_order_relaxed); }

    // ---- Writer (audio thread) ----
    /** `rateRatio` is the sample's rate over the engine's: the read rate that plays it at its own pitch. */
    void beginBlock(double sampleRate, double rateRatio) noexcept;
    /** The sample of the block now rendering, before anything can spawn on it. */
    void setFrame(int frame) noexcept { frame_ = frame; }
    bool wantsBirths() const noexcept { return isAttached(); }
    double getRateRatio() const noexcept { return rateRatio_; }
    /** Queues `birth` (dropped when full), stamped with the time and its slot's generation. */
    void push(GrainBirth birth) noexcept;
    void publishVoice(int slot, float centre, float level) noexcept;
    /** The slot's grains were thrown away: silent, and a new generation. */
    void silenceVoice(int slot) noexcept;
    void publishRegion(float regionEnd, float spray) noexcept;
    /** Ends a block of `numSamples`, moving the clock on. */
    void endBlock(int numSamples) noexcept;
    /** A block in which no grain sounds (bypass, mute, Instrument mode, nothing loaded): every slot at level 0. */
    void idleBlock(int numSamples) noexcept;

private:
    struct Voice {
        std::atomic<float> centre{0.0f};
        std::atomic<float> level{0.0f};
        std::atomic<std::uint32_t> generation{0};
    };

    synth::SpscRing<GrainBirth> ring_{kCapacity};
    std::array<Voice, kVoices> voices_{};
    std::atomic<int> attached_{0};
    std::atomic<float> regionEnd_{1.0f};
    std::atomic<float> spray_{0.0f};
    std::atomic<std::int64_t> clock_{0};
    std::atomic<int> blockSamples_{0};
    std::atomic<double> sampleRate_{44100.0};
    std::int64_t blockStart_ = 0; // writer only
    double rateRatio_ = 1.0;      // writer only
    int frame_ = 0;               // writer only
};

} // namespace synth::sampler
