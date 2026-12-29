// ParametricEQModule rendering: preparing the stages, reading the knobs and CV, rewriting coefficients once a block,
// running each enabled band's stages, and the solo audition. docs/modules/fx-modules.md#parametric-eq-module.
#include "Modules/FX/ParametricEQ/ParametricEQDynamics.h"
#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include "Modules/FX/ParametricEQ/ParametricEQPreview.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Transport/TransportService.h"

// Everything the audio thread touches is allocated here: every band's stages for both channels (24 x 8 x 2 filters,
// 24 x 8 coefficient sets), the solo filter and the solo's dry-copy buffer. processModuleBlock only rewrites the
// coefficients' raw values in place. Coefficients are shared between the two channels: juce::dsp::IIR keeps its filter
// state in the Filter, not the Coefficients, so this is safe (it is what ProcessorDuplicator does). Every stage keeps
// the order-2 layout, a first-order stage included, so a Filter never re-sizes its state.
void ParametricEQModule::prepareToPlay(double sampleRate, int samplesPerBlock) {
    prepareOutputStage(sampleRate, samplesPerBlock);
    lastSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    const int blockSize = std::max(1, samplesPerBlock);
    juce::dsp::ProcessSpec monoSpec{lastSampleRate, static_cast<juce::uint32>(blockSize), 1};

    for (int b = 0; b < kMaxBands; ++b) {
        for (int s = 0; s < kMaxStages; ++s) {
            coefficients[(size_t)b][(size_t)s] = new Coefs(1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
            for (int ch = 0; ch < kNumAudioChannels; ++ch) {
                auto& filter = filters[(size_t)ch][(size_t)b][(size_t)s];
                filter.prepare(monoSpec);
                filter.coefficients = coefficients[(size_t)b][(size_t)s];
                filter.reset();
            }
        }
        activeStages[(size_t)b] = 0;
    }
    for (size_t set = 0; set < 2; ++set) {
        soloCoefficients[set] = new Coefs(1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        for (auto& filter : soloFilters[set]) {
            filter.prepare(monoSpec);
            filter.coefficients = soloCoefficients[set];
            filter.reset();
        }
        soloScratch[set].setSize(kNumAudioChannels, blockSize, false, true, false);
    }
    appliedSolo = -1;
    soloSet = 0;
    soloFading = false;
    fadeToBand = -1;
    soloBlend.reset(lastSampleRate, kSoloFadeSeconds);
    soloBlend.setCurrentAndTargetValue(0.0f);
    soloMix.reset(lastSampleRate, kSoloFadeSeconds);
    soloMix.setCurrentAndTargetValue(0.0f);
    auditionsOff = false;
    preview->prepare(lastSampleRate);
    dynamics->prepare(lastSampleRate, blockSize);

    // Every band's Freq / Gain / Q is smoothed: swapping a stage's coefficients wholesale puts a step in the output.
    // Snapped to the knobs here so a static render is bit-identical.
    for (int b = 0; b < kMaxBands; ++b) {
        smoothedFreq[(size_t)b].reset(lastSampleRate, 0.02);
        smoothedGain[(size_t)b].reset(lastSampleRate, 0.02);
        smoothedQ[(size_t)b].reset(lastSampleRate, 0.02);
        smoothedFreq[(size_t)b].setCurrentAndTargetValue(bands[(size_t)b].freq->get());
        smoothedGain[(size_t)b].setCurrentAndTargetValue(bands[(size_t)b].gain->get());
        smoothedQ[(size_t)b].setCurrentAndTargetValue(bands[(size_t)b].q->get());
    }
    smoothedOutputGain.reset(lastSampleRate, 0.02);
    smoothedOutputGain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(outputGainParam->get()));

    updateCoefficients(0);
}

void ParametricEQModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // Borrow Left into Right's raw channel while Dual I/O is split and only Left is patched; before the bypass/mute
    // branches so both see a filled Right leg exactly as if the user had cabled it.
    applyLeftRightNormalling(buffer);
    juce::ignoreUnused(midiMessages);

    if (isBypassed()) {
        // Dry pass-through; clear CV channels so mod signals don't leak downstream as audio (none today: see
        // clearCvOutputs).
        clearCvOutputs(buffer);
        restDynamics();
        if (auto* vb = getVisualBuffer(); vb != nullptr && buffer.getNumChannels() > 0)
            vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                         isDualIO() ? rightAudioLegChannel() : 0, buffer.getNumSamples());
        return;
    }
    if (isMuted()) {
        buffer.clear();
        restDynamics();
        if (auto* vb = getVisualBuffer())
            vb->pushConstant(0.0f, buffer.getNumSamples());
        return;
    }

    const int numSamples = buffer.getNumSamples();
    const int numAudioCh = std::min(kNumAudioChannels, buffer.getNumChannels());
    if (numSamples == 0 || numAudioCh == 0)
        return;

    readTargetsAndCV(buffer, numSamples);

    // Coefficients update once per block from the smoothed values: with 20 ms smoothing the per-block step is small
    // enough that swapping coefficients wholesale is inaudible, and the inner loops stay plain biquads.
    moveSmoothers(numSamples);
    auditionsOff = areAuditionsSuspended();
    if (auditionsOff)
        dropAuditions();
    else
        preview->advance(numSamples);
    updateCoefficients(numSamples);

    if (appliedSolo >= 0)
        renderSoloed(buffer, numAudioCh, numSamples);
    else
        renderBands(buffer, numAudioCh, 0, numSamples);

    // Output gain, per sample so the smoothing applies.
    for (int i = 0; i < numSamples; ++i) {
        const float g = smoothedOutputGain.getNextValue();
        for (int ch = 0; ch < numAudioCh; ++ch)
            buffer.getWritePointer(ch)[i] *= g;
    }

    if (auto* vb = getVisualBuffer())
        vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(), isDualIO() ? rightAudioLegChannel() : 0,
                     numSamples);

    clearCvOutputs(buffer);
}

