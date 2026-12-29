// Concern: LoudnessMeter's K-weighting, its sliding windows and the gated integrated number (ITU-R BS.1770-4).
#include "LoudnessMeter.h"

#include <algorithm>
#include <cmath>
#include <juce_audio_basics/juce_audio_basics.h>
#include <numeric>

namespace synth {

namespace {

constexpr double kStepSeconds = 0.1;

// BS.1770's loudness of a mean square energy, silent at or under the absolute gate.
constexpr double kLoudnessOffset = -0.691;
double lufsOf(double energy) noexcept {
    return energy > 0.0 ? kLoudnessOffset + 10.0 * std::log10(energy) : -std::numeric_limits<double>::infinity();
}
double energyOf(double lufs) noexcept { return std::pow(10.0, (lufs - kLoudnessOffset) / 10.0); }

float readingOf(double energy) noexcept {
    const double lufs = lufsOf(energy);
    return lufs > LoudnessMeter::kAbsoluteGateLufs ? (float)lufs : LoudnessMeter::kSilence;
}

} // namespace

// The standard only tabulates the two filters at 48 kHz. These are the analogue prototypes behind that table (corner,
// Q and shelf gain), taken to `sampleRate` by the bilinear transform, so 48 kHz gives the table back and every other
// rate gives the same curve.
std::array<LoudnessMeter::Biquad, 2> LoudnessMeter::kWeightingFor(double sampleRate) noexcept {
    std::array<Biquad, 2> out;
    {
        constexpr double corner = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
        const double k = std::tan(juce::MathConstants<double>::pi * corner / sampleRate);
        const double vh = std::pow(10.0, gainDb / 20.0);
        const double vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        out[0] = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                  2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    }
    {
        constexpr double corner = 38.13547087602444, q = 0.5003270373238773;
        const double k = std::tan(juce::MathConstants<double>::pi * corner / sampleRate);
        const double a0 = 1.0 + k / q + k * k;
        // The table's numerator is exactly 1, -2, 1: not scaled by a0.
        out[1] = {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    }
    return out;
}

void LoudnessMeter::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    stepSamples_ = std::max(1, (int)std::lround(sampleRate_ * kStepSeconds));
    filters_ = kWeightingFor(sampleRate_);
    clearWindows();
    // The 400 ms block being gathered is in the old rate's samples: start it over.
    gateFilled_ = gateNext_ = gateSamples_ = 0;
    gateSum_ = 0.0;
}

void LoudnessMeter::reset() noexcept {
    clearWindows();
    resetIntegrated();
}

void LoudnessMeter::clearWindows() noexcept {
    channels_ = {};
    windowSteps_.fill(0.0);
    windowNext_ = windowSamples_ = 0;
    windowSum_ = 0.0;
    momentary_ = shortTerm_ = kSilence;
}

void LoudnessMeter::resetIntegrated() noexcept {
    gateSteps_.fill(0.0);
    gateNext_ = gateFilled_ = gateSamples_ = 0;
    gateSum_ = 0.0;
    binEnergy_.fill(0.0);
    binBlocks_.fill(0);
    integrated_ = kSilence;
}

double LoudnessMeter::weightedEnergy(const float* samples, int numSamples, ChannelState& state) const noexcept {
    auto z = state.z;
    double sum = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        double x = (double)samples[i];
        for (size_t s = 0; s < filters_.size(); ++s) {
            const auto& f = filters_[s];
            const double y = f.b0 * x + z[s][0];
            z[s][0] = f.b1 * x - f.a1 * y + z[s][1];
            z[s][1] = f.b2 * x - f.a2 * y;
            x = y;
        }
        sum += x * x;
    }
    // A NaN or infinity would sit in the filter for ever: drop this stretch and start the filter clean.
    if (!std::isfinite(sum)) {
        state = {};
        return 0.0;
    }
    state.z = z;
    return sum;
}

void LoudnessMeter::process(const float* left, const float* right, int numSamples, bool countIntegrated) noexcept {
    if (left == nullptr)
        return;
    const juce::ScopedNoDenormals noDenormals; // the low cut's tail after a stop
    int done = 0;
    while (done < numSamples) {
        int chunk = std::min(numSamples - done, stepSamples_ - windowSamples_);
        if (countIntegrated)
            chunk = std::min(chunk, stepSamples_ - gateSamples_);
        double energy = weightedEnergy(left + done, chunk, channels_[0]);
        if (right != nullptr)
            energy += weightedEnergy(right + done, chunk, channels_[1]);
        done += chunk;

        windowSum_ += energy;
        windowSamples_ += chunk;
        if (windowSamples_ >= stepSamples_)
            finishWindowStep();
        if (!countIntegrated)
            continue;
        gateSum_ += energy;
        gateSamples_ += chunk;
        if (gateSamples_ >= stepSamples_)
            finishGateStep();
    }
}

void LoudnessMeter::finishWindowStep() noexcept {
    windowSteps_[(size_t)windowNext_] = windowSum_ / (double)stepSamples_;
    windowNext_ = (windowNext_ + 1) % kShortTermSteps;
    windowSum_ = 0.0;
    windowSamples_ = 0;

    double recent = 0.0;
    for (int i = 1; i <= kMomentarySteps; ++i)
        recent += windowSteps_[(size_t)((windowNext_ - i + kShortTermSteps) % kShortTermSteps)];
    momentary_ = readingOf(recent / kMomentarySteps);
    shortTerm_ = readingOf(std::accumulate(windowSteps_.begin(), windowSteps_.end(), 0.0) / kShortTermSteps);
}

void LoudnessMeter::finishGateStep() noexcept {
    gateSteps_[(size_t)gateNext_] = gateSum_ / (double)stepSamples_;
    gateNext_ = (gateNext_ + 1) % kMomentarySteps;
    gateFilled_ = std::min(gateFilled_ + 1, kMomentarySteps);
    gateSum_ = 0.0;
    gateSamples_ = 0;
    if (gateFilled_ < kMomentarySteps)
        return;

    const double energy = std::accumulate(gateSteps_.begin(), gateSteps_.end(), 0.0) / kMomentarySteps;
    const double lufs = lufsOf(energy);
    if (!(lufs > kAbsoluteGateLufs))
        return;
    const int bin = (int)std::clamp((lufs - kAbsoluteGateLufs) / kBinLu, 0.0, (double)(kBinCount - 1));
    binEnergy_[(size_t)bin] += energy;
    ++binBlocks_[(size_t)bin];
    refreshIntegrated();
}

void LoudnessMeter::refreshIntegrated() noexcept {
    double energy = 0.0;
    double blocks = 0.0;
    for (size_t i = 0; i < binEnergy_.size(); ++i) {
        energy += binEnergy_[i];
        blocks += (double)binBlocks_[i];
    }
    if (blocks <= 0.0)
        return;
    const double gate = energyOf(lufsOf(energy / blocks) + kRelativeGateLu);
    double gatedEnergy = 0.0;
    double gatedBlocks = 0.0;
    for (size_t i = 0; i < binEnergy_.size(); ++i) {
        if (binEnergy_[i] <= gate * (double)binBlocks_[i])
            continue; // empty, or its blocks sit under the gate
        gatedEnergy += binEnergy_[i];
        gatedBlocks += (double)binBlocks_[i];
    }
    integrated_ = gatedBlocks > 0.0 ? readingOf(gatedEnergy / gatedBlocks) : kSilence;
}

} // namespace synth
