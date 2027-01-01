// SamplerModuleRender.cpp -- the Sampler's Sample and Granular render: CV caching, the gate, the per-sample loop.
//
// Saved projects must render bit-identically (SamplerGranularGoldenTests): the arithmetic keeps its exact order
// and types.
#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Modules/Sampler/SamplerChordVoices.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include "Modules/Sampler/SamplerUnison.h"
#include "Modules/SamplerModule.h"
#include "SamplerSampleBlock.h"

static_assert(SamplerModule::kMaxGrains == synth::sampler::GrainCloud::kMaxGrains);

void SamplerModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numCh == 0 || numSamples <= 0)
        return;

    // Pure source (CV/gate inputs only): no dry signal, so both branches clear, as OscillatorModule.
    if (isBypassed() || isMuted()) {
        clearOutputs(buffer);
        instrumentPlayer.release();
        playingFlag.store(false);
        voiceCountLatch.reset();
        grainFeed->idleBlock(numSamples);
        return;
    }
    getPitchKey()->beginBlock(getPlayHead());
    if (isInstrumentMode()) {
        chordVoices->reset();
        chordActive = chordTail = false;
        processInstrumentMode(buffer, midiMessages);
        grainFeed->idleBlock(numSamples);
        voiceCountLatch.publish(instrumentPlayer.heldNoteCount(), numSamples, currentSampleRate, 1);
        return;
    }
    instrumentPlayer.release(); // left Instrument mode: its voices stop

    const int ns = juce::jmin(numSamples, kMaxBlock);
    midiWired = midiInputWired.load(std::memory_order_relaxed) || restoredFromState.load(std::memory_order_relaxed);
    cacheSampleInputs(buffer, ns, numSamples);
    readUnisonInputs(buffer);

    // Clear every declared output channel.
    for (int ch = 0; ch < getTotalNumOutputChannels() && ch < numCh; ++ch)
        buffer.clear(ch, 0, numSamples);

    // Nothing loaded -> silence.
    SampleData::Ptr sample = getSample();
    if (sample == nullptr || sample->audio.getNumSamples() < 2) {
        playingFlag.store(false);
        voiceCountLatch.publish(0, numSamples, currentSampleRate, 2); // silent; a new mode drops the old peak
        pushSilenceToVisualBuffer(numSamples);
        grainFeed->idleBlock(numSamples);
        return;
    }

    // Render (MIDI note-on/off is consumed sample-accurately inside renderSampleFrame).
    SampleBlock block = beginSampleBlock(*sample, ns);
    beginUnisonBlock(block, numSamples);
    grainFeed->beginBlock(currentSampleRate, block.rateRatio);
    float* outL = buffer.getWritePointer(0);
    float* outR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    for (int i = 0; i < numSamples; ++i)
        renderSampleFrame(block, i, midiMessages, outL, outR);

    finishSampleBlock(buffer, midiMessages, block);
}

// Every channel is probed over the whole block: a gate that rises at sample 100 would otherwise read as an
// unpatched jack and hand that block to the free-running fallback, firing a note nobody asked for. Done before the
// outputs are cleared.
void SamplerModule::cacheSampleInputs(const juce::AudioBuffer<float>& buffer, int ns, int numSamples) {
    patched.trigger = cacheChannel(buffer, kTriggerCh, ns, numSamples, triggerCache);
    if (patched.trigger)
        triggerEverConnected = true;
    patched.pitch = cacheChannel(buffer, kPitchCVCh, ns, numSamples, pitchCache);
    patched.position = cacheChannel(buffer, kPositionCVCh, ns, numSamples, positionCache);
    patched.grainSize = cacheChannel(buffer, kGrainSizeCVCh, ns, numSamples, grainSizeCache);
    patched.density = cacheChannel(buffer, kDensityCVCh, ns, numSamples, densityCache);
    patched.spray = cacheChannel(buffer, kSprayCVCh, ns, numSamples, sprayCache);
    patched.level = cacheChannel(buffer, kLevelCVCh, ns, numSamples, levelCache);
    patched.rootNote = cacheChannel(buffer, kRootNoteCVCh, ns, numSamples, rootNoteCVCache);
    patched.end = cacheChannel(buffer, kEndCVCh, ns, numSamples, endCache);
    patched.fine = cacheChannel(buffer, kFineCVCh, ns, numSamples, fineCache);
    patched.pitchSpread = cacheChannel(buffer, kPitchSpreadCVCh, ns, numSamples, pitchSpreadCache);
    patched.stereoSpread = cacheChannel(buffer, kStereoSpreadCVCh, ns, numSamples, stereoSpreadCache);
    patched.scan = cacheChannel(buffer, kScanCVCh, ns, numSamples, scanCache);
}

