#pragma once

// The Sampler's Granular engine: one cloud of short windowed grains read from a sample.

#include <algorithm>
#include <array>
#include <cmath>

namespace juce {
class Random;
}

namespace synth {
struct PitchKey; // Music/PitchMovementSnap.h
}

namespace synth::sampler {

class GrainFeed;

/** A grain's window (the `grainShape` choice index; appended only). */
enum class GrainShape { Hann = 0, Smooth = 1, Sharp = 2 };

/** The copies one grain spawns as under Unison: they start together and count toward the pool. */
struct GrainUnison {
    static constexpr int kMaxCopies = 8;
    int count = 1;
    float ratio[kMaxCopies]{};
    float gainL[kMaxCopies]{}; // Blend x Width, plus the make-up for the sets the pool has no room for
    float gainR[kMaxCopies]{};
    float power = 1.0f;          // summed leg power: what copies out of phase add up to
    float pair = 0.0f;           // and what copies in phase add on top
    float ratioSpan = 0.0f;      // highest ratio minus lowest
    float hzPerIncrement = 0.0f; // the tone a grain reading at increment 1 sounds
};

/** Where and how the next grain of a cloud reads; positions in source frames unless noted. */
struct GrainSpawn {
    float position = 0.0f; // Start knob plus its CV, 0..1
    float spray = 0.0f;    // 0..1
    float grainMs = 80.0f;
    double increment = 1.0;    // signed read rate, frames per output sample
    double regionEnd = 0.0;    // the grain source's upper bound
    double sampleLength = 0.0; // the last frame's index: what `position` is a fraction of (spray: of [0, End])
    double regionLength = 0.0; // end - start, the span a scan wraps in
    double scanOffset = 0.0;   // how far the scan has moved the read centre, 0..regionLength
    float pitchSpread = 0.0f;  // semitones, each grain a random offset within +-
    float stereoSpread = 0.0f; // 0..1, each grain a random pan within +-
    GrainShape shape = GrainShape::Hann;
    const PitchKey* key = nullptr;       // set: the cable's movement and this grain's spread land on it, as one sum
    float cableSemis = 0.0f;             // with a key only: how far the Pitch cable moves, not yet in `increment`
    int heldNote = 60;                   // with a key only: the note both move from
    const GrainUnison* unison = nullptr; // null or a count of 1: a single grain
};

/** `offset` moved by `step` frames and wrapped into [0, length); unchanged when `step` is 0 or the region empty. */
inline double advanceScan(double offset, double step, double length) noexcept {
    if (step == 0.0 || !(length > 0.0))
        return offset;
    double next = std::fmod(offset + step, length);
    if (next < 0.0)
        next += length;
    return next;
}

/** The window of `shape` at `phase` (0..1 across the grain), each shape's loudness matched to Hann. */
float grainWindow(GrainShape shape, float phase) noexcept;

/** A fixed pool of grains plus the clock that spawns them. Audio thread only; never allocates. */
class GrainCloud {
public:
    static constexpr int kMaxGrains = 24;

    /** Tells `feed` about each spawn as voice slot `voice`, and when reset() throws grains away. Before rendering. */
    void setReporter(GrainFeed* feed, int voice) noexcept {
        feed_ = feed;
        voice_ = voice;
    }

    /** Silences every grain and fires the next spawn at once. */
    void reset() noexcept;
    /** Fires the next spawn at once (a note start), leaving sounding grains alone. */
    void restartClock() noexcept { clock = 0.0; }

    /** Counts one sample down; spawns a grain from `spawn` when one is due, `density` grains per second. `spray`
     *  draws the position jitter; `motion` draws pitch and pan, only while their spread is above 0. */
    void tick(const GrainSpawn& spawn, float density, double sampleRate, juce::Random& spray,
              juce::Random& motion) noexcept;

    /** Adds every sounding grain's next frame to `left`/`right` and advances it. */
    void render(const float* srcL, const float* srcR, int sampleFrames, double regionEnd, float& left,
                float& right) noexcept;

    bool anyActive() const noexcept;
    /** How many grains are sounding. */
    int activeCount() const noexcept;

private:
    struct Grain {
        bool active = false;
        bool panned = false;
        GrainShape shape = GrainShape::Hann;
        double position = 0.0;
        double increment = 1.0;
        int elapsed = 0;
        int length = 0;
        float gainL = 1.0f;
        float gainR = 1.0f;
    };

    void spawn(const GrainSpawn& spawn, double sampleRate, juce::Random& spray, juce::Random& motion) noexcept;
    void report(const GrainSpawn& spawn, double sampleRate, double start, double increment, float pan, int length,
                int copies, float divisor) noexcept;

    std::array<Grain, kMaxGrains> grains{};
    double clock = 0.0;
    GrainFeed* feed_ = nullptr;
    int voice_ = 0;
};

/** Where grains read now, as a fraction of the sample: `position` moved on by the scan, wrapped in the region.
 *  `position`, the region and `length` (the sample's last frame) are in frames. */
inline float grainReadCentre(double position, double scanOffset, double regionEnd, double regionLength,
                             double length) noexcept {
    double centre = position + scanOffset;
    if (scanOffset != 0.0 && centre >= regionEnd && regionLength > 0.0)
        centre -= regionLength;
    return length > 0.0 ? std::clamp((float)(centre / length), 0.0f, 1.0f) : 0.0f;
}

} // namespace synth::sampler
