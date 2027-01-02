#pragma once

#include "Envelope/EnvelopeTempoSync.h"
#include "Lfo/LfoCustomShapes.h"
#include "Lfo/LfoCustomWave.h"
#include "Lfo/LfoShapeBlender.h"
#include "LfoRateDivisions.h"
#include "ModuleBase.h"
#include "ParameterText.h"
#include "Shapes/MorphShapes.h"
#include <atomic>
#include <juce_core/juce_core.h>
#include <optional>
#include <random>

/** Low-frequency oscillator / CV source.
 *
 *  Channel layout (mono):
 *    In  ch0 Rate CV | ch1 Level CV | ch2 Smooth CV | ch3 Phase CV | ch4 Fade In CV
 *        ch5 Morph X CV | ch6 Morph Y CV | ch7 Morph Z CV (knob-only: no gutter jack)
 *        ch8-10 Morph 4, 5, 6 CV (knob-only too)
 *    Out ch0 CV      | ch1-7 silent pass-throughs (prevent AudioProcessorGraph buffer aliasing,
 *                       docs/modules/poly-channel-layout.md)
 *
 *  ch0 carries the Rate CV input on the way in and the LFO's own CV output on the way out — read
 *  before overwrite, the same shared-channel convention as Oscillator/Wavetable ch0 and
 *  Sample & Hold ch0.
 */
class LFOModule : public ModuleBase {
public:
    // Declared output count must be >= the highest CV input channel this module reads (Fade In,
    // ch4), per docs/modules/poly-channel-layout.md, or JUCE aliases ch1-4 onto ch0's buffer.
    static constexpr int kNumInputs = 11;
    static constexpr int kNumOutputs = 11;
    static constexpr int kPhaseChannel = 3;
    static constexpr int kFadeInChannel = 4;
    static constexpr int kMorphXChannel = 5;
    static constexpr int kMorphYChannel = 6;
    static constexpr int kMorphZChannel = 7;
    static constexpr int kMorph4Channel = 8; // Morph 5 and 6 follow

    // The Custom-waveform section only shows on the card while shape == this index.
    static constexpr int kCustomShapeIndex = 5;

    LFOModule()
        : ModuleBase("LFO", kNumInputs, kNumOutputs,
                     synth::WithSnapshots{}) { // Rate/Level/Smooth/Phase/Fade In CV in, 1 Control Output
        // Enable visual buffer for scope display
        enableVisualBuffer(true);

        // Shape
        juce::StringArray shapes({"Sine", "Triangle", "Sawtooth", "Square", "S&H", "Custom"});
        addParameter(shapeParam = new juce::AudioParameterChoice("shape", "Shape", shapes, 0));

        // Mode: Hz (false) / Sync (true). The texts are how the value reads in menus and the AI's patch format.
        addParameter(modeParam = new juce::AudioParameterBool(
                         "mode", "Sync", true,
                         juce::AudioParameterBoolAttributes().withStringFromValueFunction(
                             [](bool on, int) { return on ? juce::String("Sync") : juce::String("Free"); })));

        // Bipolar: Unipolar (false) / Bipolar (true)
        addParameter(bipolarParam = new juce::AudioParameterBool("bipolar", "Bipolar", true));

        // Rate Hz
        addParameter(rateHzParam = new juce::AudioParameterFloat(
                         "rateHz", "Rate", juce::NormalisableRange<float>(0.01f, 20.0f, 0.01f, 0.5f), 1.0f,
                         synth::frequencyAttributes()));

        // Rate Sync
        addParameter(rateSyncParam = new juce::AudioParameterChoice("rateSync", "Sync Rate", synth::lfoRateDivisions(),
                                                                    5)); // Default 1/4

        // Retrig
        addParameter(retrigParam = new juce::AudioParameterBool("retrig", "Retrig", false));

        // Output Level
        addParameter(levelParam =
                         new juce::AudioParameterFloat("level", "Level", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       1.0f, synth::fractionPercentAttributes()));

        // Smooth (S&H only)
        addParameter(glideParam =
                         new juce::AudioParameterFloat("glide", "Smooth", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.0f, synth::fractionPercentAttributes()));

        // Phase: where in its cycle the wave sits, in degrees. 0 is the unshifted wave.
        addParameter(phaseParam =
                         new juce::AudioParameterFloat("phase", "Phase", juce::NormalisableRange<float>(0.0f, 360.0f),
                                                       0.0f, synth::degreesAttributes()));
        // Fade In: ramp from silence to full output after a restart. 0 is off.
        addParameter(fadeInParam = new juce::AudioParameterFloat("fadeIn", "Fade In",
                                                                 juce::NormalisableRange<float>(0.0f, 10000.0f), 0.0f,
                                                                 synth::millisecondsAttributes()));
        // Custom shape only: the morph cursor over the drawn shapes (one shape ignores it).
        addParameter(morphXParam =
                         new juce::AudioParameterFloat("morphX", "Morph X", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.5f, synth::fractionPercentAttributes()));
        addParameter(morphYParam =
                         new juce::AudioParameterFloat("morphY", "Morph Y", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.5f, synth::fractionPercentAttributes()));
        addMuteParameter();
        // The morph map's third direction: the depth cursor and the switch that makes it count.
        addParameter(morphZParam =
                         new juce::AudioParameterFloat("morphZ", "Morph Z", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.5f, synth::fractionPercentAttributes()));
        addParameter(morph3dParam = new juce::AudioParameterBool("morph3d", "3D", false));
        directions_.addTo(*this, synth::fractionPercentAttributes());
        addSnapshotParameters();
    }

