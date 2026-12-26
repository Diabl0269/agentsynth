// The dynamic bands' engine: the detector, the gain law and the moving filter.
// docs/modules/fx-modules.md#dynamic-bands.
#include "Modules/FX/ParametricEQ/ParametricEQDynamics.h"

#include <cmath>

namespace synth::eq {

namespace {

constexpr double kBlendSeconds = 0.02;
constexpr double kTypeFadeSeconds = 0.005;
constexpr float kLowestHeldHz = 40.0f;

/** The Compressor's meaning of a time (juce::dsp::BallisticsFilter): all but settled after `ms`. */
float ballisticsFor(float ms, double sampleRate) noexcept {
    return ms < 1.0e-3f ? 0.0f : (float)std::exp(-2.0 * juce::MathConstants<double>::pi * 1000.0 / (sampleRate * ms));
}

/** The lowest frequency a detector lets through at near full level: what its peak window must span. */
float lowEdgeHz(DetectorShape shape, float hz, float q) noexcept {
    if (shape == DetectorShape::LowPass)
        return kLowestHeldHz;
    if (shape == DetectorShape::BandPass) {
        const float half = 0.5f / std::max(0.05f, q);
        hz *= std::sqrt(1.0f + half * half) - half;
    }
    return std::max(kLowestHeldHz, hz);
}

float approach(float value, float target, float step) noexcept {
    return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

} // namespace

// A quadratic soft knee centred on the threshold, as the Compressor's; ratio 1 is 0 whatever the level.
float dynamicAmountDb(float overDb, float ratio) noexcept {
    constexpr float half = 0.5f * EqDynamics::kKneeDb;
    const float slope = 1.0f - 1.0f / std::max(1.0f, ratio);
    if (overDb <= -half)
        return 0.0f;
    if (overDb >= half)
        return slope * overDb;
    const float into = overDb + half;
    return slope * into * into / (2.0f * EqDynamics::kKneeDb);
}

DetectorShape detectorShapeFor(BandType type, bool free) noexcept {
    if (free || type == BandType::Peak)
        return DetectorShape::BandPass;
    return type == BandType::LowShelf ? DetectorShape::LowPass : DetectorShape::HighPass;
}

void writeDetector(DetectorShape shape, float hz, float q, double sampleRate, float* dest) noexcept {
    if (shape == DetectorShape::BandPass)
        writeBiquad(BandType::BandPass, hz, 0.0f, q, sampleRate, dest);
    else
        writeBiquad(shape == DetectorShape::LowPass ? BandType::HighCut : BandType::LowCut, hz, 0.0f, kButterworthQ,
                    sampleRate, dest);
}

void EqDynamics::PeakWindow::reset() noexcept {
    peaks_.fill(0.0f);
    older_ = 0.0f;
    filled_ = 0;
}

// Parts of the window drop off one by one, so the level lets go at most a quarter window late.
float EqDynamics::PeakWindow::push(float magnitude) noexcept AS_NONBLOCKING {
    if (filled_ >= part_) {
        filled_ = 0;
        current_ = (current_ + 1) % kParts;
        peaks_[(size_t)current_] = 0.0f;
        older_ = 0.0f;
        for (const float p : peaks_)
            older_ = std::max(older_, p);
    }
    ++filled_;
    float& now = peaks_[(size_t)current_];
    now = std::max(now, magnitude);
    return std::max(older_, now);
}

void EqDynamics::Biquad::tidy() noexcept {
    const auto clean = [](float& s) {
        if (!(std::abs(s) > 1.0e-15f) || !std::isfinite(s))
            s = 0.0f;
    };
    clean(s1);
    clean(s2);
}

void EqDynamics::prepare(double sampleRate, int maxBlockSize) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    maxBlock_ = std::max(1, maxBlockSize);
    gridPhase_ = rangePhase_ = 0;
    gridStep_ = (float)(kGridSamples / (kBlendSeconds * sampleRate_));
    presenceStep_ = (float)(kGridSamples / (kTypeFadeSeconds * sampleRate_));
    numRunning_ = 0;
    for (auto& band : bands_) {
        band = {};
        band.path.resize((size_t)(maxBlock_ / kGridSamples + 3));
        band.startDb.reset(sampleRate_, 0.02);
        band.freeHz.reset(sampleRate_, 0.02);
        band.freeQ.reset(sampleRate_, 0.02);
    }
    for (int b = 0; b < kMaxBands; ++b)
        publishStill(b, 0.0f);
}

void EqDynamics::publishStill(int band, float gainDb) noexcept {
    gainNow_[(size_t)band].store(gainDb, std::memory_order_relaxed);
    level_[(size_t)band].store(kSilenceDb, std::memory_order_relaxed);
}

void EqDynamics::dropBand(int band) noexcept {
    auto& b = bands_[(size_t)band];
    if (b.running)
        --numRunning_;
    b.running = false;
}

// A band taken over while it plays starts from what is heard: its plain gain (blend 0), or a straight wire when the
// type it had cannot move (presence 0). One that was silent rises from 0 dB, as the plain gain does.
void EqDynamics::start(Band& band, BandType heardType, bool justOn, bool settle) noexcept {
    const auto& s = band.settings;
    band.running = true;
    ++numRunning_;
    band.playedType = s.type;
    const bool fromRest = justOn || settle;
    band.blend = fromRest || !canBeDynamic(heardType) ? 1.0f : 0.0f;
    band.presence = fromRest || heardType == s.type ? 1.0f : 0.0f;
    if (band.presence == 0.0f && canBeDynamic(heardType)) {
        band.playedType = heardType;
        band.presence = 1.0f;
    }
    band.startDb.setCurrentAndTargetValue(justOn && !settle ? 0.0f : s.startDb);
    band.offsetDb = 0.0f;
    band.lastPeak = -1.0f;
    band.peak.reset();
    band.detectorState = {};
    band.designedGain = 1000.0f;
    const float resting = band.startDb.getCurrentValue();
    design(band, band.presence * (s.gainDb + (resting - s.gainDb) * band.blend));
    band.from = band.to;
}

void EqDynamics::setBand(int index, const DynamicBandSettings& settings, bool justOn, int numSamples) noexcept {
    auto& band = bands_[(size_t)index];
    const bool settle = numSamples == 0;
    const BandType heardType = staticType_[(size_t)index];
    const bool sourceMoved = !band.running || band.settings.sourceChannel != settings.sourceChannel;
    band.settings = settings;
    staticType_[(size_t)index] = settings.type;
    glideFreeRange(band, justOn || settle, numSamples);

    if (band.running &&
        ((!settings.dynamic && band.blend == 0.0f) || (!canBeDynamic(settings.type) && band.presence == 0.0f)))
        dropBand(index);
    if (!band.running) {
        if (!settings.dynamic || !canBeDynamic(settings.type) || maxBlock_ == 0)
            return;
        start(band, heardType, justOn, settle);
    }
    band.startDb.setTargetValue(settings.startDb);
    setDetector(band, sourceMoved);
    setLaw(band);
    if (settle)
        gainNow_[(size_t)index].store(band.designedGain, std::memory_order_relaxed);
}

void EqDynamics::glideFreeRange(Band& band, bool jump, int numSamples) noexcept {
    const auto set = [&](auto& value, float target) {
        if (jump)
            value.setCurrentAndTargetValue(target);
        value.setTargetValue(target);
        value.skip(numSamples);
    };
    set(band.freeHz, band.settings.detectorHz);
    set(band.freeQ, band.settings.detectorQ);
}

float EqDynamics::detectorHz(const Band& band) const noexcept {
    return band.settings.freeRange ? band.freeHz.getCurrentValue() : band.settings.freqHz;
}

float EqDynamics::detectorQ(const Band& band) const noexcept {
    return band.settings.freeRange ? band.freeQ.getCurrentValue() : band.settings.q;
}

void EqDynamics::writeListened(int index, float* dest) const noexcept {
    const auto& band = bands_[(size_t)index];
    writeDetector(detectorShapeFor(band.settings.type, band.settings.freeRange), detectorHz(band), detectorQ(band),
                  sampleRate_, dest);
}

void EqDynamics::setDetector(Band& band, bool sourceMoved) noexcept {
    const auto& s = band.settings;
    // While the type fades out the band still listens as the type it plays.
    const auto shape = detectorShapeFor(band.playedType, s.freeRange);
    const float hz = detectorHz(band);
    const float q = detectorQ(band);
    if (sourceMoved || shape != band.detectorShape)
        band.detectorState = {};
    band.detectorShape = shape;
    writeDetector(shape, hz, q, sampleRate_, band.detector.data());
    band.peak.setLength((int)std::ceil(1.05 * 0.5 * sampleRate_ / lowEdgeHz(shape, hz, q)));
}

void EqDynamics::setLaw(Band& band) noexcept {
    band.attack = ballisticsFor(band.settings.attackMs, sampleRate_);
    band.release = ballisticsFor(band.settings.releaseMs, sampleRate_);
    band.lastPeak = -1.0f; // the threshold or the ratio may have moved: work the amount out again
    band.rangeDb = std::abs(band.settings.gainDb - band.startDb.getCurrentValue());
}

void EqDynamics::design(Band& band, float gainDb) noexcept {
    const auto& s = band.settings;
    if (gainDb == band.designedGain && s.freqHz == band.designedFreq && s.q == band.designedQ &&
        band.playedType == band.designedType)
        return;
    writeBiquad(band.playedType, s.freqHz, gainDb, s.q, sampleRate_, band.to.data());
    band.designedGain = gainDb;
    band.designedFreq = s.freqHz;
    band.designedQ = s.q;
    band.designedType = band.playedType;
}

// One grid step of everything that glides; returns the gain the band heads for over the next kGridSamples.
float EqDynamics::advanceGrid(Band& band) noexcept {
    const auto& s = band.settings;
    band.blend = approach(band.blend, s.dynamic ? 1.0f : 0.0f, gridStep_);
    if (band.presence == 0.0f && band.playedType != s.type && canBeDynamic(s.type))
        band.playedType = s.type;
    band.presence = approach(band.presence, band.playedType == s.type ? 1.0f : 0.0f, presenceStep_);

    const float resting = band.startDb.skip(kGridSamples);
    band.rangeDb = std::abs(s.gainDb - resting);
    const float moved = std::min(band.offsetDb, band.rangeDb);
    float gain = s.gainDb >= resting ? resting + moved : resting - moved;
    if (band.blend < 1.0f)
        gain = s.gainDb + (gain - s.gainDb) * band.blend;
    return gain * band.presence;
}

// The level is a peak held over at least half a cycle, so a steady tone gives a steady amount even at the fastest
// attack; the amount is held to the band's range before the ballistics, so attack and release run their full course
// however far past the threshold the signal is. The order of the std::max arguments turns a NaN into silence.
void EqDynamics::analyseBand(Band& band, const float* left, const float* right, int numSamples) noexcept {
    const auto& s = band.settings;
    size_t points = 0;
    if (rangePhase_ != 0)
        band.path[points++] = band.from;
    band.path[points++] = band.to;
    float loudest = 0.0f;
    for (int i = 0; i < numSamples; ++i) {
        if ((rangePhase_ + i) % kGridSamples == 0) {
            const float gain = advanceGrid(band);
            band.from = band.to;
            design(band, gain);
            band.path[points++] = band.to;
        }
        const float l = std::abs(band.detectorState[0].process(band.detector, left[i]));
        const float r = right != nullptr ? std::abs(band.detectorState[1].process(band.detector, right[i])) : 0.0f;
        const float peak = band.peak.push(std::max(std::max(0.0f, l), r));
        if (peak != band.lastPeak) {
            band.lastPeak = peak;
            band.levelDb = juce::Decibels::gainToDecibels(peak, kSilenceDb);
            const float over = s.below ? s.thresholdDb - band.levelDb : band.levelDb - s.thresholdDb;
            band.amountDb = dynamicAmountDb(over, s.ratio);
        }
        loudest = std::max(loudest, peak);
        const float target = std::min(band.amountDb, band.rangeDb);
        const float gap = band.offsetDb - target;
        band.offsetDb = std::abs(gap) < 1.0e-4f ? target : target + (gap < 0.0f ? band.attack : band.release) * gap;
    }
    for (auto& state : band.detectorState)
        state.tidy();
    const auto index = (size_t)(&band - bands_.data());
    gainNow_[index].store(band.designedGain, std::memory_order_relaxed);
    level_[index].store(juce::Decibels::gainToDecibels(loudest, kSilenceDb), std::memory_order_relaxed);
}

void EqDynamics::analyse(const juce::AudioBuffer<float>& buffer, int numAudioCh, int start, int numSamples) noexcept {
    jassert(numSamples <= maxBlock_);
    rangePhase_ = gridPhase_;
    for (auto& band : bands_) {
        if (!band.running)
            continue;
        const int source = band.settings.sourceChannel;
        const bool keyed = source >= 0 && source + 1 < buffer.getNumChannels();
        const int first = keyed ? source : 0;
        const bool stereo = keyed || numAudioCh > 1;
        analyseBand(band, buffer.getReadPointer(first, start),
                    stereo ? buffer.getReadPointer(first + 1, start) : nullptr, numSamples);
    }
    gridPhase_ = (gridPhase_ + numSamples) % kGridSamples;
}

// Between two grid points the coefficients move in a straight line: both ends are stable, and so is every point
// between them, so even a 0.1 ms attack bends the filter instead of stepping it.
void EqDynamics::process(int index, juce::dsp::IIR::Filter<float>& filter, float* coefs, float* data,
                         int numSamples) const noexcept {
    const auto& path = bands_[(size_t)index].path;
    for (int i = 0; i < numSamples;) {
        const int at = rangePhase_ + i;
        const auto& from = path[(size_t)(at / kGridSamples)];
        const auto& to = path[(size_t)(at / kGridSamples + 1)];
        const int step = at % kGridSamples;
        const int n = std::min(kGridSamples - step, numSamples - i);
        if (from == to) {
            std::copy(to.begin(), to.end(), coefs);
            for (int k = 0; k < n; ++k)
                data[i + k] = filter.processSample(data[i + k]);
        } else {
            for (int k = 0; k < n; ++k) {
                const float t = (float)(step + k + 1) / (float)kGridSamples;
                for (size_t c = 0; c < to.size(); ++c)
                    coefs[c] = from[c] + (to[c] - from[c]) * t;
                data[i + k] = filter.processSample(data[i + k]);
            }
        }
        i += n;
    }
}

} // namespace synth::eq
