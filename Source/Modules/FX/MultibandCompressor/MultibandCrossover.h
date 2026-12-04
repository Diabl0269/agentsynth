// MultibandCrossover.h -- the Multiband Compressor's three-way Linkwitz-Riley (24 dB/oct) band split.
// Two topology-preserving state-variable stages per crossover give the 4th-order low and high outputs;
// the low band then passes through the second crossover's 2nd-order allpass, so all three bands share one
// phase and low + mid + high is that double allpass of the input: flat magnitude at every frequency.
// docs/modules/fx-modules.md#multiband-compressor-module.
#pragma once

#include <array>
#include <cmath>

namespace synth::multiband {

/** One crossover's coefficients (a Butterworth state-variable stage, Q = 1/sqrt 2). */
struct CrossoverCoefficients {
    float g = 0.0f;
    float h = 1.0f;

    void set(float cutoffHz, double sampleRate) noexcept {
        const double nyquistSafe = std::min((double)cutoffHz, 0.49 * sampleRate);
        g = (float)std::tan(3.14159265358979323846 * nyquistSafe / sampleRate);
        h = 1.0f / (1.0f + kR2 * g + g * g);
    }

    static constexpr float kR2 = 1.41421356f;
};

/** The state of one leg: four SVF integrators per crossover plus the low band's compensating allpass. */
struct CrossoverLegState {
    std::array<float, 4> first{};  // the low/high crossover
    std::array<float, 4> second{}; // the mid/high crossover
    std::array<float, 2> lowAllpass{};

    void reset() noexcept {
        first.fill(0.0f);
        second.fill(0.0f);
        lowAllpass.fill(0.0f);
    }

    /** Integrators below ~1e-20 are set to exactly 0, so a tail into silence never leaves denormals behind. */
    void flushTiny() noexcept {
        auto flush = [](float& v) {
            if (std::abs(v) < 1.0e-20f)
                v = 0.0f;
        };
        for (auto& v : first)
            flush(v);
        for (auto& v : second)
            flush(v);
        for (auto& v : lowAllpass)
            flush(v);
    }
};

/** The three bands of one input sample. */
struct Bands {
    float low = 0.0f, mid = 0.0f, high = 0.0f;
};

/** One LR4 split of `x` into low and high with state `s` (4 floats); also returns the stage's 2nd-order allpass,
 *  the sum the two outputs make. */
inline void splitLR4(float x, const CrossoverCoefficients& c, std::array<float, 4>& s, float& low,
                     float& high) noexcept AS_NONBLOCKING {
    constexpr float r2 = CrossoverCoefficients::kR2;
    const float yH = (x - (r2 + c.g) * s[0] - s[1]) * c.h;
    const float yB = c.g * yH + s[0];
    s[0] = c.g * yH + yB;
    const float yL = c.g * yB + s[1];
    s[1] = c.g * yB + yL;

    const float yH2 = (yL - (r2 + c.g) * s[2] - s[3]) * c.h;
    const float yB2 = c.g * yH2 + s[2];
    s[2] = c.g * yH2 + yB2;
    const float yL2 = c.g * yB2 + s[3];
    s[3] = c.g * yB2 + yL2;

    low = yL2;
    // The first stage's allpass (LP - sqrt2 BP + HP) minus the 4th-order low is exactly the 4th-order high.
    high = yL - r2 * yB + yH - yL2;
}

/** The 2nd-order Butterworth allpass of `x` at `c` with state `s` (2 floats). */
inline float allpass2(float x, const CrossoverCoefficients& c, std::array<float, 2>& s) noexcept AS_NONBLOCKING {
    constexpr float r2 = CrossoverCoefficients::kR2;
    const float yH = (x - (r2 + c.g) * s[0] - s[1]) * c.h;
    const float yB = c.g * yH + s[0];
    s[0] = c.g * yH + yB;
    const float yL = c.g * yB + s[1];
    s[1] = c.g * yB + yL;
    return yL - r2 * yB + yH;
}

/** Splits one sample of one leg into low (< lowSplit), mid and high (> highSplit). */
inline Bands splitThreeWay(float x, const CrossoverCoefficients& lowSplit, const CrossoverCoefficients& highSplit,
                           CrossoverLegState& s) noexcept AS_NONBLOCKING {
    Bands b;
    float rest = 0.0f;
    splitLR4(x, lowSplit, s.first, b.low, rest);
    splitLR4(rest, highSplit, s.second, b.mid, b.high);
    b.low = allpass2(b.low, highSplit, s.lowAllpass);
    return b;
}

} // namespace synth::multiband