    void prepareToPlay(double sampleRate, int /*samplesPerBlock*/) override {
        prepareSnapshots(sampleRate);
        currentSampleRate = sampleRate;
        shSmoother.reset(sampleRate, 0.05); // 50ms default ramp for smooth glide
        // Level scales the emitted CV directly, so an automated step steps every destination
        // downstream. Snapped at prepare so a static render is unchanged.
        smoothedLevel.reset(sampleRate, 0.01);
        smoothedLevel.setCurrentAndTargetValue(levelParam->get());
        smoothedPhase.reset(sampleRate, 0.01);
        smoothedPhase.setCurrentAndTargetValue(phaseParam->get() / 360.0f);
        fadeSamplesElapsed = 0.0;
        fading = false;
        snapPhaseOffset = true;
    }

    void releaseResources() override {}

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Two separate branches, per docs/architecture/module-base.md#bypassmute-contract. A pure
        // source has no dry audio path to pass through, so bypass clears here rather than
        // returning early — but it stays its own branch so the two cases can never be conflated.
        if (isBypassed()) {
            clearOutputs(buffer);
            if (auto* vb = getVisualBuffer())
                vb->pushConstant(0.0f, buffer.getNumSamples());
            return;
        }

        if (isMuted()) {
            clearOutputs(buffer);
            if (auto* vb = getVisualBuffer())
                vb->pushConstant(0.0f, buffer.getNumSamples());
            return;
        }

        if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
            return;

        // Rate/Level/Glide CV, read once per block (docs/modules/modulation.md#cv-in-normalised-units).
        // ch0 must be read before the sample loop below overwrites it with the CV output.
        const float rateCv = blockCV(buffer, 0);
        const float levelCv = blockCV(buffer, 1);
        const float glideCv = blockCV(buffer, 2);
        const float phaseCv = blockCV(buffer, kPhaseChannel);
        const float fadeInCv = blockCV(buffer, kFadeInChannel);
        const float morphXCv = blockCV(buffer, kMorphXChannel);
        const float morphYCv = blockCV(buffer, kMorphYChannel);
        morphXCV.store(morphXCv, std::memory_order_relaxed);
        morphYCV.store(morphYCv, std::memory_order_relaxed);
        const float morphZCv = blockCV(buffer, kMorphZChannel);
        morphZCV.store(morphZCv, std::memory_order_relaxed);
        const auto extraCv = readExtraCv(buffer);
        directions_.storeCv(extraCv);

        auto* channelData0 = buffer.getWritePointer(0);