// Root Note is a discrete "which key is unison pitch" choice, not a per-sample signal (a glide through it would just
// make every already-playing grain/read-head jump pitch mid-flight) -- read once per block, exactly like
// Oscillator's Unison/Detune CV. A retrigger mid-block re-reads it too, so a same-block Note-On always uses the
// current value.
//
// Pitch and Fine are a playback *rate* (the read head stays continuous through a change), and Start / End / Grain
// Size / Density / Spray are only consulted when a grain spawns or a loop wraps -- discrete events. None of them can
// put a step in the rendered signal, so all of them are deliberately read raw. Level is the one that scales every
// sample, and it is smoothed.
SamplerModule::SampleBlock SamplerModule::beginSampleBlock(const SampleData& sample, int ns) {
    SampleBlock b;
    b.ns = ns;
    b.sampleFrames = sample.audio.getNumSamples();
    const int sampleChannels = sample.audio.getNumChannels();
    b.srcL = sample.audio.getReadPointer(0);
    b.srcR = sample.audio.getReadPointer(sampleChannels > 1 ? 1 : 0);

    // Source-rate correction: a 48k file on a 44.1k device must read slightly faster than 1.0.
    b.rateRatio = sample.sourceSampleRate / currentSampleRate;
    const float rootNoteCV = patched.rootNote ? rootNoteCVCache[0] : 0.0f;
    b.effectiveRootNote = modulateNormalised(*rootNoteParam, (float)rootNoteParam->get(), rootNoteCV);
    b.midiSemis = midiEverReceived ? (midiNote - b.effectiveRootNote) : 0.0f;
    b.basePitch = pitchParam->get();
    b.baseFineSemis = fineParam->get() / 100.0f;
    b.baseEnd = endParam->get();
    b.reverse = reverseParam->get();
    b.baseStart = startParam->get();
    b.baseGrainMs = grainSizeParam->get();
    b.baseDensity = densityParam->get();
    b.baseSpray = sprayParam->get();
    b.basePitchSpread = pitchSpreadParam->get();
    b.baseStereoSpread = stereoSpreadParam->get();
    b.baseScan = scanParam->get();
    b.shape = (synth::sampler::GrainShape)grainShapeParam->getIndex();
    b.chords = chordsParam->get();
    b.key = getPitchKey()->activeKey();
    smoothedLevel.setTargetValue(levelParam->get());
    b.granular = isGranularMode();
    b.looping = loopParam->get();

    // Expected simultaneous grains, used to keep the cloud's loudness roughly independent of density/size. sqrt()
    // because grains sum incoherently.
    b.cloudNorm = 1.0f / std::sqrt(juce::jmax(1.0f, b.baseDensity * b.baseGrainMs * 0.001f));
    b.grainNorm = b.granular ? b.cloudNorm : 1.0f;
    b.releaseStep = (float)(1.0 / (synth::sampler::kGranularReleaseSeconds * currentSampleRate));

    // Pitch only varies per sample when pitch CV is patched, so the common case pays for one std::pow per block
    // instead of one per sample.
    b.baseIncrement = std::pow(2.0, (double)(b.basePitch + b.midiSemis + b.baseFineSemis) / 12.0) * b.rateRatio;
    b.modulatedStart = juce::jlimit(0.0f, 1.0f, b.baseStart + (patched.position ? positionCache[0] : 0.0f));
    return b;
}