// A band that is off is silent, so it may jump: its frequency and Q are where they should be the moment it comes on,
// and its gain then rises from 0 dB. A slot used before would otherwise slide in from its old place.
void ParametricEQModule::moveSmoothers(int numSamples) noexcept {
    for (int band = 0; band < kMaxBands; ++band) {
        const auto b = (size_t)band;
        const bool on = bands[b].on->get();
        if (!on || activeStages[b] == 0) {
            smoothedFreq[b].setCurrentAndTargetValue(smoothedFreq[b].getTargetValue());
            smoothedQ[b].setCurrentAndTargetValue(smoothedQ[b].getTargetValue());
            const float gain = smoothedGain[b].getTargetValue();
            smoothedGain[b].setCurrentAndTargetValue(on ? 0.0f : gain);
            smoothedGain[b].setTargetValue(gain);
        }
        smoothedFreq[b].skip(numSamples);
        smoothedGain[b].skip(numSamples);
        smoothedQ[b].skip(numSamples);
    }
}

// The transport says so, not this module's own non-realtime flag: the graph hands that flag only to the modules it
// already holds, so one added or loaded after the host went offline would miss it. Asked only while something is
// being auditioned.
bool ParametricEQModule::areAuditionsSuspended() const noexcept {
    if (audition.load(std::memory_order_relaxed) < 0 && appliedSolo < 0 && !preview->isActive())
        return false;
    const auto* transport = dynamic_cast<const synth::TransportService*>(getPlayHead());
    return transport != nullptr && transport->areAuditionsSuspended();
}

// At once, not faded: a fade would be printed into the first milliseconds of the file.
void ParametricEQModule::dropAuditions() noexcept {
    preview->silence();
    appliedSolo = -1;
    soloFading = false;
    fadeToBand = -1;
    soloMix.setCurrentAndTargetValue(0.0f);
}

// Only channels below the output count can reach a cable. The 75 CV channels above it are input-only: JUCE hands an
// unpatched one the graph's shared empty buffer and a patched one its source's buffer, copied only below the output
// count, so clearing them was ~38 k floats of wasted stores per block per EQ and could wipe a CV another node still
// reads. With the two outputs both audio, this clears nothing; it stays for an output added later.
void ParametricEQModule::clearCvOutputs(juce::AudioBuffer<float>& buffer) const noexcept {
    const int end = std::min(buffer.getNumChannels(), getTotalNumOutputChannels());
    for (int ch = kNumAudioChannels; ch < end; ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());
}

