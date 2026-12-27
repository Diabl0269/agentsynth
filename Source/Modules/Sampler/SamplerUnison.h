#pragma once

// The Sampler's unison: copies of one recording read at detuned rates. The gains, detune and pan come from the shared
// unison maths (UnisonVoicing.h, UnisonMix.h); what differs from an oscillator is that every copy starts at the same
// place in the same recording, so the copies add in phase until detune pulls them apart.
// docs/modules/sampler-unison.md. Include from .cpp files only: it brings the unison maths, which headers must not.

#include "Modules/Oscillator/PitchGlide.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/Sampler/SamplerVoicePool.h"
#include "Modules/UnisonMix.h"
#include <juce_core/juce_core.h>

namespace synth::sampler {

/** Each copy's target gain on each leg: its Blend level times its Width pan; 0 beyond `count`. */
inline void unisonTargets(const UnisonSpec& spec, float* left, float* right) noexcept {
    for (int u = 0; u < synth::kMaxUnisonVoices; ++u) {
        float panL = 0.0f, panR = 0.0f, level = 0.0f;
        if (u < spec.count) {
            synth::unisonPanGains(u, spec.count, spec.width, panL, panR);
            level = synth::unisonBlendGain(u, spec.count, spec.blend);
        }
        left[u] = level * panL;
        right[u] = level * panR;
    }
}

/** Rate ratio of every copy. A copy that is leaving keeps the detune of the outermost one that stays. */
inline void unisonRatios(const UnisonSpec& spec, float* ratios) noexcept {
    for (int u = 0; u < synth::kMaxUnisonVoices; ++u)
        ratios[u] = synth::unisonDetuneRatio(spec.detuneCents, std::min(u, spec.count - 1), spec.count);
}

/** The frequency a MIDI note number (fractions allowed) sounds at. */
inline float unisonNoteHz(float note) noexcept { return 440.0f * std::exp2((note - 69.0f) / 12.0f); }

/** Radians neighbouring copies of a tone at `hz` have drifted apart `seconds` after starting together. */
inline float unisonDriftTheta(float hz, double seconds, float ratioSpan, int count) noexcept {
    return count < 2 ? 0.0f : juce::MathConstants<float>::twoPi * hz * (float)seconds * ratioSpan / (float)(count - 1);
}

/** `previous` moved towards `target` by no more than 1.0 per 20 ms, so a Detune or Unison change never steps the
    level. */
inline float unisonSlew(float previous, float target, int numSamples, double sampleRate) noexcept {
    const float maxMove = (float)((double)numSamples / (2.0 * synth::UnisonMix::kFadeSeconds * sampleRate));
    return previous + juce::jlimit(-maxMove, maxMove, target - previous);
}

/** The gains of a unison stack over one stretch of samples. */
struct UnisonStack {
    synth::UnisonMix mix;
    float ratios[synth::kMaxUnisonVoices]{};
    float ratioSpan = 0.0f;
    int count = 1;
    bool active = false; // copies sound, or are still fading out

    void reset() noexcept { *this = {}; }

    /** Advances the gains by `numSamples`. False when there is one copy and nothing fading: the caller then renders
        as it does without unison. While nothing `sounding` the gains jump to their targets. */
    bool advance(const UnisonSpec& spec, int numSamples, double sampleRate, bool sounding) noexcept {
        if (spec.count <= 1 && (!active || !sounding)) {
            active = false;
            count = 1;
            return false;
        }
        float targetL[synth::kMaxUnisonVoices], targetR[synth::kMaxUnisonVoices];
        if (!sounding) {
            mix = {};
        } else if (!active) { // copies join a sounding note: fade them in from the single copy
            mix = {};
            unisonTargets(UnisonSpec{}, targetL, targetR);
            mix.advance(targetL, targetR, 1, numSamples, sampleRate);
        }
        count = juce::jlimit(1, synth::kMaxUnisonVoices, spec.count);
        UnisonSpec limited = spec;
        limited.count = count;
        unisonTargets(limited, targetL, targetR);
        mix.advance(targetL, targetR, count, numSamples, sampleRate);
        unisonRatios(limited, ratios);
        ratioSpan = ratios[count - 1] - ratios[0];
        active = !(count == 1 && mix.renderCount == 1 && mix.leftStart[0] == 1.0f && mix.leftStep[0] == 0.0f &&
                   mix.rightStart[0] == 1.0f && mix.rightStep[0] == 0.0f);
        return active;
    }
};

/** The heads' coherence after `numSamples` more, for a tone at `hz`. */
inline float advanceCoherence(UnisonHeads& heads, const UnisonStack& stack, float hz, int numSamples,
                              double sampleRate) noexcept {
    heads.driftSamples = std::min(heads.driftSamples + numSamples, 1 << 28);
    if (stack.count >= 2) { // one copy left while the others fade: hold, so the level never steps
        const float theta = unisonDriftTheta(hz, heads.driftSamples / sampleRate, stack.ratioSpan, stack.count);
        heads.coherence =
            unisonSlew(heads.coherence, synth::unisonDriftCoherence(theta, stack.count), numSamples, sampleRate);
    }
    return heads.coherence;
}

/** Everything unison and Note Glide add to the Sampler module. Behind a pointer: the module's header is widely
    included and names only the type. */
struct ModuleUnison {
    UnisonSpec spec;   // the knobs after their CV
    UnisonStack stack; // Sample mode's copy gains
    UnisonHeads heads; // and read heads; the module's `playhead` is the first
    GrainUnison grains;
    float glideSeconds = 0.0f;
    synth::PitchGlide glide; // fed the note's rate ratio against middle C
    float glideTarget = 1.0f;
};

static_assert(UnisonHeads::kMaxHeads == synth::kMaxUnisonVoices);
static_assert(GrainUnison::kMaxCopies == synth::kMaxUnisonVoices);

} // namespace synth::sampler