// MIDI is consumed at its exact sample, mirroring ADSRModule's mono branch: see applyHeldNoteMessage for why a
// block-net gate drops notes. The Note-On EVENT retriggers, not an edge in the gate.
void SamplerModule::renderSampleFrame(SampleBlock& b, int i, const juce::MidiBuffer& midiMessages, float* outL,
                                      float* outR) {
    const int idx = juce::jmin(i, b.ns - 1);
    grainFeed->setFrame(i);

    bool midiNoteOnThisSample = false, midiEventThisSample = false;
    for (const auto metadata : midiMessages) {
        if (metadata.samplePosition != i)
            continue;
        midiEventThisSample = true;
        const auto message = metadata.getMessage();
        if (applyHeldNoteMessage(message)) {
            b.midiSemis = midiNote - b.effectiveRootNote;
            b.baseIncrement = std::pow(2.0, (double)(b.basePitch + b.midiSemis + b.baseFineSemis) / 12.0) * b.rateRatio;
            midiNoteOnThisSample = true;
            retargetGlide();
            if (chordsWanted(b)) {
                chordVoices->noteOn(message.getNoteNumber());
                smoothedLevel.setCurrentAndTargetValue(levelParam->get()); // as onGateRising: a note starts at Level
            }
        }
    }
    updateChordState(b, midiEventThisSample);

    // --- gate (the single cloud's; held chords fade it out and keep it closed) ---
    const float endPosition = juce::jlimit(0.0f, 1.0f, b.baseEnd + (patched.end ? endCache[idx] : 0.0f));
    if (chordActive) {
        envelopeTarget = 0.0f;
        lastGate = false;
    } else {
        const bool gate = gateAt(idx);
        if ((gate && !lastGate) || (midiNoteOnThisSample && !triggerEverConnected))
            onGateRising(b.baseStart, patched.position ? positionCache[idx] : 0.0f, endPosition, b.reverse,
                         b.sampleFrames);
        else if (!gate && lastGate)
            envelopeTarget = 0.0f;
        lastGate = gate;
    }

    // --- per-sample parameter values (base + CV over the parameter's own span) ---
    float pitchSemis = patched.pitch ? modulateNormalised(*pitchParam, b.basePitch, pitchCache[idx]) : b.basePitch;
    float grainCableSemis = 0.0f;
    if (b.key != nullptr && patched.pitch) {
        // A grain lands the cable and its own spread together, so there the cable stays out of the shared pitch.
        const float cableSemis = pitchSemis - b.basePitch;
        if (b.granular)
            grainCableSemis = cableSemis;
        pitchSemis =
            b.granular ? b.basePitch : b.basePitch + synth::snapPitchMovement(heldNoteFor(b), cableSemis, *b.key);
    }
    const double noteIncrement = (patched.pitch || patched.fine)
                                     ? std::pow(2.0, (double)(pitchSemis + b.midiSemis + b.baseFineSemis +
                                                              (patched.fine ? fineCache[idx] : 0.0f)) /
                                                         12.0) *
                                           b.rateRatio
                                     : b.baseIncrement;
    const double increment = glidedIncrement(noteIncrement);
    const float position = juce::jlimit(0.0f, 1.0f, b.baseStart + (patched.position ? positionCache[idx] : 0.0f));
    b.modulatedStart = position;
    const float level =
        juce::jlimit(0.0f, 1.0f, smoothedLevel.getNextValue() + (patched.level ? levelCache[idx] : 0.0f));

    float left = 0.0f, right = 0.0f, chordLeft = 0.0f, chordRight = 0.0f, chordEnvelopes = 0.0f;
    // The played region. An empty one (start at or past end) is silent; end at 100 % keeps the plain file-length
    // bound, so a patch from before End existed plays exactly as it did.
    const double regionStart = (double)position * (double)(b.sampleFrames - 1);
    const double regionEnd = (double)endPosition * (double)(b.sampleFrames - 1);
    const bool emptyRegion = regionStart >= regionEnd && endPosition < 1.0f;
    b.lastRegionEnd = regionEnd;
    b.lastRegionLength = regionEnd - regionStart;

    if (b.granular || chordTail) {
        auto next = granularSpawnAt(b, idx, position, regionEnd, regionEnd - regionStart);
        next.key = b.key;
        next.cableSemis = grainCableSemis;
        next.heldNote = heldNoteFor(b);
        if (b.granular)
            renderGranularFrame(b, next, idx, increment, emptyRegion, left, right);
        if (chordTail)
            chordEnvelopes = renderChordFrame(b, next, idx, pitchSemis, emptyRegion, chordLeft, chordRight);
    }
    if (!b.granular && playhead >= 0.0 && !emptyRegion) { // an empty region holds the head and stays silent
        if (b.stacked) {
            renderSampleHeads(b, i, increment, regionStart, regionEnd, left, right);
        } else {
            unison->heads.restart();
            left = interpolate(b.srcL, b.sampleFrames, playhead);
            right = interpolate(b.srcR, b.sampleFrames, playhead);
            const bool ranOff =
                b.reverse ? advanceReverse(playhead, increment, regionStart, regionEnd, b.looping)
                          : advanceForward(playhead, increment, regionStart, regionEnd, b.looping, b.sampleFrames);
            if (ranOff)
                envelopeTarget = 0.0f; // ramp out, then stop
        }
    }

    // --- click-free start/stop ramp; a Granular note releases more slowly than it starts ---
    if (b.granular && envelope > envelopeTarget)
        envelope = juce::jmax(envelopeTarget, envelope - b.releaseStep);
    else
        advanceEnvelope();
    const float gain = envelope * level;
    if (chordEnvelopes > 0.0f) {
        // Held notes sum incoherently: 1/sqrt of the summed envelopes is exactly 1 for one voice and continuous as
        // voices fade in and out.
        const float chordGain = b.cloudNorm / std::sqrt(juce::jmax(1.0f, chordEnvelopes)) * level;
        outL[i] = juce::jlimit(-1.0f, 1.0f, left * gain + chordLeft * chordGain);
        if (outR != nullptr)
            outR[i] = juce::jlimit(-1.0f, 1.0f, right * gain + chordRight * chordGain);
    } else {
        outL[i] = juce::jlimit(-1.0f, 1.0f, left * gain);
        if (outR != nullptr)
            outR[i] = juce::jlimit(-1.0f, 1.0f, right * gain);
    }

    if (envelope <= 0.0f && envelopeTarget <= 0.0f && !b.granular)
        playhead = -1.0; // fully faded out: stop reading until the next trigger
}