        // Process MIDI for Retrig. A restart is also what starts the Fade In ramp: with Retrig off
        // the LFO is not note-aware at all, so Fade In never runs.
        if (retrigParam->get()) {
            for (const auto metadata : midiMessages) {
                auto msg = metadata.getMessage();
                if (msg.isNoteOn()) {
                    phase = 0.0f;
                    fadeSamplesElapsed = 0.0;
                    fading = true;
                    snapPhaseOffset = true;
                    ++restartCount_;
                }
            }
        }
        const float fadeInSamples =
            modulateNormalised(*fadeInParam, fadeInParam->get(), fadeInCv) * 0.001f * (float)currentSampleRate;

        // Sync mode while the song plays (Retrig off): the phase is the song position inside one cycle, so
        // a 1-bar LFO starts its cycle on every bar line. Otherwise the phase free-runs as before.
        if (modeParam->get() && !retrigParam->get()) {
            if (auto* ph = getPlayHead()) {
                if (auto pos = ph->getPosition()) {
                    if (pos->getIsPlaying() && pos->getPpqPosition().hasValue()) {
                        const double cycleBeats = (double)synth::lfoRateDivisionBeats(rateSyncParam->getIndex());
                        const double cyclePos = *pos->getPpqPosition() / cycleBeats;
                        phase = (float)(cyclePos - std::floor(cyclePos));
                        if (phase >= 1.0f)
                            phase = 0.0f;
                    }
                }
            }
        }

        const float rate = resolveRateHz(rateCv);

