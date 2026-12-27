// SamplerModuleUnison.cpp -- Unison and Note Glide: the knobs, the Sample-mode read heads, what a Granular grain
// copies, and the slide between notes. Instrument mode's copies live in SamplerVoicePool.cpp.
//
// With Unison 1 and Note Glide 0 nothing here changes the render: saved projects stay bit-identical.
#include "Modules/ModulationLaws.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/SamplerModule.h"
#include "SamplerSampleBlock.h"

static_assert(synth::sampler::GrainUnison::kMaxCopies == synth::kMaxUnisonVoices);

namespace {
constexpr float kMaxNoteGlideMs = 2000.0f; // the Oscillator's Glide range
}

void SamplerModule::GranularDelete::operator()(synth::sampler::GrainUnison* unison) const noexcept { delete unison; }

// Appended after every older parameter, so saved projects keep their order. Names, ranges, defaults and value text are
// the Oscillator's.
void SamplerModule::addUnisonParameters() {
    grainUnison.reset(new synth::sampler::GrainUnison());
    addParameter(unisonParam = new juce::AudioParameterInt(juce::ParameterID("unison", 1), "Unison", 1,
                                                           synth::kMaxUnisonVoices, 1));
    juce::NormalisableRange<float> detuneRange(0.0f, 100.0f);
    detuneRange.setSkewForCentre(25.0f);
    addParameter(detuneParam = new juce::AudioParameterFloat(
                     "detune", "Detune", detuneRange, synth::kDefaultUnisonDetuneCents, synth::centsAttributes()));
    addParameter(blendParam = synth::newFractionParameter("blend", "Blend", synth::kDefaultUnisonBlend));
    addParameter(widthParam = synth::newFractionParameter("width", "Width", synth::kDefaultUnisonWidth));
    // Its own parameter rather than Instrument's "glide": a saved project may hold a `glide` set in Instrument mode,
    // which must stay unheard in Sample and Granular.
    addParameter(noteGlideParam = new juce::AudioParameterFloat("sampleGlide", "Note Glide",
                                                                juce::NormalisableRange<float>(0.0f, kMaxNoteGlideMs),
                                                                0.0f, synth::millisecondsAttributes()));
}

void SamplerModule::readUnisonInputs(const juce::AudioBuffer<float>& buffer) {
    const auto cv = [&](int channel) { return synth::sampler::blockMean(buffer, channel); };
    blockUnison.count =
        juce::jlimit(1, synth::kMaxUnisonVoices,
                     juce::roundToInt(modulateNormalised(*unisonParam, (float)unisonParam->get(), cv(kUnisonCVCh))));
    blockUnison.detuneCents =
        juce::jlimit(0.0f, 100.0f, detuneParam->get() + cv(kDetuneCVCh) * synth::modlaw::kCentsPerCv);
    blockUnison.blend = modulateNormalised(*blendParam, blendParam->get(), cv(kBlendCVCh));
    blockUnison.width = modulateNormalised(*widthParam, widthParam->get(), cv(kWidthCVCh));
    blockGlideSeconds = 0.001f * modulateNormalised(*noteGlideParam, noteGlideParam->get(), cv(kNoteGlideCVCh));
}

void SamplerModule::beginUnisonBlock(SampleBlock& b, int numSamples) {
    b.stacked = false;
    if (b.granular)
        sampleStack.reset();
    else
        b.stacked = sampleStack.advance(blockUnison, numSamples, currentSampleRate, playhead >= 0.0 && envelope > 0.0f);

    auto& copies = *grainUnison;
    copies.count = blockUnison.count;
    if (copies.count <= 1)
        return;
    float left[synth::kMaxUnisonVoices], right[synth::kMaxUnisonVoices];
    synth::sampler::unisonTargets(blockUnison, left, right);
    synth::UnisonMix mix; // fresh, so it lands on the targets: a grain keeps the gains it was born with
    mix.advance(left, right, copies.count, 1, currentSampleRate);
    float ratios[synth::kMaxUnisonVoices];
    synth::sampler::unisonRatios(blockUnison, ratios);
    // The pool fits fewer sets than single grains; a dense cloud is made up for the ones it cannot hold, so turning
    // Unison up does not turn the cloud down.
    const float overlap = juce::jmax(1.0f, b.baseDensity * b.baseGrainMs * 0.001f);
    const float room = (float)(kMaxGrains / copies.count);
    const float makeUp = std::sqrt(juce::jmin(overlap, (float)kMaxGrains) / juce::jmin(overlap, room));
    for (int u = 0; u < synth::kMaxUnisonVoices; ++u) {
        copies.ratio[u] = ratios[u];
        copies.gainL[u] = left[u] * makeUp;
        copies.gainR[u] = right[u] * makeUp;
    }
    copies.power = mix.sumStart;
    copies.pair = mix.pairStart;
    copies.ratioSpan = ratios[copies.count - 1] - ratios[0];
    copies.hzPerIncrement = synth::sampler::unisonNoteHz(b.effectiveRootNote) / (float)b.rateRatio;
}

void SamplerModule::renderSampleHeads(SampleBlock& b, int i, double increment, double regionStart, double regionEnd,
                                      float& left, float& right) {
    const auto& mix = sampleStack.mix;
    const int copies = mix.renderCount;
    sampleHeads.join(copies, playhead);
    const float hz = synth::sampler::unisonNoteHz(b.effectiveRootNote) * (float)(increment / b.rateRatio);
    const float coherence = sampleHeads.advanceCoherence(sampleStack, hz, 1, currentSampleRate);
    const float fadeStep = 1.0f / (float)kFadeSamples;

    bool running = false;
    for (int u = 0; u < copies; ++u) {
        double& head = u == 0 ? playhead : sampleHeads.position[u];
        const float fade = sampleHeads.fade[u];
        if (fade > 0.0f) {
            left += interpolate(b.srcL, b.sampleFrames, head) * fade * (mix.leftStart[u] + mix.leftStep[u] * (float)i);
            right +=
                interpolate(b.srcR, b.sampleFrames, head) * fade * (mix.rightStart[u] + mix.rightStep[u] * (float)i);
        }
        const double step = increment * (double)sampleStack.ratios[u];
        const bool ranOff = b.reverse ? advanceReverse(head, step, regionStart, regionEnd, b.looping)
                                      : advanceForward(head, step, regionStart, regionEnd, b.looping, b.sampleFrames);
        sampleHeads.ended[u] = ranOff || (sampleHeads.ended[u] && !b.looping);
        running = running || !sampleHeads.ended[u];
    }
    // A copy that ends while others play ramps out by itself; the last ones ride the note's own ramp.
    if (running)
        for (int u = 0; u < copies; ++u)
            sampleHeads.fade[u] =
                juce::jlimit(0.0f, 1.0f, sampleHeads.fade[u] + (sampleHeads.ended[u] ? -fadeStep : fadeStep));
    else
        envelopeTarget = 0.0f;

    const float divisor = mix.divisorAt((float)i, coherence);
    left /= divisor;
    right /= divisor;
}

// The slide is a rate ratio against the newest note, so Pitch, Fine, Root Note and their CV stay instant.
double SamplerModule::glidedIncrement(double increment) {
    return noteGlide.isGliding() ? increment * (double)(noteGlide.nextFrequency() / glideTarget) : increment;
}

void SamplerModule::retargetGlide() {
    glideTarget = std::exp2((midiNote - 60.0f) / 12.0f);
    noteGlide.retarget(glideTarget, blockGlideSeconds, currentSampleRate);
}