// Per-block CV, RMS-gated like the rest of the FX suite. Channels 2-5 drive the two bells (bands 2-3) through their
// bespoke exponential/linear curves; 6-14 drive B1/B4 Freq+Gain, every original band's Q and Output in the normalised
// convention (docs/modules/modulation.md#cv-in-normalised-units). `base` is each parameter's KNOB value, never the
// smoother's own: with no CV patched that would make the target the smoother itself and freeze it. Each active flag
// is published so getBandSnapshots() overlays the CV-resolved value. Bands 5-24 read channels past Pan (knob-only).
void ParametricEQModule::readTargetsAndCV(const juce::AudioBuffer<float>& buffer, int numSamples) {
    for (int b = 0; b < kMaxBands; ++b) {
        smoothedFreq[(size_t)b].setTargetValue(bands[(size_t)b].freq->get());
        smoothedGain[(size_t)b].setTargetValue(bands[(size_t)b].gain->get());
        smoothedQ[(size_t)b].setTargetValue(bands[(size_t)b].q->get());
    }
    for (int i = 0; i < kNumBellBands; ++i) {
        const auto b = (size_t)kBellBandIndex[i];
        const float cvFreq = readCV(buffer, 2 + i * 2, numSamples);
        const float cvGain = readCV(buffer, 3 + i * 2, numSamples);
        smoothedFreq[b].setTargetValue(applyFreqCV(bands[b].freq->get(), cvFreq));
        smoothedGain[b].setTargetValue(applyGainCV(bands[b].gain->get(), cvGain));
        // readCV returns exactly 0 for an unpatched (gated) jack.
        const bool bellActive = (cvFreq != 0.0f || cvGain != 0.0f);
        freqCVActive[b].store(bellActive, std::memory_order_relaxed);
        gainCVActive[b].store(bellActive, std::memory_order_relaxed);
    }

    auto normalised = [&](int band, juce::AudioParameterFloat& param, int channel, auto& smoother, auto& active) {
        const float cv = blockCV(buffer, channel);
        smoother[(size_t)band].setTargetValue(modulateNormalised(param, param.get(), cv));
        active[(size_t)band].store(cv != 0.0f, std::memory_order_relaxed);
    };
    normalised(0, *bands[0].freq, 6, smoothedFreq, freqCVActive);
    normalised(0, *bands[0].gain, 7, smoothedGain, gainCVActive);
    normalised(3, *bands[3].freq, 8, smoothedFreq, freqCVActive);
    normalised(3, *bands[3].gain, 9, smoothedGain, gainCVActive);
    for (int b = 0; b < kOriginalBands; ++b)
        normalised(b, *bands[(size_t)b].q, 10 + b, smoothedQ, qCVActive);
    for (int b = kOriginalBands; b < kMaxBands; ++b) {
        normalised(b, *bands[(size_t)b].freq, bandCvChannel(b, 0), smoothedFreq, freqCVActive);
        normalised(b, *bands[(size_t)b].gain, bandCvChannel(b, 1), smoothedGain, gainCVActive);
        normalised(b, *bands[(size_t)b].q, bandCvChannel(b, 2), smoothedQ, qCVActive);
    }

    smoothedOutputGain.setTargetValue(juce::Decibels::decibelsToGain(
        modulateNormalised(*outputGainParam, outputGainParam->get(), blockCV(buffer, 14))));
}

float ParametricEQModule::readCV(const juce::AudioBuffer<float>& buffer, int channel, int numSamples) noexcept {
    if (channel >= buffer.getNumChannels() || numSamples <= 0)
        return 0.0f;
    const auto* cv = buffer.getReadPointer(channel);
    float sumSq = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        sumSq += cv[i] * cv[i];
    if ((sumSq / static_cast<float>(numSamples)) <= 1.0e-6f)
        return 0.0f;
    return cv[numSamples / 2];
}