        // Rate is a frequency: stepping it changes the phase increment while the phase itself
        // stays continuous, so it cannot click. Deliberately not smoothed.
        float phaseIncrement = rate / (float)currentSampleRate;
        smoothedLevel.setTargetValue(modulateNormalised(*levelParam, levelParam->get(), levelCv));
        // The Phase offset is smoothed so turning the knob never steps the output, but a restart (and
        // the first block after prepare) lands exactly on the offset instead of gliding there.
        const float phaseTarget = modulateNormalised(*phaseParam, phaseParam->get(), phaseCv) / 360.0f;
        if (snapPhaseOffset) {
            smoothedPhase.setCurrentAndTargetValue(phaseTarget);
            snapPhaseOffset = false;
        } else {
            smoothedPhase.setTargetValue(phaseTarget);
        }
        int shape = shapeParam->getIndex();
        // The Custom wave: the shapes blended at the morph cursor, once per block (and only when the list or the
        // cursor changed); the sample loop below reads the resulting table.
        const synth::LfoCustomWave::Table* customTable = nullptr;
        if (shape == kCustomShapeIndex)
            customTable = &shapes_.blend(
                modulateNormalised(*morphXParam, morphXParam->get(), morphXCv),
                modulateNormalised(*morphYParam, morphYParam->get(), morphYCv),
                morph3dParam->get() ? std::optional(modulateNormalised(*morphZParam, morphZParam->get(), morphZCv))
                                    : std::nullopt,
                directions_.modulated(morph3dParam->get(), extraCv, &modulateNormalised));

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample) {
            const float level = smoothedLevel.getNextValue();
            float currentSample = 0.0f;

            // The wave is read at the free-running phase plus the Phase offset; the S&H step
            // clock below keeps using the bare phase. An offset of exactly 0 is the old path.
            const float phaseOffset = smoothedPhase.getNextValue();
            float readPhase = phase;
            if (phaseOffset != 0.0f) {
                readPhase += phaseOffset - std::floor(phaseOffset);
                readPhase -= std::floor(readPhase);
            }

            switch (shape) {
            case 0: // Sine
                currentSample = std::sin(readPhase * juce::MathConstants<float>::twoPi);
                break;
            case 1: // Triangle
                currentSample = 2.0f * std::abs(2.0f * (readPhase - std::floor(readPhase + 0.5f))) - 1.0f;
                break;
            case 2: // Sawtooth
                currentSample = 2.0f * (readPhase - 0.5f);
                break;
            case 3: // Square
                currentSample = (readPhase < 0.5f) ? 1.0f : -1.0f;
                break;
            case 4: // S&H
                // The value is managed by shSmoother
                currentSample = shSmoother.getNextValue();
                break;
            case 5: { // Custom: linear interpolation over the published 1024-entry table.
                const float pos = readPhase * (float)synth::LfoCustomWave::kTableSize;
                const int i = juce::jlimit(0, synth::LfoCustomWave::kTableSize - 1, (int)pos);
                const float f = pos - (float)i;
                currentSample =
                    (*customTable)[(size_t)i] + ((*customTable)[(size_t)i + 1] - (*customTable)[(size_t)i]) * f;
                currentSample = currentSample * 2.0f - 1.0f; // table is 0..1 -> bipolar -1..1 like every other shape
                break;
            }
            }

            // Advance phase
            phase += phaseIncrement;

            // Wrap and handle S&H trigger
            if (phase >= 1.0f) {
                phase -= 1.0f;
                if (shape == 4) {
                    // Trigger new random value
                    lastRandomSample = (random.nextFloat() * 2.0f) - 1.0f;

                    // Glide is read only at this S&H step edge, where it re-times the ramp to the
                    // next held value — a discrete event, nothing to smooth. glideCv was captured
                    // once per block above, the same convention as every other CV jack.
                    float glideValue = modulateNormalised(*glideParam, glideParam->get(), glideCv);
                    if (glideValue <= 0.0f) {
                        shSmoother.setCurrentAndTargetValue(lastRandomSample);
                    } else {
                        // 0..1 is a glide of 0..0.5 s.
                        shSmoother.reset(currentSampleRate, juce::jmax(0.001f, glideValue * 0.5f));
                        shSmoother.setTargetValue(lastRandomSample);
                    }
                }
            }

            if (!bipolarParam->get()) {
                // Unipolar conversion: map [-1, 1] to [0, 1]
                currentSample = (currentSample + 1.0f) * 0.5f;
            }

            float outputSample = currentSample * level;
            if (fading) {
                // Linear ramp 0 -> 1 over the Fade In time. A time of 0 (or one set to 0 mid-ramp)
                // ends the ramp at full output.
                const float gain = fadeInSamples > 0.0f ? (float)fadeSamplesElapsed / fadeInSamples : 1.0f;
                if (gain >= 1.0f)
                    fading = false;
                else
                    outputSample *= gain;
                fadeSamplesElapsed += 1.0;
            }
            channelData0[sample] = outputSample;
        }

        // The scope shows exactly what was written out.
        if (auto* vb = getVisualBuffer())
            vb->pushBlock(channelData0, buffer.getNumSamples());

        // ch1-4 (Level/Glide/Phase/Fade In CV in) are silent pass-throughs on the way out, same as Sample &
        // Hold's ch1-6 — clearing them stops the raw CV values leaking downstream as output.
        clearOutputsFrom(1, buffer);

        // Once per block, not per sample -- the same convention ADSRModule's own
        // playheadProgress uses (ADSRModule.h) -- for the card's curve and the shapes window to
        // poll from their gated timers.
        // The playhead shows where the wave is actually being read, i.e. including the Phase offset.
        const float shownPhase = phase + smoothedPhase.getCurrentValue();
        uiPhase_.store(shownPhase - std::floor(shownPhase), std::memory_order_relaxed);
        uiPlayhead_.store({shownPhase - std::floor(shownPhase), rate, ++publishCount_, restartCount_, 0});
    }

    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    /** "rateSync" gained "2/1".."8/1" at its end; plugin-host blobs saved before that hold a value
     *  normalised over the old 8 choices. */
    int legacyChoiceCount(const juce::String& paramId) const override {
        return paramId == "rateSync" ? synth::kLfoLegacyRateDivisionCount : ModuleBase::legacyChoiceCount(paramId);
    }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::LFO; }
    bool isModSourceBipolar() const override { return bipolarParam->get(); }
    juce::String getOutputPortLabel(int) const override { return "CV"; }
    ModuleType getModuleType() const override { return ModuleType::LFO; }

    juce::String getInputPortLabel(int i) const override {
        const juce::String labels[] = {"Rate",    "Level",   "Smooth",  "Phase",   "Fade In", "Morph X",
                                       "Morph Y", "Morph Z", "Morph 4", "Morph 5", "Morph 6"};
        if (const auto snap = snapInputLabel(i, kNumInputs))
            return *snap;
        return (i >= 0 && i < kNumInputs) ? labels[i] : ModuleBase::getInputPortLabel(i);
    }

    // Only ch0 (CV out) is visible; ch1-6 are silent pass-throughs (see class comment).
    int getVisibleOutputPortCount() const override { return 1; }
    int getVisibleInputPortCount() const override { return kNumInputs + snapJackCount(); }

    // Every raw input channel this module declares must be claimed here, or an unclaimed one
    // below getVisibleInputPortCount() becomes a phantom poly-group head
    // (docs/modules/modulation.md#logical-port-api).
    LogicalPort mapInputChannel(int raw) const override {
        if (raw >= 0 && raw < kNumInputs) {
            LogicalPort p;
            p.visibleJackIndex = raw;
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        }
        return snapInputPort(raw, kNumInputs).value_or(ModuleBase::mapInputChannel(raw));
    }

    LogicalPort mapOutputChannel(int raw) const override {
        if (raw == 0) {
            LogicalPort p;
            p.visibleJackIndex = 0;
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        }
        return ModuleBase::mapOutputChannel(raw); // ch1-4: hidden pass-throughs, not a jack
    }

    // Every continuous parameter gets a CV jack
    // (docs/modules/modulation.md#every-continuous-parameter-is-a-target). paramId binds each
    // jack to its knob; a jack name need not equal its knob name, so it would not match without it. The three Morph
    // targets are knob-only (no gutter row): a cable lands on the knob's ring, so the LFO card keeps its jack column.
    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"Rate", 0, "rateHz"},
                                {"Level", 1, "level"},
                                {"Smooth", 2, "glide"},
                                {"Phase", kPhaseChannel, "phase"},
                                {"Fade In", kFadeInChannel, "fadeIn"},
                                {"Morph X", kMorphXChannel, "morphX", true},
                                {"Morph Y", kMorphYChannel, "morphY", true},
                                {"Morph Z", kMorphZChannel, "morphZ", true},
                                {"Morph 4", kMorph4Channel, "morph4", true},
                                {"Morph 5", kMorph4Channel + 1, "morph5", true},
                                {"Morph 6", kMorph4Channel + 2, "morph6", true}});
    }

    // ---- Custom waveform (message thread only, except where noted) ------------

    /** The wave of the FIRST shape: sanitises it, stores it (the other shapes stay), re-renders the audio-thread
     *  table and bumps the generation counter -- called by the card's forward-sync (ModuleComponentLfoCard.cpp). With
     *  one shape this is the whole Custom wave, exactly as before shapes existed. */
    void setCustomWave(const synth::LfoCustomWave& wave) {
        auto list = shapes_.getShapes();
        list.shapes.front().curve = wave;
        shapes_.setShapes(list);
    }
    /** Replaces the curve of shape `index` (clamped into the list) and keeps the rest: the card's small curve editor
     *  works on the shape nearest the cursor. */
    void setCustomShapeCurve(int index, const synth::LfoCustomWave& wave) {
        auto list = shapes_.getShapes();
        list.shapes[(size_t)juce::jlimit(0, (int)list.shapes.size() - 1, index)].curve = wave;
        shapes_.setShapes(list);
    }
    /** The first shape's wave. */
    const synth::LfoCustomWave& getCustomWave() const noexcept { return shapes_.getShapes().shapes.front().curve; }
    /** The Custom wave's shapes on the morph map. */
    const synth::LfoCustomShapes& getCustomShapes() const noexcept { return shapes_.getShapes(); }
    void setCustomShapes(const synth::LfoCustomShapes& shapes) { shapes_.setShapes(shapes); }
    /** Fixes the S&H dice, so a test can render the same random steps twice. Audio-thread unsafe: call before playing.
     */
    void seedRandom(juce::int64 seed) { random.setSeed(seed); }
    /** Bumped by every setCustomWave/setCustomShapes call -- the card polls this against its own last-seen value
     *  to reverse-sync after an undo/redo or preset load it didn't itself just write. */
    int getCustomWaveGeneration() const noexcept { return shapes_.getGeneration(); }
    /** The morph cursor as set on its knobs (no CV). */
    float getCurrentMorphX() const { return morphXParam->get(); }
    float getCurrentMorphY() const { return morphYParam->get(); }
    /** The morph cursor as the sound plays it: the knob plus its CV, as of the last block (any thread). */
    float getModulatedMorphX() const {
        return modulateNormalised(*morphXParam, morphXParam->get(), morphXCV.load(std::memory_order_relaxed));
    }
    float getModulatedMorphY() const {
        return modulateNormalised(*morphYParam, morphYParam->get(), morphYCV.load(std::memory_order_relaxed));
    }
    /** Whether the morph map's third direction counts. */
    bool isMorph3D() const { return morph3dParam->get(); }
    float getCurrentMorphZ() const { return morphZParam->get(); }
    float getModulatedMorphZ() const {
        return modulateNormalised(*morphZParam, morphZParam->get(), morphZCV.load(std::memory_order_relaxed));
    }
    /** The depth a display blends with: empty while 3D is off, else the modulated cursor depth. */
    std::optional<float> getDisplayMorphZ() const {
        return isMorph3D() ? std::optional<float>(getModulatedMorphZ()) : std::nullopt;
    }
    /** Morph 4..6 as set on their knobs; `mask` is the directions switched on while 3D is. */
    synth::morph::ExtraCursor getCurrentExtra() const { return directions_.knobs(isMorph3D()); }
    /** The same as the sound plays it: knobs plus CV, as of the last block (any thread). */
    synth::morph::ExtraCursor getModulatedExtra() const {
        return directions_.lastModulated(isMorph3D(), &modulateNormalised);
    }
    /** Written once per block by processBlock (audio thread); read by the card's gated 15 Hz
     *  playhead poll. */
    float getPhaseForUI() const noexcept { return uiPhase_.load(std::memory_order_relaxed); }
    /** The same phase with what the card needs to move its marker between blocks (any thread). */
    synth::PlayheadSnapshot getPlayheadForUI() const noexcept { return uiPlayhead_.load(); }

    /** `{}` while the shapes are still the one Triangle default (regardless of the current shape index --
     *  a Custom wave sculpted while on another shape must not be lost when the user switches back
     *  and forth), else `LfoCustomShapes::toVar()`: the bare wave JSON for a single plain shape (what every
     *  project saved before shapes existed), the shape list otherwise. */
    juce::var getExtraState() const override {
        const auto& list = shapes_.getShapes();
        return list.isDefault() ? juce::var() : list.toVar();
    }
    /** A void/absent state (no extra-state key at all, or an explicit void var) resolves to the
     *  default wave -- LfoCustomShapes::fromVar gives that outcome for any non-object var, and reads a
     *  pre-shapes bare wave as one shape. */
    void setExtraState(const juce::var& state) override { shapes_.setShapes(synth::LfoCustomShapes::fromVar(state)); }
    /** The shapes are only curve points, map coordinates and short whitelisted names (fromUntrustedVar caps
     *  the count at 16, each curve's points at kMaxUntrustedPoints (64, below the 256 a user can draw); garbage becomes
     * the default wave), so AI-authored patches may set them too: with Retrig on it is a per-note shape such as a pitch
     * swoop (docs/ai/patch-safety.md). A shape list that holds nothing usable leaves the current shapes alone; the bare
     * wave format behaves as it always did. */
    void setUntrustedExtraState(const juce::var& state) override {
        if (!synth::LfoCustomShapes::isShapeListVar(state)) {
            shapes_.setShapes(synth::LfoCustomShapes::fromVar(state, synth::LfoCustomWave::kMaxUntrustedPoints));
            return;
        }
        synth::LfoCustomShapes parsed;
        if (synth::LfoCustomShapes::fromUntrustedVar(state, parsed))
            shapes_.setShapes(parsed);
    }

