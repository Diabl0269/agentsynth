// ChannelSpectrum.cpp -- from a tap's window to levels per drawing point and per clash band.
// docs/architecture/channel-listening.md.
//
// Both legs go through one complex transform (left real, right imaginary): |L|^2 + |R|^2 falls out of each pair of
// mirrored bins, so a stereo sound costs one FFT and out-of-phase legs never cancel as they would in a mono sum.
#include "ChannelSpectrum.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr double kLowestHz = 20.0;
constexpr double kHighestHz = 20000.0;
constexpr float kSilentSample = 1.0e-5f;
constexpr int kSilentTail = 512;
constexpr double kHannNoiseBandwidth = 1.5; // bins; what a tone's summed bins read too high by
constexpr double kLongestStep = 0.25;

float decibels(double power, float floorDb) noexcept {
    return power > 0.0 ? std::max(floorDb, (float)(10.0 * std::log10(power))) : floorDb;
}

// A sound that stops mid-window ends in a hard edge, which would splatter across the spectrum as it falls away.
bool endsInSilence(const std::vector<float>& left, const std::vector<float>& right) {
    for (size_t i = left.size() - (size_t)kSilentTail; i < left.size(); ++i)
        if (std::abs(left[i]) > kSilentSample || std::abs(right[i]) > kSilentSample)
            return false;
    return true;
}
} // namespace

ChannelSpectrum::ChannelSpectrum(std::shared_ptr<ListenTap> tap)
    : tap_(std::move(tap))
    , magnitude_((size_t)kNumPoints, 0.0f)
    , pointsDb_((size_t)kNumPoints, kMinDb) {}

float ChannelSpectrum::pointHz(int point) noexcept {
    return (float)(kLowestHz * std::pow(kHighestHz / kLowestHz, (double)point / (kNumPoints - 1)));
}

bool ChannelSpectrum::update(double dtSeconds) {
    const double dt = juce::jlimit(0.0, kLongestStep, dtSeconds);
    double rate = 0.0;
    switch (tap_->read(cursor_, left_, right_, rate)) {
    case ListenTap::Read::Waiting:
        fallSilent(dt);
        return false;
    case ListenTap::Read::Unchanged:
        sinceFresh_ += dt;
        if (sinceFresh_ > kStoppedSeconds) {
            tap_->restartWindow();
            fallSilent(dt);
        }
        return false;
    case ListenTap::Read::Fresh:
        break;
    }
    sinceFresh_ = 0.0;
    if (endsInSilence(left_, right_)) {
        fallSilent(dt);
        return false;
    }
    if (rate != sampleRate_)
        prepare(rate);
    transform();
    readPoints(dt);
    readBands();
    sounding_ = true;
    return true;
}

void ChannelSpectrum::prepare(double sampleRate) {
    const int size = (int)left_.size();
    const bool newSize = (int)window_.size() != size;
    sampleRate_ = sampleRate;
    bands_.binHz = sampleRate / size;
    if (newSize) {
        fft_ = std::make_unique<juce::dsp::FFT>(juce::roundToInt(std::log2((double)size)));
        window_.resize((size_t)size);
        in_.resize((size_t)size);
        out_.resize((size_t)size);
        for (int i = 0; i < size; ++i) // Hann, unit mean
            window_[(size_t)i] = 1.0f - (float)std::cos(juce::MathConstants<double>::twoPi * i / size);
        power_.resize((size_t)size / 2);
        summed_.resize((size_t)size / 2 + 1);
    }
    // As the EQ's own spectrum reads its points: the loudest bin of a point's stretch, or between two bins where the
    // points are closer together than the bins.
    spans_.resize((size_t)kNumPoints);
    const int lastBin = size / 2 - 1;
    for (int i = 0; i < kNumPoints; ++i) {
        const double hz = pointHz(i);
        auto& span = spans_[(size_t)i];
        span.first = (int)std::ceil(std::sqrt(hz * pointHz(std::max(0, i - 1))) / bands_.binHz);
        span.last =
            std::min(lastBin, (int)std::floor(std::sqrt(hz * pointHz(std::min(kNumPoints - 1, i + 1))) / bands_.binHz));
        const double exact = hz / bands_.binHz;
        span.below = juce::jlimit(0, lastBin - 1, (int)exact);
        span.frac = (float)juce::jlimit(0.0, 1.0, exact - span.below);
    }
}

