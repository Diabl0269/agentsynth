#pragma once

#include <array>
#include <cstdint>
#include <limits>

// LoudnessMeter.h (docs/mixer/loudness.md): how loud a mono or stereo signal sounds, in LUFS, the way ITU-R BS.1770-4
// and EBU R128 measure it. Three numbers: momentary (the last 400 ms), short-term (the last 3 s) and integrated (one
// number for everything counted since the last reset, quiet passages gated out).
//
// REAL-TIME SAFE. Every buffer is a fixed-size member: process() never allocates, locks or grows, however long it
// runs. The integrated number comes from a histogram of 400 ms blocks (a count and an energy sum per 0.1 LU bin), so
// its gated mean is exact and only which bin the relative gate cuts at is rounded.
//
// Not thread-safe: one thread owns an instance. MasterLoudness.h publishes the live one to the UI.
namespace synth {

class LoudnessMeter {
public:
    /** What every reading says for silence, or before there is enough signal to measure. */
    static constexpr float kSilence = -std::numeric_limits<float>::infinity();
    /** The absolute gate: anything quieter reads as silence and never counts toward the integrated number. */
    static constexpr double kAbsoluteGateLufs = -70.0;
    /** The relative gate: blocks this far under the mean of what passed the absolute gate are left out. */
    static constexpr double kRelativeGateLu = -10.0;

    LoudnessMeter() noexcept { prepare(48000.0); }

    /** Derives the filters for `sampleRate` and empties the filters and windows. The integrated number so far is kept:
     *  the blocks it holds are energies, which mean the same at every rate. */
    void prepare(double sampleRate) noexcept;
    double getSampleRate() const noexcept { return sampleRate_; }

    /** Forgets everything. */
    void reset() noexcept;
    /** Starts the integrated number over; the momentary and short-term windows run on. */
    void resetIntegrated() noexcept;
    /** Empties the filters and the momentary and short-term windows; the integrated number is kept. */
    void clearWindows() noexcept;

    /** Measures `numSamples` of one channel, or of two when `right` is not null. Any block size. The windows always
     *  run; the samples join the integrated number only while `countIntegrated` is true. */
    void process(const float* left, const float* right, int numSamples, bool countIntegrated = true) noexcept;

    float getMomentary() const noexcept { return momentary_; }
    float getShortTerm() const noexcept { return shortTerm_; }
    float getIntegrated() const noexcept { return integrated_; }

    /** One second-order filter section, normalised so a0 = 1. */
    struct Biquad {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };
    /** The K-weighting's two sections at `sampleRate`: the head's high shelf, then the low cut. */
    static std::array<Biquad, 2> kWeightingFor(double sampleRate) noexcept;

private:
    // Everything is measured in steps of 100 ms: a 400 ms block is 4 steps and starts every step (75% overlap).
    static constexpr int kMomentarySteps = 4;
    static constexpr int kShortTermSteps = 30;
    static constexpr double kBinLu = 0.1;
    static constexpr int kBinCount = 800; // -70 to +10 LUFS; anything hotter lands in the last bin

    struct ChannelState {
        std::array<std::array<double, 2>, 2> z{}; // per section, transposed direct form II
    };

    double weightedEnergy(const float* samples, int numSamples, ChannelState& state) const noexcept;
    void finishWindowStep() noexcept;
    void finishGateStep() noexcept;
    void refreshIntegrated() noexcept;

    double sampleRate_ = 0.0;
    int stepSamples_ = 1;
    std::array<Biquad, 2> filters_{};
    std::array<ChannelState, 2> channels_{};

    // The windows' steps: mean energy of each of the last 30, oldest overwritten first. Summed afresh every step, so
    // no rounding error builds up.
    std::array<double, kShortTermSteps> windowSteps_{};
    int windowNext_ = 0;
    int windowSamples_ = 0;
    double windowSum_ = 0.0;

    // The integrated number's own steps, aligned to where counting began, so no block holds sound from before it.
    std::array<double, kMomentarySteps> gateSteps_{};
    int gateNext_ = 0;
    int gateFilled_ = 0;
    int gateSamples_ = 0;
    double gateSum_ = 0.0;

    std::array<double, kBinCount> binEnergy_{};
    std::array<std::uint32_t, kBinCount> binBlocks_{};

    float momentary_ = kSilence;
    float shortTerm_ = kSilence;
    float integrated_ = kSilence;
};

} // namespace synth
