#pragma once

// The Sampler's Granular engine: one cloud of short windowed grains read from a sample.

#include <array>

namespace juce {
class Random;
}

namespace synth::sampler {

/** Where and how the next grain of a cloud reads; positions in source frames unless noted. */
struct GrainSpawn {
    float position = 0.0f; // Start knob plus its CV, 0..1
    float spray = 0.0f;    // 0..1
    float grainMs = 80.0f;
    double increment = 1.0; // signed read rate, frames per output sample
    double regionEnd = 0.0; // the grain source's upper bound
};

/** A fixed pool of grains plus the clock that spawns them. Audio thread only; never allocates. */
class GrainCloud {
public:
    static constexpr int kMaxGrains = 24;

    /** Silences every grain and fires the next spawn at once. */
    void reset() noexcept;
    /** Fires the next spawn at once (a note start), leaving sounding grains alone. */
    void restartClock() noexcept { clock = 0.0; }

    /** Counts one sample down; spawns a grain from `spawn` when one is due, `density` grains per second. */
    void tick(const GrainSpawn& spawn, float density, double sampleRate, juce::Random& spray) noexcept;

    /** Adds every sounding grain's next frame to `left`/`right` and advances it. */
    void render(const float* srcL, const float* srcR, int sampleFrames, double regionEnd, float& left,
                float& right) noexcept;

private:
    struct Grain {
        bool active = false;
        double position = 0.0;
        double increment = 1.0;
        int elapsed = 0;
        int length = 0;
    };

    void spawn(const GrainSpawn& spawn, double sampleRate, juce::Random& spray) noexcept;

    std::array<Grain, kMaxGrains> grains{};
    double clock = 0.0;
};

} // namespace synth::sampler