// Only enabled bands are designed; a disabled band is skipped by filterRange. A stage that becomes active (a steeper
// slope, a cut chosen, the band switched back on) starts from silence: what it held when it went off is another moment
// of the song, or another filter, and would click.
void ParametricEQModule::updateCoefficients(int numSamples) {
    float bandFreq[kMaxBands];
    float bandGain[kMaxBands];
    float bandQ[kMaxBands];
    for (int b = 0; b < kMaxBands; ++b) {
        bandFreq[b] = smoothedFreq[(size_t)b].getCurrentValue();
        bandGain[b] = smoothedGain[(size_t)b].getCurrentValue();
        bandQ[b] = smoothedQ[(size_t)b].getCurrentValue();
    }

    synth::eq::BandStages stages{};
    for (int b = 0; b < kMaxBands; ++b) {
        auto& coefs = coefficients[(size_t)b];
        if (coefs[0] == nullptr)
            continue;
        if (!bands[(size_t)b].on->get()) {
            synth::eq::writeUnity(coefs[0]->getRawCoefficients());
            activeStages[(size_t)b] = 0;
            dynamics->dropBand(b);
            dynamics->publishStill(b, bandGain[b]);
            continue;
        }
        updateDynamicBand(b, bandFreq[b], bandGain[b], bandQ[b], activeStages[(size_t)b] == 0, numSamples);
        const int count =
            synth::eq::designStages(typeOf(b), slopeOf(b), bandFreq[b], bandGain[b], bandQ[b], lastSampleRate, stages);
        for (int s = 0; s < count; ++s)
            std::copy(stages[(size_t)s].begin(), stages[(size_t)s].end(), coefs[(size_t)s]->getRawCoefficients());
        for (int s = activeStages[(size_t)b]; s < count; ++s)
            for (auto& channel : filters)
                channel[(size_t)b][(size_t)s].reset();
        activeStages[(size_t)b] = count;
    }

    for (int b = 0; b < kMaxBands; ++b) {
        resolvedFreq[(size_t)b].store(bandFreq[b], std::memory_order_relaxed);
        resolvedGain[(size_t)b].store(bandGain[b], std::memory_order_relaxed);
        resolvedQ[(size_t)b].store(bandQ[b], std::memory_order_relaxed);
    }
    updateSoloCoefficients(bandFreq, bandQ);
}

// The solo's region: a band-pass at the band's frequency, with the band's Q for a bell, notch, band pass, shelf or
// tilt (what the band moves), and with Q 1/sqrt 2 at a cut's corner (the edge the cut shapes). A solo on a band that
// is off plays the normal output.
//
// The solo never switches the output in one step. Solo on and off cross-fade between the EQ output (soloMix 0) and
// the band-pass of the dry copy (1) over kSoloFadeSeconds; `appliedSolo` is the band of the audible solo set and
// changes from none to a band only while the mix is at 0 (inaudible). A switch from one soloed band to another keeps
// soloMix at 1 and cross-fades the audible set into the other set (soloBlend 0 to 1, same ramp), so what you hear
// goes straight from the first band's region to the second's, never through the whole EQ output. A switch asked for
// while a cross-fade runs waits for it to finish (under two blocks). Both sets keep running while they are audible,
// so each is live when it becomes the heard one. What a band listens to is heard the same way: its detector's filter
// takes the band-pass's place, over a copy of its source.
void ParametricEQModule::updateSoloCoefficients(const float* freq, const float* q) {
    const int requested = requestedAudition();
    const bool atZero = !soloMix.isSmoothing() && soloMix.getCurrentValue() == 0.0f;

    if (soloFading && !soloBlend.isSmoothing()) { // the cross-fade finished: the other set is now the heard one
        soloSet = 1 - soloSet;
        appliedSolo = fadeToBand;
        soloFading = false;
        fadeToBand = -1;
    }

    bool primed = false;
    if (appliedSolo >= 0 && requested != appliedSolo) {
        if (requested >= 0) {
            if (!soloFading) { // band to band: stay at the solo and cross-fade to the new band's filters
                soloFading = true;
                fadeToBand = requested;
                for (auto& filter : soloFilters[(size_t)(1 - soloSet)])
                    filter.reset();
                soloBlend.setCurrentAndTargetValue(0.0f);
                soloBlend.setTargetValue(1.0f);
            }
            soloMix.setTargetValue(1.0f);
        } else {
            soloMix.setTargetValue(0.0f);
            if (atZero) {
                appliedSolo = -1;
                soloFading = false;
                fadeToBand = -1;
            }
        }
    }
    if (appliedSolo < 0 && requested >= 0 && atZero) {
        appliedSolo = requested;
        soloFading = false;
        for (auto& filter : soloFilters[(size_t)soloSet])
            filter.reset();
        primed = true; // this block runs the filter over the dry copy with the mix held at 0
    }
    if (appliedSolo < 0)
        return;
    if (appliedSolo == requested && !primed)
        soloMix.setTargetValue(1.0f);

    const auto design = [&](size_t set, int which) {
        const int band = which % kMaxBands;
        if (which >= kMaxBands) {
            dynamics->writeListened(band, soloCoefficients[set]->getRawCoefficients());
            return;
        }
        const float soloQ = synth::eq::isCut(typeOf(band)) ? kDefaultQ : q[band];
        synth::eq::writeBiquad(BandType::BandPass, freq[band], 0.0f, soloQ, lastSampleRate,
                               soloCoefficients[set]->getRawCoefficients());
    };
    design((size_t)soloSet, appliedSolo);
    if (soloFading)
        design((size_t)(1 - soloSet), fadeToBand);
}