// Without a note the sample plays at its root, so that is the note its pitch moves from.
int SamplerModule::heldNoteFor(const SampleBlock& b) const noexcept {
    return juce::roundToInt(midiEverReceived ? midiNote : b.effectiveRootNote);
}

// Chords play only in Granular mode, with Chords on, no trigger cable and MIDI driving the module; otherwise the
// single cloud plays as it always has.
bool SamplerModule::chordsWanted(const SampleBlock& b) const {
    return b.granular && b.chords && !triggerEverConnected && (midiEverReceived || midiWired);
}

// Entering chords hands every held note a voice that fades in while the single cloud fades out; leaving releases the
// voices (they fade with their own envelopes) and lets the single cloud's gate rise again on a still-held note.
void SamplerModule::updateChordState(const SampleBlock& b, bool midiEventThisSample) {
    const bool wanted = chordsWanted(b);
    if (wanted && !chordActive) {
        for (int note = 0; note < 128; ++note)
            if (heldNotes.test((size_t)note) && !chordVoices->isHeld(note))
                chordVoices->noteOn(note);
        chordActive = true;
    } else if (!wanted && chordActive) {
        chordVoices->releaseAll();
        chordActive = false;
    }
    if (chordActive && midiEventThisSample)
        chordVoices->releaseNotesNotIn(heldNotes);
    chordTail = (chordActive || chordTail) && chordVoices->anySounding();
}

// What the next grain reads: the knobs plus their CV, read per sample but only consulted when a grain spawns. The
// spreads and the shape are captured per grain, so moving them never changes a sounding grain.
synth::sampler::GrainSpawn SamplerModule::granularSpawnAt(const SampleBlock& b, int idx, float position,
                                                          double regionEnd, double regionLength) {
    synth::sampler::GrainSpawn next;
    next.position = position;
    next.spray = juce::jlimit(0.0f, 1.0f, b.baseSpray + (patched.spray ? sprayCache[idx] : 0.0f));
    next.grainMs = juce::jlimit(kMinGrainMs, kMaxGrainMs,
                                b.baseGrainMs + (patched.grainSize ? grainSizeCache[idx] * kGrainMsSpan : 0.0f));
    next.regionEnd = regionEnd;
    next.sampleLength = (double)(b.sampleFrames - 1);
    next.regionLength = regionLength;
    next.pitchSpread = patched.pitchSpread
                           ? modulateNormalised(*pitchSpreadParam, b.basePitchSpread, pitchSpreadCache[idx])
                           : b.basePitchSpread;
    next.stereoSpread = patched.stereoSpread
                            ? modulateNormalised(*stereoSpreadParam, b.baseStereoSpread, stereoSpreadCache[idx])
                            : b.baseStereoSpread;
    next.shape = b.shape;
    next.unison = &unison->grains;
    return next;
}