private:
    /** The LFO rate in Hz for this block: the Rate knob (plus its CV) in Hz mode, the tempo
        division in Sync mode. */
    static synth::morph::DirectionParams::Values readExtraCv(const juce::AudioBuffer<float>& buffer) {
        synth::morph::DirectionParams::Values cv{};
        for (int i = 0; i < synth::morph::kExtraDirections; ++i)
            cv[(size_t)i] = blockCV(buffer, kMorph4Channel + i);
        return cv;
    }

    float resolveRateHz(float rateCv) {
        float rate = 0.0f;
        if (!modeParam->get()) { // Hz
            // Rate CV only applies in Hz mode: it moves rateHz in its own (skewed) normalised
            // range, same convention as every other block-rate CV jack.
            rate = modulateNormalised(*rateHzParam, rateHzParam->get(), rateCv);
        } else { // Sync
            // Sync mode's rate is a tempo division, not a knob value — there is nothing for Rate
            // CV to move against, so it is deliberately ignored here.
            // Calculate rate from BPM
            // For now, assume 120 if no PlayHead or BPM is available.
            // Ideally get from PlayHead.
            double bpm = 120.0;
            if (auto* ph = getPlayHead()) {
                if (auto pos = ph->getPosition()) {
                    if (pos->getBpm().hasValue())
                        bpm = *pos->getBpm();
                }
            }

            const float subdivision = synth::lfoRateDivisionBeats(rateSyncParam->getIndex());

            // Frequency = BPM / 60 / subdivision_in_beats?
            // rate in Hz = 1 / (time associated with subdivision)
            // time for 1 beat = 60 / BPM
            // time for subdivision = (60 / BPM) * subdivision (where 1/4 is 1 beat)
            // Wait, standard musical notation:
            // 1/4 note at 120 BPM: 60/120 = 0.5s. Freq = 2Hz.
            // subdivision var above logic:
            // index 2 (1/4) -> 1.0 beats.
            // length in seconds = (60.0 / bpm) * subdivision_beats
            // Freq = 1.0 / length
            rate = 1.0f / ((60.0 / bpm) * subdivision);
        }
        return rate;
    }

    synth::LfoShapeBlender shapes_; // the Custom wave: shape list (message thread) and blended table (audio thread)
    std::atomic<float> uiPhase_{0.0f};
    synth::AtomicPlayhead uiPlayhead_;
    std::uint8_t publishCount_ = 0; // audio thread only
    std::uint8_t restartCount_ = 0; // audio thread only

    juce::AudioParameterChoice* shapeParam;
    juce::AudioParameterBool* modeParam; // Sync (true)
    juce::AudioParameterFloat* rateHzParam;
    juce::AudioParameterChoice* rateSyncParam;
    juce::AudioParameterBool* bipolarParam;
    juce::AudioParameterBool* retrigParam;
    juce::AudioParameterFloat* levelParam;
    juce::AudioParameterFloat* glideParam;
    juce::AudioParameterFloat* phaseParam;
    juce::AudioParameterFloat* fadeInParam;
    juce::AudioParameterFloat* morphXParam;
    juce::AudioParameterFloat* morphYParam;
    juce::AudioParameterFloat* morphZParam;
    juce::AudioParameterBool* morph3dParam;
    synth::morph::DirectionParams directions_;
    std::atomic<float> morphXCV{0.0f};
    std::atomic<float> morphYCV{0.0f};
    std::atomic<float> morphZCV{0.0f};

    float phase = 0.0f;
    double currentSampleRate = 44100.0;

    float lastRandomSample = 0.0f;
    juce::Random random;
    juce::LinearSmoothedValue<float> shSmoother;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedLevel;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedPhase; // Phase offset, in turns
    double fadeSamplesElapsed = 0.0;
    bool snapPhaseOffset = true; // next block takes the Phase offset at once
    bool fading = false;         // false until a restart starts a ramp, and again once it completes
};