void ChannelSpectrum::transform() {
    const size_t size = window_.size();
    const auto finite = [](float x) { return std::isfinite(x) ? x : 0.0f; };
    for (size_t i = 0; i < size; ++i)
        in_[i] = {finite(left_[i]) * window_[i], finite(right_[i]) * window_[i]};
    fft_->perform(in_.data(), out_.data(), false);
    // The mean power of the two legs, scaled so a full-scale sine on both reads 1.
    const float scale = 1.0f / ((float)size * (float)size);
    power_[0] = 0.0f;
    summed_[0] = summed_[1] = 0.0;
    for (size_t k = 1; k < power_.size(); ++k) {
        power_[k] = (std::norm(out_[k]) + std::norm(out_[size - k])) * scale;
        summed_[k + 1] = summed_[k] + power_[k];
    }
}

void ChannelSpectrum::readPoints(double dtSeconds) {
    const float attack = (float)(1.0 - std::exp(-dtSeconds / kAttackSeconds));
    const float release = (float)(1.0 - std::exp(-dtSeconds / kReleaseSeconds));
    for (size_t i = 0; i < spans_.size(); ++i) {
        const auto& span = spans_[i];
        float power = 0.0f;
        if (span.first <= span.last)
            for (int k = span.first; k <= span.last; ++k)
                power = std::max(power, power_[(size_t)k]);
        else
            power =
                power_[(size_t)span.below] + (power_[(size_t)span.below + 1] - power_[(size_t)span.below]) * span.frac;
        const float reading = std::sqrt(power);
        auto& m = magnitude_[i];
        m += (reading > m ? attack : release) * (reading - m);
        pointsDb_[i] = juce::jlimit(kMinDb, kMaxDb, decibels((double)m * m, kMinDb));
    }
}

// A band sums the power of the bins it covers, a bin on an edge in proportion. Where a band is narrower than a bin (the
// lowest two octaves) it is read one bin wide, so a tone there reads its own level and not a slice of it.
void ChannelSpectrum::readBands() {
    const double last = (double)power_.size();
    const auto totalBelow = [&](double hz) {
        const double bin = juce::jlimit(0.0, last, hz / bands_.binHz + 0.5); // bin k covers k - 0.5 to k + 0.5
        const auto whole = std::min((size_t)bin, power_.size() - 1);
        return summed_[whole] + power_[whole] * (bin - (double)whole);
    };
    for (int b = 0; b < kNumListenBands; ++b) {
        double low = ListenBand::lowHz(b), high = ListenBand::highHz(b);
        if (high - low < bands_.binHz) {
            const double centre = ListenBand::centreHz(b);
            low = centre - 0.5 * bands_.binHz;
            high = centre + 0.5 * bands_.binHz;
        }
        bands_.db[(size_t)b] = decibels((totalBelow(high) - totalBelow(low)) / kHannNoiseBandwidth, kSilentBandDb);
    }
}

void ChannelSpectrum::fallSilent(double dtSeconds) {
    sounding_ = false;
    bands_.db.fill(kSilentBandDb);
    const float keep = (float)std::exp(-dtSeconds / kReleaseSeconds);
    for (size_t i = 0; i < magnitude_.size(); ++i) {
        magnitude_[i] *= keep;
        pointsDb_[i] = juce::jlimit(kMinDb, kMaxDb, decibels((double)magnitude_[i] * magnitude_[i], kMinDb));
    }
}

} // namespace synth
