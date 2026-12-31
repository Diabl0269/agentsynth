// OscillatorModuleMono.cpp -- mono voice rendering, stereo placement and the global-parameter CV read.
// The class, channel map and poly rendering: OscillatorModule.h, OscillatorModulePoly.cpp.

#include "Modules/ModulationLaws.h"
#include "Modules/OscillatorModule.h"
#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Modules/RenderShortcuts.h"

// Modulated Unison/Detune/Pulse Width/Glide/Blend/Width, shared by both voice modes. Their CV (ch14-17) aliases
// the Audio R output block (kRightBase = 14) in both voice modes, so the caller MUST read this
// before it clears/writes those channels -- the same "read before this module overwrites its own
// input channel" rule ch0's Pitch-CV/Audio-L sharing relies on. Block-level only (first sample).
// The value is only sample 0, so it needs no whole-block "is it patched?" scan (that probe decides patched-ness for
// consumers of the whole block): an unpatched jack holds zeros, whose sample 0 is the same 0. The one difference is a
// sample 0 of -0.0f, which the scan called silent and read as +0.0f, so it is normalised to +0.0f here; a NaN stays.
// Detune is a frequency RATIO, not a level: a step in it changes each unison oscillator's phase
// increment while the phase itself stays continuous, so it cannot click and is not smoothed. Its CV
// adds cents linearly (+1.0 = 100 cents) whatever the knob's skew, so a patched CV sounds the same
// as before the knob was skewed. Pulse Width is smoothed downstream (fillPulseWidthRamp); Glide only
// sets the time of the next slide.
OscillatorModule::GlobalParamCV OscillatorModule::readGlobalParamCV(const juce::AudioBuffer<float>& buffer,
                                                                    int numSamples) const {
    const bool shortcut = synth::RenderShortcuts::enabled();
    auto first = [&](int channel) {
        if (shortcut) {
            const float v = channel < buffer.getNumChannels() ? buffer.getReadPointer(channel)[0] : 0.0f;
            return v != 0.0f ? v : 0.0f;
        }
        return channelHasSignal(buffer, channel, numSamples) ? buffer.getReadPointer(channel)[0] : 0.0f;
    };

    GlobalParamCV result;
    result.unisonCount = juce::jlimit(
        1, 8, (int)std::round(modulateNormalised(*unisonParam, (float)unisonParam->get(), first(kUnisonCVChannel))));
    result.detuneCents =
        juce::jlimit(0.0f, 100.0f, detuneParam->get() + first(kDetuneCVChannel) * synth::modlaw::kCentsPerCv);
    result.pulseWidthPercent =
        modulateNormalised(*pulseWidthParam, pulseWidthParam->get(), first(kPulseWidthCVChannel));
    result.glideSeconds = 0.001f * modulateNormalised(*glideParam, glideParam->get(), first(kGlideCVChannel));
    result.blend = modulateNormalised(*blendParam, blendParam->get(), first(kBlendCVChannel));
    result.width = modulateNormalised(*widthParam, widthParam->get(), first(kWidthCVChannel));
    result.fixedRateCv = first(kFixedRateCVChannel);
    return result;
}

// A note-on moves the pitch at its own sample. A Legato note that overlaps nothing jumps: the glide and the
// 5 ms smoother both land on it at once. Any other note slides (the glide time, or the smoother at Glide 0).
void OscillatorModule::applyPitchEvent(const PitchEvent& event, float glideSeconds) {
    const float freq = baseFrequencyHz(event.note);
    voices[0].smoothedFreq.setTargetValue(freq);
    if (event.jumps)
        voices[0].smoothedFreq.setCurrentAndTargetValue(freq);
    voices[0].glide.retarget(freq, event.jumps ? 0.0f : glideSeconds, currentSampleRate, glideTime(), glideCurve());
}

