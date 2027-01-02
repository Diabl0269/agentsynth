// SamplerGrainCloud.cpp -- the Sampler's grain pool: spawning on a clock, windowed reads, wrapping.
//
// Saved projects must render bit-identically (SamplerGranularGoldenTests), so the Hann path keeps its exact order
// and types: a grain with no pitch spread, no pan, no scan and the Hann shape runs the arithmetic it always did, and
// the second Random (pitch and pan) is drawn only while a spread is above 0, so the spray sequence never moves.
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include "Modules/Sampler/SamplerSampleData.h"
#include "Modules/Sampler/SamplerUnison.h"
#include "Music/PitchMovementSnap.h"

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

int GrainCloud::activeCount() const noexcept {
    int n = 0;
    for (const auto& g : grains)
        n += g.active ? 1 : 0;
    return n;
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
    // Under Unison the whole set needs room, checked before any draw so a skipped set leaves the sequence alone.
    const int copies = next.unison != nullptr ? juce::jlimit(1, GrainUnison::kMaxCopies, next.unison->count) : 1;
    std::array<Grain*, GrainUnison::kMaxCopies> slots{};
    int found = 0;
    for (auto& g : grains) {
        if (!g.active) {
            slots[(size_t)found++] = &g;
            if (found == copies)
                break;
        }
    }
    if (found < copies)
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
    if (next.pitchSpread > 0.0f || next.cableSemis != 0.0f) {
        // The same draw whether or not a key is on, so the switch never changes the random sequence.
        const float drawn = next.pitchSpread > 0.0f ? next.pitchSpread * ((motion.nextFloat() * 2.0f) - 1.0f) : 0.0f;
        const float semis =
            next.key != nullptr ? snapPitchMovement(next.heldNote, next.cableSemis + drawn, *next.key) : drawn;
        increment *= std::pow(2.0, (double)semis / 12.0);
    }
    const bool spread = next.stereoSpread > 0.0f;
    float panL = 1.0f, panR = 1.0f, pan = 0.0f;
    if (spread) {
        // Constant power, exactly 1.0 / 1.0 at the centre: L^2 + R^2 = 2 for every pan.
        pan = juce::jlimit(-1.0f, 1.0f, next.stereoSpread * ((motion.nextFloat() * 2.0f) - 1.0f));
        panL = std::sqrt(1.0f - pan);
        panR = std::sqrt(1.0f + pan);
    }
    const int length = juce::jmax(8, (int)(next.grainMs * 0.001 * sampleRate));

    float divisor = 1.0f;
    if (copies > 1) {
        // Copies start on the same frame and drift apart over the grain: judge how much they still add in phase over
        // the whole of it.
        const auto& u = *next.unison;
        const float theta = unisonDriftTheta(u.hzPerIncrement * (float)std::abs(increment), 0.5 * length / sampleRate,
                                             u.ratioSpan, copies);
        divisor = unisonGrainDivisor(u.power, u.pair, unisonGrainCoherence(theta, copies));
    }

    for (int c = 0; c < copies; ++c) {
        Grain& grain = *slots[(size_t)c];
        grain.panned = spread || copies > 1;
        grain.gainL = panL;
        grain.gainR = panR;
        grain.increment = increment;
        if (copies > 1) {
            grain.gainL *= next.unison->gainL[c] / divisor;
            grain.gainR *= next.unison->gainR[c] / divisor;
            grain.increment *= (double)next.unison->ratio[c];
        }
        grain.active = true;
        grain.shape = next.shape;
        grain.position = start;
        grain.elapsed = 0;
        grain.length = length;
    }
    if (feed_ != nullptr && feed_->wantsBirths())
        report(next, sampleRate, start, increment, pan, length, copies, divisor);
}

// The picture's view of one spawn: read-only arithmetic on what the spawn already drew.
void GrainCloud::report(const GrainSpawn& next, double sampleRate, double start, double increment, float pan,
                        int length, int copies, float divisor) noexcept {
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
    birth.copies = (std::uint8_t)copies;
    if (copies > 1) {
        const auto& u = *next.unison;
        float power = 0.0f, lowest = u.ratio[0], highest = u.ratio[0], sides = 0.0f;
        for (int c = 0; c < copies; ++c) {
            const float l = u.gainL[c] * u.gainL[c], r = u.gainR[c] * u.gainR[c];
            power += l + r;
            if (l + r > 0.0f)
                sides = juce::jmax(sides, std::abs(r - l) / (l + r));
            lowest = juce::jmin(lowest, u.ratio[c]);
            highest = juce::jmax(highest, u.ratio[c]);
        }
        birth.gain = std::sqrt(0.5f * power) / divisor;
        birth.spread = sides;
        birth.detune = lowest > 0.0f ? 12.0f * std::log2(highest / lowest) : 0.0f;
    }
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