// Channel-outer, band-inner, stage-innermost: with one stage per band this is the four-band module's loop exactly. A
// suggestion being tried out comes last, where the bands it would add sit.
void ParametricEQModule::filterRange(juce::AudioBuffer<float>& buffer, int numAudioCh, int start, int numSamples) {
    for (int ch = 0; ch < numAudioCh; ++ch) {
        auto* data = buffer.getWritePointer(ch, start);
        for (int b = 0; b < kMaxBands; ++b) {
            if (!bands[(size_t)b].on->get())
                continue; // a disabled band is a straight wire: skip the work entirely
            if (dynamics->isRunning(b)) {
                auto& moving = filters[(size_t)ch][(size_t)b][0];
                dynamics->process(b, moving, coefficients[(size_t)b][0]->getRawCoefficients(), data, numSamples);
                moving.snapToZero();
                continue;
            }
            for (int s = 0; s < activeStages[(size_t)b]; ++s) {
                auto& filter = filters[(size_t)ch][(size_t)b][(size_t)s];
                for (int i = 0; i < numSamples; ++i)
                    data[i] = filter.processSample(data[i]);
                filter.snapToZero();
            }
        }
        preview->process(data, ch, numSamples);
    }
}

// The bands keep running on the real signal while a band is soloed, so clearing the solo resumes exactly the output
// an unsoloed EQ would give. The solo itself band-passes a dry copy of the input, a scratch block at a time, and is
// cross-faded against the EQ output per sample by soloMix. During a band-to-band switch the second set band-passes
// its own copy and the two solo signals are cross-faded by soloBlend before that.
void ParametricEQModule::renderSoloed(juce::AudioBuffer<float>& buffer, int numAudioCh, int numSamples) {
    const int chunk = std::max(1, soloScratch[0].getNumSamples());
    const size_t heard = (size_t)soloSet;
    const size_t other = 1 - heard;
    for (int start = 0; start < numSamples; start += chunk) {
        const int n = std::min(chunk, numSamples - start);
        copyAuditioned((int)heard, appliedSolo, buffer, numAudioCh, start, n);
        if (soloFading)
            copyAuditioned((int)other, fadeToBand, buffer, numAudioCh, start, n);
        renderBands(buffer, numAudioCh, start, n);
        for (const size_t set : {heard, other}) {
            if (set == other && !soloFading)
                continue;
            for (int ch = 0; ch < numAudioCh; ++ch) {
                auto* dry = soloScratch[set].getWritePointer(ch);
                auto& filter = soloFilters[set][(size_t)ch];
                for (int i = 0; i < n; ++i)
                    dry[i] = filter.processSample(dry[i]);
                filter.snapToZero();
            }
        }
        for (int i = 0; i < n; ++i) {
            const float m = soloMix.getNextValue();
            const float blend = soloFading ? soloBlend.getNextValue() : 0.0f;
            for (int ch = 0; ch < numAudioCh; ++ch) {
                float& eq = buffer.getWritePointer(ch, start)[i];
                float solo = soloScratch[heard].getReadPointer(ch)[i];
                if (soloFading)
                    solo += (soloScratch[other].getReadPointer(ch)[i] - solo) * blend;
                eq += (solo - eq) * m;
            }
        }
    }
}
