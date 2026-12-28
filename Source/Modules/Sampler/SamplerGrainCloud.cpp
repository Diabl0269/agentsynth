// SamplerGrainCloud.cpp -- the Sampler's grain pool: spawning on a clock, windowed reads, wrapping.
//
// Saved projects must render bit-identically (SamplerGranularGoldenTests), so the Hann path keeps its exact order
// and types: a grain with no pitch spread, no pan, no scan and the Hann shape runs the arithmetic it always did, and
// the second Random (pitch and pan) is drawn only while a spread is above 0, so the spray sequence never moves.
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include "Modules/Sampler/SamplerSampleData.h"

namespace synth::sampler {

namespace {

// Each shape's mean-square over a grain matched to Hann's 3/8, so a shape change keeps the cloud's loudness (grains
// sum incoherently). Checked by SamplerGranularMotion.EveryShapeIsZeroAtBothEndsAndMatchesHannsEnergy.
constexpr float kSmoothGain = 1.10955972f; // sqrt(0.375 / 0.3046), Blackman
constexpr float kSharpGain = 1.55812248f;  // sqrt(0.375 / 0.154464), the Sharp curve below
constexpr float kSharpAttack = 0.05f;      // fraction of the grain the Sharp shape rises over

} // namespace

float grainWindow(GrainShape shape, float phase) noexcept {
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
    switch (shape) {
    case GrainShape::Smooth:
        return kSmoothGain * (0.42f - 0.5f * std::cos(twoPi * phase) + 0.08f * std::cos(2.0f * twoPi * phase));
    case GrainShape::Sharp: {
        if (phase < kSharpAttack) {
            const float s = std::sin(juce::MathConstants<float>::halfPi * phase / kSharpAttack);
            return kSharpGain * s * s;
        }
        const float fall = 1.0f - (phase - kSharpAttack) / (1.0f - kSharpAttack);
        return kSharpGain * fall * fall * fall;
    }
    case GrainShape::Hann:
        break;
    }
    return 0.5f - 0.5f * std::cos(twoPi * phase);
}

void GrainCloud::reset() noexcept {
    if (feed_ != nullptr && anyActive())
        feed_->silenceVoice(voice_);
    clock = 0.0;
    for (auto& g : grains)
        g.active = false;
}

bool GrainCloud::anyActive() const noexcept {
    for (const auto& g : grains)
        if (g.active)
            return true;
    return false;
}

void GrainCloud::tick(const GrainSpawn& next, float density, double sampleRate, juce::Random& spray,
                      juce::Random& motion) noexcept {
    clock -= 1.0;
    if (clock <= 0.0) {
        spawn(next, sampleRate, spray, motion);
        clock += juce::jmax(1.0, sampleRate / (double)density);
    }
}

// `regionEnd` (in frames) is the upper bound of the source: grains start below it and wrap at it. When the pool is
// exhausted the grain is dropped: the cloud is already as dense as it gets. The scan offset moves the read centre
// on from Start and wraps back by the region's length, so a scan keeps travelling Start..End.
void GrainCloud::spawn(const GrainSpawn& next, double sampleRate, juce::Random& spray, juce::Random& motion) noexcept {
    Grain* slot = nullptr;
    for (auto& g : grains) {
        if (!g.active) {
            slot = &g;
            break;
        }
    }
    if (slot == nullptr)
        return;

    const float jitter = next.spray * ((spray.nextFloat() * 2.0f) - 1.0f);
    const double span = next.regionEnd;
    if (!(span > 0.0))
        return;
    // Position is a fraction of the whole sample, spray of [0, End]. Scaling the position instead of adding two
    // products keeps the ratio exactly 1.0 at End 100 %, so a project saved there renders bit for bit as before.
    double start = ((double)next.position * (next.sampleLength / span) + (double)jitter) * span;
    if (next.scanOffset != 0.0) {
        start += next.scanOffset;
        if (start >= span && next.regionLength > 0.0)
            start -= next.regionLength;
    }
    // Wrap rather than clamp, so spray near either end keeps scattering instead of piling up.
    start = std::fmod(start, span);
    if (start < 0.0)
        start += span;

    double increment = next.increment;
    if (next.pitchSpread > 0.0f) {
        const float semis = next.pitchSpread * ((motion.nextFloat() * 2.0f) - 1.0f);
        increment *= std::pow(2.0, (double)semis / 12.0);
    }
    float pan = 0.0f;
    slot->panned = next.stereoSpread > 0.0f;
    if (slot->panned) {
        // Constant power, exactly 1.0 / 1.0 at the centre: L^2 + R^2 = 2 for every pan.
        pan = juce::jlimit(-1.0f, 1.0f, next.stereoSpread * ((motion.nextFloat() * 2.0f) - 1.0f));
        slot->gainL = std::sqrt(1.0f - pan);
        slot->gainR = std::sqrt(1.0f + pan);
    }

    slot->active = true;
    slot->shape = next.shape;
    slot->position = start;
    slot->increment = increment;
    slot->elapsed = 0;
    slot->length = juce::jmax(8, (int)(next.grainMs * 0.001 * sampleRate));
    if (feed_ != nullptr && feed_->wantsBirths())
        report(next, sampleRate, start, increment, pan, slot->length);
}

// The picture's view of one spawn: read-only arithmetic on what the spawn already drew.
void GrainCloud::report(const GrainSpawn& next, double sampleRate, double start, double increment, float pan,
                        int length) noexcept {
    if (!(next.sampleLength > 0.0) || !(sampleRate > 0.0))
        return;
    const double speed = std::abs(increment);
    GrainBirth birth;
    birth.voice = (std::uint8_t)voice_;
    birth.shape = (std::uint8_t)next.shape;
    birth.start = (float)(start / next.sampleLength);
    birth.span = (float)(increment * (double)length / next.sampleLength);
    birth.seconds = (float)((double)length / sampleRate);
    birth.semitones = speed > 0.0 ? (float)(12.0 * std::log2(speed / feed_->getRateRatio())) : 0.0f;
    birth.pan = pan;
    feed_->push(birth);
}

void GrainCloud::render(const float* srcL, const float* srcR, int sampleFrames, double regionEnd, float& left,
                        float& right) noexcept {
    for (auto& g : grains) {
        if (!g.active)
            continue;
        if (regionEnd < 1.0) { // End pulled in to nothing: the cloud has no source left
            g.active = false;
            continue;
        }

        // Every shape is zero at both ends, so grains fade in and out with no discontinuity.
        const float phase = (float)g.elapsed / (float)g.length;
        const float window = g.shape == GrainShape::Hann
                                 ? 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * phase)
                                 : grainWindow(g.shape, phase);

        if (g.panned) {
            left += interpolateCatmullRom(srcL, sampleFrames, g.position) * (window * g.gainL);
            right += interpolateCatmullRom(srcR, sampleFrames, g.position) * (window * g.gainR);
        } else {
            left += interpolateCatmullRom(srcL, sampleFrames, g.position) * window;
            right += interpolateCatmullRom(srcR, sampleFrames, g.position) * window;
        }

        g.position += g.increment;
        if (g.position >= regionEnd || g.position < 0.0)
            g.position = std::fmod(std::fmod(g.position, regionEnd) + regionEnd, regionEnd);

        if (++g.elapsed >= g.length)
            g.active = false;
    }
}

} // namespace synth::sampler