float SamplerModule::densityAt(const SampleBlock& b, int idx) const {
    return juce::jlimit(kMinDensity, kMaxDensity,
                        b.baseDensity + (patched.density ? densityCache[idx] * kDensitySpan : 0.0f));
}

// Scan moves the read centre at that fraction of the recorded speed while the note sounds; 0 holds it wherever it
// got to. The offset restarts at each note.
double SamplerModule::scanStepAt(const SampleBlock& b, int idx) const {
    const float scan = patched.scan ? modulateNormalised(*scanParam, b.baseScan, scanCache[idx]) : b.baseScan;
    return (double)scan * 0.01 * b.rateRatio;
}

void SamplerModule::renderGranularFrame(const SampleBlock& b, synth::sampler::GrainSpawn next, int idx,
                                        double increment, bool emptyRegion, float& left, float& right) {
    const bool sounding = envelopeTarget > 0.0f || envelope > 0.0f; // grains spawn under a release too
    if (sounding && !emptyRegion) {
        next.increment = b.reverse ? -increment : increment;
        next.scanOffset = scanOffset;
        grainCloud->tick(next, densityAt(b, idx), currentSampleRate, random, motionRandom);
        scanOffset = synth::sampler::advanceScan(scanOffset, scanStepAt(b, idx), next.regionLength);
    }

    grainCloud->render(b.srcL, b.srcR, b.sampleFrames, next.regionEnd, left, right);
    left *= b.grainNorm;
    right *= b.grainNorm;
}

// Every held note's cloud at its own pitch: Pitch, Fine, Root Note and their CV apply per voice.
float SamplerModule::renderChordFrame(const SampleBlock& b, const synth::sampler::GrainSpawn& next, int idx,
                                      float pitchSemis, bool emptyRegion, float& left, float& right) {
    synth::sampler::ChordFrame frame;
    frame.srcL = b.srcL;
    frame.srcR = b.srcR;
    frame.sampleFrames = b.sampleFrames;
    frame.spawn = next;
    frame.density = densityAt(b, idx);
    frame.sampleRate = currentSampleRate;
    frame.semisWithoutNote = (double)pitchSemis + (double)b.baseFineSemis +
                             (double)(patched.fine ? fineCache[idx] : 0.0f) - (double)b.effectiveRootNote;
    frame.rateRatio = b.rateRatio;
    frame.reverse = b.reverse;
    frame.emptyRegion = emptyRegion || !b.granular;
    frame.scanStep = scanStepAt(b, idx);
    frame.releaseStep = b.releaseStep;
    return chordVoices->render(frame, random, motionRandom, left, right);
}

// Everything a Sample/Granular block does after its per-sample loop.
void SamplerModule::finishSampleBlock(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages,
                                      const SampleBlock& b) {
    const int numSamples = buffer.getNumSamples();
    // A MidiBuffer should never carry an event at/past numSamples; keep heldNotes correct anyway (as ADSRModule).
    for (const auto metadata : midiMessages)
        if (metadata.samplePosition >= numSamples)
            applyHeldNoteMessage(metadata.getMessage());

    // Position readout for the UI -- once per block, never per sample. In Granular it is where grains read now: the
    // Start knob moved on by the scan (the newest held note's while chords play).
    if (b.granular) {
        const double offset = chordTail ? chordVoices->newestScanOffset() : scanOffset;
        if (offset == 0.0) {
            playheadNorm.store(juce::jlimit(0.0f, 1.0f, b.modulatedStart));
        } else {
            double centre = (double)b.modulatedStart * (double)(b.sampleFrames - 1) + offset;
            if (centre >= b.lastRegionEnd && b.lastRegionLength > 0.0)
                centre -= b.lastRegionLength;
            playheadNorm.store(juce::jlimit(0.0f, 1.0f, (float)(centre / (double)(b.sampleFrames - 1))));
        }
    } else {
        playheadNorm.store(playhead >= 0.0 ? juce::jlimit(0.0f, 1.0f, (float)(playhead / (double)(b.sampleFrames - 1)))
                                           : 0.0f);
    }
    playingFlag.store(envelope > 0.0f || envelopeTarget > 0.0f || chordTail);
    if (chordActive) {
        voiceCountLatch.publish(chordVoices->heldCount(), numSamples, currentSampleRate, 2);
    } else {
        const auto on = [](const auto& m) { return m.getMessage().isNoteOn(); };
        const bool held = heldNotes.any() || std::any_of(midiMessages.begin(), midiMessages.end(), on);
        voiceCountLatch.publish(held ? 1 : 0, numSamples, currentSampleRate, 2); // one cloud or one read head
    }

    publishGrainPicture(b, numSamples);
    getPitchKey()->noteHeld(heldNoteFor(b));

    if (auto* vb = getVisualBuffer())
        vb->pushBlock(buffer.getReadPointer(0), numSamples);
}

