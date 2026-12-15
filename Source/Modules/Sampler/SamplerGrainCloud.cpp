// SamplerGrainCloud.cpp -- the Sampler's grain pool: spawning on a clock, Hann-windowed reads, wrapping.
//
// Saved projects must render bit-identically (SamplerGranularGoldenTests), so the arithmetic below keeps its exact
// order and types; a change that moves a rounding step changes every saved Granular patch.
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/Sampler/SamplerSampleData.h"

namespace synth::sampler {

void GrainCloud::reset() noexcept {
    clock = 0.0;
    for (auto& g : grains)
        g.active = false;
}

void GrainCloud::tick(const GrainSpawn& next, float density, double sampleRate, juce::Random& spray) noexcept {
    clock -= 1.0;
    if (clock <= 0.0) {
        spawn(next, sampleRate, spray);
        clock += juce::jmax(1.0, sampleRate / (double)density);
    }
}

// `regionEnd` (in frames) is the upper bound of the source: grains start below it and wrap at it. When the pool is
// exhausted the grain is dropped: the cloud is already as dense as it gets.
void GrainCloud::spawn(const GrainSpawn& next, double sampleRate, juce::Random& spray) noexcept {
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
    double start = ((double)next.position + (double)jitter) * span;
    // Wrap rather than clamp, so spray near either end keeps scattering instead of piling up.
    start = std::fmod(start, span);
    if (start < 0.0)
        start += span;

    slot->active = true;
    slot->position = start;
    slot->increment = next.increment;
    slot->elapsed = 0;
    slot->length = juce::jmax(8, (int)(next.grainMs * 0.001 * sampleRate));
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

        // Hann window: zero at both ends, so grains fade in and out with no discontinuity.
        const float phase = (float)g.elapsed / (float)g.length;
        const float window = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * phase);

        left += interpolateCatmullRom(srcL, sampleFrames, g.position) * window;
        right += interpolateCatmullRom(srcR, sampleFrames, g.position) * window;

        g.position += g.increment;
        if (g.position >= regionEnd || g.position < 0.0)
            g.position = std::fmod(std::fmod(g.position, regionEnd) + regionEnd, regionEnd);

        if (++g.elapsed >= g.length)
            g.active = false;
    }
}

} // namespace synth::sampler
