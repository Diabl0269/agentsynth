// SamplerModuleRender.cpp -- the Sampler's Sample and Granular render: CV caching, the gate, the per-sample loop.
//
// Saved projects must render bit-identically (SamplerGranularGoldenTests): the arithmetic keeps its exact order
// and types.
#include "Modules/SamplerModule.h"

// Every value a Sample/Granular block reads once. `midiSemis` and `baseIncrement` change mid-block: a same-block
// Note-On (legato, or a loop-restart Note-Off+Note-On pair) retunes them so the new note plays at its own pitch.
struct SamplerModule::SampleBlock {
    int ns = 0;
    int sampleFrames = 0;
    const float* srcL = nullptr;
    const float* srcR = nullptr;
    double rateRatio = 1.0;
    float effectiveRootNote = 60.0f;
    float midiSemis = 0.0f;
    float basePitch = 0.0f;
    float baseFineSemis = 0.0f;
    float baseEnd = 1.0f;
    bool reverse = false;
    float baseStart = 0.0f;
    float baseGrainMs = 80.0f;
    float baseDensity = 20.0f;
    float baseSpray = 0.0f;
    bool granular = false;
    bool looping = true;
    float grainNorm = 1.0f;
    double baseIncrement = 1.0;
    float modulatedStart = 0.0f;
};

void SamplerModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numCh == 0 || numSamples <= 0)
        return;

    // Pure source (CV/gate inputs only): no dry signal, so both branches clear, as OscillatorModule.
    if (isBypassed() || isMuted()) {
        buffer.clear();
        instrumentPlayer.release();
        playingFlag.store(false);
        voiceCountLatch.reset();
        return;
    }
    if (isInstrumentMode()) {
        processInstrumentMode(buffer, midiMessages);
        voiceCountLatch.publish(instrumentPlayer.heldNoteCount(), numSamples, currentSampleRate, 1);
        return;
    }
    instrumentPlayer.release(); // left Instrument mode: its voices stop

    const int ns = juce::jmin(numSamples, kMaxBlock);
    midiWired = midiInputWired.load(std::memory_order_relaxed) || restoredFromState.load(std::memory_order_relaxed);
    cacheSampleInputs(buffer, ns, numSamples);

    // Clear every declared output channel.
    for (int ch = 0; ch < getTotalNumOutputChannels() && ch < numCh; ++ch)
        buffer.clear(ch, 0, numSamples);

    // Nothing loaded -> silence.
    SampleData::Ptr sample = getSample();
    if (sample == nullptr || sample->audio.getNumSamples() < 2) {
        playingFlag.store(false);
        voiceCountLatch.publish(0, numSamples, currentSampleRate, 2); // silent; a new mode drops the old peak
        pushSilenceToVisualBuffer(numSamples);
        return;
    }

    // Render (MIDI note-on/off is consumed sample-accurately inside renderSampleFrame).
    SampleBlock block = beginSampleBlock(*sample, ns);
    float* outL = buffer.getWritePointer(0);
    float* outR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    for (int i = 0; i < numSamples; ++i)
        renderSampleFrame(block, i, midiMessages, outL, outR);

    finishSampleBlock(buffer, midiMessages, block.granular, block.modulatedStart, block.sampleFrames);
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
    smoothedLevel.setTargetValue(levelParam->get());
    b.granular = isGranularMode();
    b.looping = loopParam->get();

    // Expected simultaneous grains, used to keep the cloud's loudness roughly independent of density/size. sqrt()
    // because grains sum incoherently.
    b.grainNorm = b.granular ? 1.0f / std::sqrt(juce::jmax(1.0f, b.baseDensity * b.baseGrainMs * 0.001f)) : 1.0f;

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

    bool midiNoteOnThisSample = false;
    for (const auto metadata : midiMessages) {
        if (metadata.samplePosition != i)
            continue;
        if (applyHeldNoteMessage(metadata.getMessage())) {
            b.midiSemis = midiNote - b.effectiveRootNote;
            b.baseIncrement = std::pow(2.0, (double)(b.basePitch + b.midiSemis + b.baseFineSemis) / 12.0) * b.rateRatio;
            midiNoteOnThisSample = true;
        }
    }

    // --- gate ---
    const float endPosition = juce::jlimit(0.0f, 1.0f, b.baseEnd + (patched.end ? endCache[idx] : 0.0f));
    const bool gate = gateAt(idx);
    if ((gate && !lastGate) || (midiNoteOnThisSample && !triggerEverConnected))
        onGateRising(b.baseStart, patched.position ? positionCache[idx] : 0.0f, endPosition, b.reverse, b.sampleFrames);
    else if (!gate && lastGate)
        envelopeTarget = 0.0f;
    lastGate = gate;

    // --- per-sample parameter values (base + CV over the parameter's own span) ---
    const double increment =
        (patched.pitch || patched.fine)
            ? std::pow(2.0, (double)((patched.pitch ? modulateNormalised(*pitchParam, b.basePitch, pitchCache[idx])
                                                    : b.basePitch) +
                                     b.midiSemis + b.baseFineSemis + (patched.fine ? fineCache[idx] : 0.0f)) /
                                12.0) *
                  b.rateRatio
            : b.baseIncrement;
    const float position = juce::jlimit(0.0f, 1.0f, b.baseStart + (patched.position ? positionCache[idx] : 0.0f));
    b.modulatedStart = position;
    const float level =
        juce::jlimit(0.0f, 1.0f, smoothedLevel.getNextValue() + (patched.level ? levelCache[idx] : 0.0f));

    float left = 0.0f, right = 0.0f;
    // The played region. An empty one (start at or past end) is silent; end at 100 % keeps the plain file-length
    // bound, so a patch from before End existed plays exactly as it did.
    const double regionStart = (double)position * (double)(b.sampleFrames - 1);
    const double regionEnd = (double)endPosition * (double)(b.sampleFrames - 1);
    const bool emptyRegion = regionStart >= regionEnd && endPosition < 1.0f;

    if (b.granular) {
        renderGranularFrame(b, idx, position, increment, regionEnd, emptyRegion, left, right);
    } else if (playhead >= 0.0 && !emptyRegion) { // an empty region holds the head and stays silent
        left = interpolate(b.srcL, b.sampleFrames, playhead);
        right = interpolate(b.srcR, b.sampleFrames, playhead);
        if (b.reverse)
            advanceReverse(increment, regionStart, regionEnd, b.looping);
        else
            advanceForward(increment, regionStart, regionEnd, b.looping, b.sampleFrames);
    }

    // --- click-free start/stop ramp ---
    advanceEnvelope();
    const float gain = envelope * level;
    outL[i] = juce::jlimit(-1.0f, 1.0f, left * gain);
    if (outR != nullptr)
        outR[i] = juce::jlimit(-1.0f, 1.0f, right * gain);

    if (envelope <= 0.0f && envelopeTarget <= 0.0f && !b.granular)
        playhead = -1.0; // fully faded out: stop reading until the next trigger
}