// Once per block: each voice's level and read line, and the region and Spray after their CV.
void SamplerModule::publishGrainPicture(const SampleBlock& b, int numSamples) {
    const double length = (double)(b.sampleFrames - 1);
    const double position = (double)b.modulatedStart * length;
    grainFeed->publishVoice(
        0, synth::sampler::grainReadCentre(position, scanOffset, b.lastRegionEnd, b.lastRegionLength, length),
        b.granular ? envelope : 0.0f);
    chordVoices->publish(*grainFeed, position, b.lastRegionEnd, b.lastRegionLength, length);
    const float spray = b.baseSpray + (patched.spray ? sprayCache[(size_t)(b.ns - 1)] : 0.0f);
    grainFeed->publishRegion((float)(b.lastRegionEnd / length), juce::jlimit(0.0f, 1.0f, spray));
    grainFeed->endBlock(numSamples);
}

void SamplerModule::processInstrumentMode(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages) {
    readUnisonInputs(buffer);
    synth::sampler::PlayerBlockParams p;
    const auto knob = [&](const juce::RangedAudioParameter& param, float base, int channel) {
        return modulateNormalised(param, base, synth::sampler::blockMean(buffer, channel));
    };
    p.voice.attackSeconds = knob(*attackParam, attackParam->get(), kAttackCVCh);
    p.voice.releaseSeconds = knob(*releaseParam, releaseParam->get(), kReleaseCVCh);
    p.voice.tone = knob(*toneParam, toneParam->get(), kToneCVCh);
    p.voice.feel = knob(*feelParam, feelParam->get(), kFeelCVCh);
    p.voice.maxVoices = juce::roundToInt(knob(*voicesParam, (float)voicesParam->get(), kVoicesCVCh));
    p.voice.releaseSound = releaseSoundParam->get();
    p.voice.glideSeconds = knob(*glideParam, glideParam->get(), kGlideCVCh);
    p.voice.mono = monoParam->get();
    p.voice.unison = unison->spec;
    p.voice.pitchSemis = (double)knob(*pitchParam, pitchParam->get(), kPitchCVCh) + (double)fineParam->get() / 100.0;
    if (const auto* key = getPitchKey()->activeKey()) {
        // Every voice lands the cable from its own note.
        const float base = pitchParam->get();
        p.voice.key = key;
        p.voice.cableSemis = knob(*pitchParam, base, kPitchCVCh) - base;
        p.voice.pitchSemis = (double)base + (double)fineParam->get() / 100.0;
    }
    for (const auto metadata : midiMessages)
        if (metadata.getMessage().isNoteOn())
            getPitchKey()->noteHeld(metadata.getMessage().getNoteNumber());
    p.level = levelParam->get();
    p.fineCvChannel = kFineCVCh;
    p.levelCvChannel = kLevelCVCh;
    instrumentPlayer.process(buffer, midiMessages, p);
    clearOutputsFrom(2, buffer);
    playingFlag.store(instrumentPlayer.getSoundingNotes().any());
    if (auto* vb = getVisualBuffer())
        vb->pushBlock(buffer.getReadPointer(0), buffer.getNumSamples());
}

// =====================================================================================================================
// Gate handling
// =====================================================================================================================