// ---------------------------------------------------------------------------
// Mono mode processing (voice 0 only, MIDI driven)
// ---------------------------------------------------------------------------
void OscillatorModule::processMonoMode(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ignoreUnused(midiMessages); // MIDI already processed in processBlock

    if (buffer.getNumChannels() == 0)
        return;

    int numSamples = buffer.getNumSamples();

    // The mod-CV inputs (ch1-5, Pan on ch6) share raw channels with outputs this module must leave
    // silent. The render below writes only ch0 and the Audio R block (ch14+), so it reads the CV in
    // place and clears ch1-6 afterwards; an unpatched jack (the whole-block guard) reads as null,
    // which every consumer treats exactly like a block of zeros. No per-block copy or allocation.
    int numCh = buffer.getNumChannels();
    const auto activeCV = [&](int ch) -> const float* {
        return channelHasSignal(buffer, ch, numSamples) ? buffer.getReadPointer(ch) : nullptr;
    };
    const float* cvWaveformCh = activeCV(1);
    const float* cvOctaveCh = activeCV(2);
    const float* cvCoarseCh = activeCV(3);
    const float* cvFineCh = activeCV(4);
    const float* cvLevelCh = activeCV(5);
    const float* cvPanCh = activeCV(modCVChannelFor(kJackPan, /*poly*/ false));

    // Unison/Detune/Pulse Width/Glide/Blend/Width CV (ch14-19) alias the Audio R output block -- must be read
    // before the clear below touches those channels. See readGlobalParamCV.
    const GlobalParamCV global = readGlobalParamCV(buffer, numSamples);
    fixedRateCv_ = global.fixedRateCv;
    cacheRestartCV(buffer, numSamples);

    // The Gate edges are found now, before the clear below wipes ch20: each one restarts voice 0 like a
    // MIDI note-on, through the same per-sample restart list.
    voices[0].gateEdges.scan(kGateBase < numCh ? buffer.getReadPointer(kGateBase) : nullptr, numSamples);
    for (int i = 0; i < voices[0].gateEdges.count; ++i)
        addRestartOffset(voices[0].gateEdges.offsets[(size_t)i], voices[0].gateEdges.leads[(size_t)i]);

    // Clear every output channel except the mod-CV inputs still to be read (cleared at the end).
    // Clearing a shared input channel only ever zeroes this node's private copy: the module declares
    // 28 output channels, so JUCE's AudioProcessorGraph makes a PRIVATE COPY of any CV channel that
    // a later node also consumes (addCopyChannelOp / isBufferNeededLater).
    // WARNING: this safety depends on the output declaration in the constructor -- do NOT reduce it.
    const int lastCVChannel = modCVChannelFor(kJackPan, /*poly*/ false);
    for (int ch = 0; ch < getTotalNumOutputChannels() && ch < numCh; ++ch)
        if (ch == 0 || ch > lastCVChannel)
            buffer.clear(ch, 0, numSamples);

    // The pitch at the block start is the note that was sounding before the block's own note-ons; each
    // pitch event then moves it at its own sample inside the loop. A voice that has played nothing yet starts
    // on its first note instead of gliding from the default pitch.
    const bool firstNote = !voices[0].glide.isPrimed() && numPitchEvents > 0;
    const float targetFreq = baseFrequencyHz(firstNote ? pitchEvents[0].note : noteAtBlockStart);
    const float minHz = minRenderHz();
    voices[0].smoothedFreq.setTargetValue(targetFreq);
    // Glide 0 leaves the pitch on the plain 5 ms frequency smoother (today's behaviour); above 0 the
    // voice slides in pitch over the set time instead and hands its pitch back to the smoother.
    voices[0].glide.retarget(targetFreq, global.glideSeconds, currentSampleRate, glideTime(), glideCurve());
    int nextPitchEvent = 0;
    const bool gliding = global.glideSeconds > 0.0f;
    float lastBaseFreq = targetFreq;

    const synth::PitchKey* key = movementKey();
    int heldNote = juce::roundToInt(firstNote ? pitchEvents[0].note : noteAtBlockStart);

    int baseWaveform = waveformParam->getIndex();

    const float* cvPitchCh = nullptr; // Mono mode ignores pitch CV
    auto* ch0 = buffer.getWritePointer(0);

    const int unisonCount = global.unisonCount;

    const int levelLen = std::max(1, std::min(numSamples, 4096));
    fillLevelRamp(levelLen);
    fillPulseWidthRamp(levelLen, global.pulseWidthPercent);
    prepareUnisonMix(unisonCount, numSamples, global.blend, global.width);

    // Each unison voice's detune ratio is a block constant: computed once here, not per sample.
    float detuneRatios[MAX_UNISON];
    fillUnisonRatios(detuneRatios, unisonCount, unisonMix.renderCount, global.detuneCents);

    // With Width above 0 the stack renders to Audio R as well; Pan then scales both legs in place.
    const bool rightRendered = unisonMix.stereo && numCh > kRightBase;
    float* chR = rightRendered ? buffer.getWritePointer(kRightBase) : nullptr;
    int nextRestart = 0;

    for (int i = 0; i < numSamples; ++i) {
        // A note-on restarts the phases at its own sample.
        while (nextRestart < numRestarts && restartOffsets[(size_t)nextRestart] <= i) {
            restartVoice(voices[0], /*fadeFromOld*/ true, restartLeads[(size_t)nextRestart], i);
            ++nextRestart;
        }

        while (nextPitchEvent < numPitchEvents && pitchEvents[(size_t)nextPitchEvent].offset <= i) {
            heldNote = juce::roundToInt(pitchEvents[(size_t)nextPitchEvent].note);
            applyPitchEvent(pitchEvents[(size_t)nextPitchEvent++], global.glideSeconds);
        }

        float baseFreq = gliding ? voices[0].glide.nextFrequency() : voices[0].smoothedFreq.getNextValue();
        lastBaseFreq = baseFreq;

        float cvPitch = cvPitchCh ? cvPitchCh[i] : 0.0f;
        float freq = baseFreq;

        float extraPitchShift = 0.0f;

        if (key != nullptr) {
            extraPitchShift += synth::tuneMovementInKey(cvOctaveCh ? cvOctaveCh[i] : 0.0f,
                                                        cvCoarseCh ? cvCoarseCh[i] : 0.0f, heldNote, *key);
        } else {
            if (cvOctaveCh) {
                int octShift = static_cast<int>(std::round(cvOctaveCh[i] * synth::modlaw::kOctavesPerCv));
                extraPitchShift += octShift * 12.0f;
            }
            if (cvCoarseCh) {
                int coarseShift = static_cast<int>(std::round(cvCoarseCh[i] * synth::modlaw::kSemitonesPerCv));
                extraPitchShift += coarseShift;
            }
        }
        if (cvFineCh) {
            float fineShift = cvFineCh[i] * synth::modlaw::kCentsPerCv;
            extraPitchShift += fineShift / 100.0f;
        }

        if (extraPitchShift != 0.0f) {
            freq = freq * std::pow(2.0f, extraPitchShift / 12.0f);
        }

        if (cvPitch != 0.0f) {
            float clampedCV = juce::jlimit(-5.0f, 5.0f, cvPitch);
            float totalMod = clampedCV * 2.0f; // up to 2 octaves shift
            freq = freq * std::exp2(totalMod);
        }
        freq = juce::jlimit(minHz, 20000.0f, freq);

        int waveform = baseWaveform;
        if (cvWaveformCh) {
            int waveShift = static_cast<int>(std::round(cvWaveformCh[i] * 3.0f));
            waveform = juce::jlimit(0, 3, waveform + waveShift);
        }

        float dt = static_cast<float>(freq / currentSampleRate);

        if (waveform != voices[0].previousWaveform) {
            voices[0].fadingFromWaveform = voices[0].previousWaveform;
            voices[0].crossfadeSamplesRemaining = CROSSFADE_SAMPLES;
            voices[0].previousWaveform = waveform;
        }

        float level = levelRamp[(size_t)std::min(i, levelLen - 1)];
        const float pulseWidth = pulseWidthRamp[(size_t)std::min(i, levelLen - 1)];
        if (cvLevelCh)
            level = juce::jlimit(0.0f, 1.0f, level + cvLevelCh[i]);

        const float waveformAlpha = voices[0].crossfadeSamplesRemaining > 0
                                        ? static_cast<float>(voices[0].crossfadeSamplesRemaining) / CROSSFADE_SAMPLES
                                        : 0.0f;
        const StackContext stack{
            detuneRatios, unisonMix.renderCount, dt, waveform, voices[0].fadingFromWaveform, waveformAlpha, pulseWidth};
        const StackSample stackOut = renderStack(voices[0], stack, i);

        if (voices[0].crossfadeSamplesRemaining > 0)
            --voices[0].crossfadeSamplesRemaining;

        ch0[i] = stackOut.left * level;
        if (chR != nullptr)
            chR[i] = stackOut.right * level;
    }

    if (gliding)
        voices[0].smoothedFreq.setCurrentAndTargetValue(lastBaseFreq);

    // Place the finished mono voice across Audio L / Audio R. Done as a post-pass rather than
    // inside the render loop so the generator stays byte-identical to the plain mono path.
    fillPanRamp(numSamples);
    placeVoiceInStereo(buffer, /*voiceIndex*/ 0, numSamples, cvPanCh, numSamples, rightRendered);
    for (int ch = 1; ch <= lastCVChannel && ch < numCh; ++ch)
        buffer.clear(ch, 0, numSamples);

    getPitchKey()->noteHeld(heldNote);

    // Push to visual buffer
    if (auto* vb = getVisualBuffer())
        vb->pushBlock(ch0, numSamples);
}