void SamplerModule::renderGranularFrame(const SampleBlock& b, int idx, float position, double increment,
                                        double regionEnd, bool emptyRegion, float& left, float& right) {
    const float grainMs = juce::jlimit(kMinGrainMs, kMaxGrainMs,
                                       b.baseGrainMs + (patched.grainSize ? grainSizeCache[idx] * kGrainMsSpan : 0.0f));
    const float density = juce::jlimit(kMinDensity, kMaxDensity,
                                       b.baseDensity + (patched.density ? densityCache[idx] * kDensitySpan : 0.0f));
    const float spray = juce::jlimit(0.0f, 1.0f, b.baseSpray + (patched.spray ? sprayCache[idx] : 0.0f));

    if (envelopeTarget > 0.0f && !emptyRegion) {
        synth::sampler::GrainSpawn next;
        next.position = position;
        next.spray = spray;
        next.grainMs = grainMs;
        next.increment = b.reverse ? -increment : increment;
        next.regionEnd = regionEnd;
        grainCloud.tick(next, density, currentSampleRate, random);
    }

    grainCloud.render(b.srcL, b.srcR, b.sampleFrames, regionEnd, left, right);
    left *= b.grainNorm;
    right *= b.grainNorm;
}

// Everything a Sample/Granular block does after its per-sample loop.
void SamplerModule::finishSampleBlock(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages,
                                      bool granular, float modulatedStart, int sampleFrames) {
    const int numSamples = buffer.getNumSamples();
    // A MidiBuffer should never carry an event at/past numSamples; keep heldNotes correct anyway (as ADSRModule).
    for (const auto metadata : midiMessages)
        if (metadata.samplePosition >= numSamples)
            applyHeldNoteMessage(metadata.getMessage());

    // Position readout for the UI -- once per block, never per sample.
    if (granular)
        playheadNorm.store(juce::jlimit(0.0f, 1.0f, modulatedStart));
    else
        playheadNorm.store(playhead >= 0.0 ? juce::jlimit(0.0f, 1.0f, (float)(playhead / (double)(sampleFrames - 1)))
                                           : 0.0f);
    playingFlag.store(envelope > 0.0f || envelopeTarget > 0.0f);
    const auto on = [](const auto& m) { return m.getMessage().isNoteOn(); };
    const bool held = heldNotes.any() || std::any_of(midiMessages.begin(), midiMessages.end(), on);
    voiceCountLatch.publish(held ? 1 : 0, numSamples, currentSampleRate, 2); // these modes play one voice

    if (auto* vb = getVisualBuffer())
        vb->pushBlock(buffer.getReadPointer(0), numSamples);
}

void SamplerModule::processInstrumentMode(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages) {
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
    p.voice.pitchSemis = (double)knob(*pitchParam, pitchParam->get(), kPitchCVCh) + (double)fineParam->get() / 100.0;
    p.level = levelParam->get();
    p.fineCvChannel = kFineCVCh;
    p.levelCvChannel = kLevelCVCh;
    instrumentPlayer.process(buffer, midiMessages, p);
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
    grainCloud.restartClock(); // fire the first grain immediately
    envelopeTarget = 1.0f;
    smoothedLevel.setCurrentAndTargetValue(levelParam->get());
}

void SamplerModule::advanceForward(double increment, double regionStart, double regionEnd, bool looping,
                                   int sampleFrames) {
    playhead += increment;
    if (playhead >= regionEnd) {
        if (looping) {
            playhead = regionStart;
        } else {
            envelopeTarget = 0.0f; // ramp out, then stop
            // End pulled in: hold the head on it, so the ramp-out never reads past the region.
            if (regionEnd < (double)(sampleFrames - 1))
                playhead = regionEnd;
        }
    } else if (playhead < 0.0) {
        playhead = looping ? (double)(sampleFrames - 1) : 0.0;
    }
}

void SamplerModule::advanceReverse(double increment, double regionStart, double regionEnd, bool looping) {
    playhead = std::min(playhead, regionEnd) - increment; // End moved down mid-note: join the region
    if (playhead < regionStart) {
        if (looping) {
            playhead = regionEnd;
        } else {
            envelopeTarget = 0.0f; // ramp out on the first frame of the region
            playhead = regionStart;
        }
    }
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