// Precedence: a trigger cable wins; failing that, MIDI (a MIDI cable is wired, or a Note-On has been received, or
// the sample was restored from saved state); failing all of those, the module free-runs so that dropping it on the
// canvas and loading a file makes sound without any wiring. A restored Sampler waits for a note or trigger because
// the graph is rebuilt cable by cable while the audio thread keeps rendering, so a Sampler seen mid-load looks
// unpatched for a moment.
//
// "A cable is connected" is latched (`triggerEverConnected`) rather than re-derived per block: a gate that is
// legitimately low reads as an all-zero channel, which is indistinguishable from an unpatched jack, and re-deriving
// it every block would make a closed gate silently hand control back to the free-running fallback.
bool SamplerModule::gateAt(int idx) const {
    if (triggerEverConnected)
        return triggerCache[(size_t)idx] >= 0.5f;
    if (midiEverReceived || midiWired)
        return heldNotes.any();
    return true;
}

// Called once per message at its own exact `samplePosition`, not batched over the whole block: a block-net gate (an
// earlier design) collapsed two Note-Ons with no Note-Off between them (legato) into "gate never fell", and a
// Note-Off immediately followed by a Note-On in the SAME block (a transport loop restart whose boundary lands inside
// this block, see TimelineMidiSourceModule::emitBlock) into "gate never rose" -- both silently swallowed the new
// note. Mirrors ADSRModule's mono branch.
bool SamplerModule::applyHeldNoteMessage(const juce::MidiMessage& message) {
    if (message.isNoteOn()) {
        heldNotes.set(static_cast<size_t>(message.getNoteNumber()));
        midiEverReceived = true;
        midiNote = (float)message.getNoteNumber();
        return true;
    }
    if (message.isNoteOff())
        heldNotes.reset(static_cast<size_t>(message.getNoteNumber()));
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        heldNotes.reset();
    return false;
}

// A new note starts at the Level knob's CURRENT value rather than ramping up to it from whatever the last note left
// behind: the 64-sample fade-in is what stops the note start clicking, and a second ramp on top of it would just
// make the attack lag the knob. Level smoothing is there for changes DURING a held note (timeline automation), and
// this snap does not weaken it.
void SamplerModule::onGateRising(float baseStart, float positionCV, float endPosition, bool reverse, int sampleFrames) {
    const float position = juce::jlimit(0.0f, 1.0f, baseStart + positionCV);
    // A reversed note starts at the end of the region and runs down to `start`.
    playhead = (double)(reverse ? endPosition : position) * (double)(sampleFrames - 1);
    grainCloud->restartClock(); // fire the first grain immediately
    scanOffset = 0.0;           // a scan starts again from Start at every note
    unison->heads.restart();
    envelopeTarget = 1.0f;
    smoothedLevel.setCurrentAndTargetValue(levelParam->get());
}

bool SamplerModule::advanceForward(double& head, double increment, double regionStart, double regionEnd, bool looping,
                                   int sampleFrames) {
    head += increment;
    if (head >= regionEnd) {
        if (looping) {
            head = regionStart;
        } else {
            // End pulled in: hold the head on it, so the ramp-out never reads past the region.
            if (regionEnd < (double)(sampleFrames - 1))
                head = regionEnd;
            return true;
        }
    } else if (head < 0.0) {
        head = looping ? (double)(sampleFrames - 1) : 0.0;
    }
    return false;
}

bool SamplerModule::advanceReverse(double& head, double increment, double regionStart, double regionEnd, bool looping) {
    head = std::min(head, regionEnd) - increment; // End moved down mid-note: join the region
    if (head < regionStart) {
        if (looping) {
            head = regionEnd;
        } else {
            head = regionStart; // ramp out on the first frame of the region
            return true;
        }
    }
    return false;
}

void SamplerModule::advanceEnvelope() {
    const float step = 1.0f / (float)kFadeSamples;
    if (envelope < envelopeTarget)
        envelope = juce::jmin(envelopeTarget, envelope + step);
    else if (envelope > envelopeTarget)
        envelope = juce::jmax(envelopeTarget, envelope - step);
}

// A channel that is all-zero over the whole block is treated as unpatched (the same heuristic NoiseModule uses).
bool SamplerModule::cacheChannel(const juce::AudioBuffer<float>& buffer, int ch, int ns, int numSamples,
                                 std::array<float, kMaxBlock>& dest) {
    std::fill_n(dest.data(), ns, 0.0f);
    if (ch >= buffer.getNumChannels())
        return false;

    const float* data = buffer.getReadPointer(ch);
    if (!hasAnyNonZero(data, numSamples))
        return false;

    std::copy_n(data, ns, dest.data());
    return true;
}