// ---------------------------------------------------------------------------
// Stereo placement
// ---------------------------------------------------------------------------
// -------------------------------------------------------------------------
/** Splits voice `voiceIndex`, rendered in place on its Audio L channel, across Audio L and the
    matching Audio R channel at kRightBase + voiceIndex.

    `panCV` may be null; `panCVLength` is how many samples of it are valid (the poly cache is
    capped at 4096, so a longer block holds the last cached value rather than reading past it).

    The balance law (ModuleBase::panGains) leaves both legs at unity when centred, so at the
    default Pan of 0 Audio L carries exactly what it carried while this module was mono and
    Audio R is a bit-identical copy of it. When `rightRendered` the stack already wrote its own right
    leg (Width above 0), so Pan scales the two legs in place instead of splitting one. */
void OscillatorModule::placeVoiceInStereo(juce::AudioBuffer<float>& buffer, int voiceIndex, int numSamples,
                                          const float* panCV, int panCVLength, bool rightRendered) {
    const int rightCh = kRightBase + voiceIndex;
    if (voiceIndex >= buffer.getNumChannels() || rightCh >= buffer.getNumChannels())
        return;

    float* left = buffer.getWritePointer(voiceIndex);
    float* right = buffer.getWritePointer(rightCh);

    // Reads the block's smoothed pan ramp (fillPanRamp — materialised once, before the voice
    // loop) so an automated Pan step glides instead of clicking (AutomationZipperTest).
    const int rampLast = std::min(std::max(0, numSamples - 1), (int)panRamp.size() - 1);
    const bool hasCV = (panCV != nullptr && panCVLength > 0);
    // A collapsed poly jack carries only Audio L, so a balance would just fade it out (silent at full
    // right): the pan rests there. A collapsed mono jack owns both legs, so Pan balances them as when split.
    if (!rightLegHeard() || (!hasCV && panRamp[0] == 0.0f && panRamp[(size_t)rampLast] == 0.0f)) {
        if (!rightRendered)
            juce::FloatVectorOperations::copy(right, left, numSamples);
        return;
    }

    for (int i = 0; i < numSamples; ++i) {
        float gainL = 1.0f;
        float gainR = 1.0f;
        panGains(panRamp[(size_t)std::min(i, rampLast)] + (hasCV ? panCV[std::min(i, panCVLength - 1)] : 0.0f), gainL,
                 gainR);
        const float sampleRight = rightRendered ? right[i] : left[i];
        left[i] = left[i] * gainL;
        right[i] = sampleRight * gainR;
    }
}
