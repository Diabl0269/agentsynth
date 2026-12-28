#pragma once

#include "Envelope/EnvelopeGenerator.h"
#include "Envelope/EnvelopeTempoSync.h"
#include "Envelope/MinimumLength.h"
#include "ModuleBase.h"
#include "ParameterText.h"
#include "SchmittTrigger.h"
#include "ThresholdMeterSource.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

class ADSRModule
    : public ModuleBase
    , public ThresholdMeterSource {
public:
    ADSRModule(const juce::String& name = "ADSR")
        : ModuleBase(name, 16, 16) // 8 gate CV per voice + shared Threshold/Attack/Hold/Decay/Sustain/Release/
                                   // Velocity/Min Length CV (ch8-15); 8 env + silent ch8-15. Outputs match inputs so
                                   // the highest CV channel read (15) never aliases a live graph buffer -- see
                                   // docs/modules/poly-channel-layout.md.
    {
        // Times move to a LINEAR [0, 5] range; the retired minimum-time clamps (2 ms attack /
        // 5 ms release) are gone from the PARAMETER on purpose -- 0 ms is a real, reachable,
        // displayable value, not a bug, and nothing here silently raises it. `EnvelopeGenerator`
        // still floors the stage's *effective* time internally to a fixed, much smaller
        // click-free minimum (0.1 ms attack, 1 ms decay/release; see its `kMinAttackSeconds` /
        // `kMinRampSeconds`) -- a one-sample full-scale level jump is audible regardless of
        // whether the user asked for 0 ms explicitly or an automation lane swept down to it, so
        // "0 ms" reads as "as fast as is click-free", not as a literal single-sample cliff. The
        // knob feel at the new 1 ms attack default lives on the slider itself
        // (the card body's ADSR special case, CardBody.cpp's applyAdsrTimeSkew), never on the
        // parameter's own range -- a skewed NormalisableRange here would badly worsen
        // AIStateMapper's pre-existing untrusted in-[0,1] rescale misfire. See
        // docs/modules/modules.md#adsr-envelope-module for the full rationale and for why 5.0 stays the ceiling.
        //
        // Every float param below also carries readout Attributes (ms/s for the four
        // stage times, dB for sustain, percent for the three curve amounts) so the envelope card's
        // knobs and any host's generic automation UI show clean text ("1.0 ms", "-6.0 dB")
        // instead of the raw linear value ("0.0010000000...") -- see adsrTimeAttributes() /
        // adsrSustainAttributes() / adsrCurveAttributes() below. This is display-only: the
        // NormalisableRange stays exactly as it was (linear, unskewed) for patch compatibility
        // and the AIStateMapper rescale heuristic.
        addParameter(attackParam = new juce::AudioParameterFloat(
                         "attack", "Attack", juce::NormalisableRange<float>(0.0f, 5.0f), 0.001f, adsrTimeAttributes()));
        addParameter(decayParam = new juce::AudioParameterFloat(
                         "decay", "Decay", juce::NormalisableRange<float>(0.0f, 5.0f), 1.0f, adsrTimeAttributes()));
        addParameter(sustainParam =
                         new juce::AudioParameterFloat("sustain", "Sustain", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       1.0f, adsrSustainAttributes()));
        addParameter(releaseParam =
                         new juce::AudioParameterFloat("release", "Release", juce::NormalisableRange<float>(0.0f, 5.0f),
                                                       0.015f, adsrTimeAttributes()));
        addParameter(holdParam = new juce::AudioParameterFloat(
                         "hold", "Hold", juce::NormalisableRange<float>(0.0f, 5.0f), 0.0f, adsrTimeAttributes()));
        addParameter(attackCurveParam = new juce::AudioParameterFloat("attackCurve", "Attack Curve",
                                                                      juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f,
                                                                      adsrCurveAttributes()));
        addParameter(decayCurveParam = new juce::AudioParameterFloat("decayCurve", "Decay Curve",
                                                                     juce::NormalisableRange<float>(-1.0f, 1.0f), 0.65f,
                                                                     adsrCurveAttributes()));
        addParameter(releaseCurveParam = new juce::AudioParameterFloat("releaseCurve", "Release Curve",
                                                                       juce::NormalisableRange<float>(-1.0f, 1.0f),
                                                                       0.65f, adsrCurveAttributes()));
        // Tempo sync: BPM mode is REAL sync, not a display-only snap -- each timed stage
        // gets its own note-division choice, sharing `envelopeNoteDivisions()` (the same
        // names/order as LFOModule's rateSync, whose list adds the bar lengths). `tempoSync` off (default) leaves the
        // ms params above in sole control, unchanged; the four *Div params still exist and round-trip in every patch
        // either way, so flipping the toggle later never loses a prior sync setting. Defaults are the closest available
        // division to each ms default at 120 BPM -- decay's 1.0 s default lands on "1/2" exactly (2 beats @ 120 BPM);
        // attack/hold/release all want something far shorter than the coarsest division below "1/32" gets them (62.5 ms
        // vs. 1/0/15 ms), which is an accepted tradeoff of sync's coarser resolution, not a bug. The text is what the
        // card's Free/Sync switch shows for off and on.
        addParameter(tempoSyncParam = new juce::AudioParameterBool(
                         "tempoSync", "Sync", false,
                         juce::AudioParameterBoolAttributes().withStringFromValueFunction(
                             [](bool on, int) { return on ? juce::String("Sync") : juce::String("Free"); })));
        addParameter(attackDivParam =
                         new juce::AudioParameterChoice("attackDiv", "Attack Div", synth::envelopeNoteDivisions(), 2));
        addParameter(holdDivParam =
                         new juce::AudioParameterChoice("holdDiv", "Hold Div", synth::envelopeNoteDivisions(), 2));
        addParameter(decayDivParam =
                         new juce::AudioParameterChoice("decayDiv", "Decay Div", synth::envelopeNoteDivisions(), 6));
        addParameter(releaseDivParam = new juce::AudioParameterChoice("releaseDiv", "Release Div",
                                                                      synth::envelopeNoteDivisions(), 2));
        // `gateThreshold`, not `threshold` / `trigThreshold`: Compressor owns `threshold` as dB,
        // Sample & Hold / Comparator own `trigThreshold` as bipolar CV. ADSR gates are unipolar.
        // The default sits at the Oscillator's restart level (GateEdges::kThreshold) and below the lowest Poly MIDI
        // gate (kMinVelocityGateLevel), so every note restarts its phase and opens the envelope on the same sample;
        // it used to be 0.5, which dropped every note under velocity 64. A stored module keeps the value it saved.
        addParameter(thresholdParam = new juce::AudioParameterFloat(
                         "gateThreshold", "Threshold", juce::NormalisableRange<float>(0.0f, 1.0f),
                         kDefaultGateThreshold, synth::fractionPercentAttributes()));
        addParameter(polyParam = new juce::AudioParameterBool("poly", "Poly", false));
        // Velocity: how far the note's velocity scales the output, in percent. 0 ignores velocity. A new envelope
        // starts at kDefaultVelocityPercent so a harder note is a louder note out of the box; a stored node or
        // state blob without the key predates it and keeps 0 (see applyStoredParamDefaults).
        addParameter(velocityParam = new juce::AudioParameterFloat(
                         "velocity", "Velocity", juce::NormalisableRange<float>(0.0f, 100.0f), kDefaultVelocityPercent,
                         synth::percentAttributes()));
        addMuteParameter();
        // Appended after the mute parameter so no earlier parameter moves. Legato applies to MIDI note
        // messages only; a Gate CV drives the envelope exactly as it always did.
        addParameter(legatoParam = new juce::AudioParameterBool("legato", "Legato", false));
        // The shortest a note plays: a quicker key press or gate releases only once it has passed. 0 is off.
        addParameter(minLengthParam = new juce::AudioParameterFloat("minLength", "Min Length",
                                                                    juce::NormalisableRange<float>(0.0f, 5.0f), 0.0f,
                                                                    adsrTimeAttributes()));
        enableVisualBuffer(true);
    }

    /** A stored node saved before the Velocity default rose has no key for it: it keeps the 0 it had, so an old
        project sounds as it did. A model-authored node (`trusted` false) keeps the current default. */
    void applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) override {
        if (trusted && !storedParams.contains("velocity"))
            *velocityParam = 0.0f;
    }
    /** The same for a binary state blob without the key. */
    void setStateInformation(const void* data, int sizeInBytes) override {
        ModuleBase::setStateInformation(data, sizeInBytes);
        if (auto xml = getXmlFromBinary(data, sizeInBytes);
            xml != nullptr && xml->hasTagName("ModuleState") && !xml->hasAttribute("velocity"))
            *velocityParam = 0.0f;
    }

    /** Velocity (percent) of a freshly created envelope. */
    static constexpr float kDefaultVelocityPercent = 50.0f;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        juce::ignoreUnused(samplesPerBlock);
        preparedSampleRate_ = sampleRate;
        for (int v = 0; v < MAX_VOICES; ++v) {
            envelopes[v].setSampleRate(sampleRate);
            envelopes[v].reset();
            gateTriggers[v].reset();
            previousActive[v] = false;
            riseSamplesLeft[v] = 0;
            minLength_[v].reset();
        }
        wasPlaying_ = false;
        heldNotes.reset();
        lastTriggeredVoice = 0;
        resetMeters();
        effectiveThreshold.store(thresholdParam->get(), std::memory_order_relaxed);
        playheadStage.store(synth::EnvelopeStage::Idle, std::memory_order_relaxed);
        playheadProgress.store(0.0f, std::memory_order_relaxed);
        playheadLevel.store(0.0f, std::memory_order_relaxed);
        lastSeenBpm.store(120.0, std::memory_order_relaxed);
        // Sustain is the one envelope parameter that is a LEVEL, not a stage time:
        // EnvelopeGenerator reads it fresh every sample (as Decay's live target and as the flat
        // Sustain output), so a per-sample smoother lets automation retarget an in-flight decay
        // or a held note smoothly instead of stepping. Attack/Hold/Decay/Release are stage
        // *times* and are deliberately left unsmoothed -- EnvelopeGenerator turns a time change
        // mid-ramp into a slope change, never a level jump, entirely on its own.
        smoothedSustain.reset(sampleRate, 0.02);
        smoothedSustain.setCurrentAndTargetValue(sustainParam->get());
        // The Velocity amount is an output gain, so a knob step would click: 10 ms smoother. Each
        // voice's own velocity scale slews in 5 ms when a retrigger lands on a sounding envelope.
        smoothedVelocity.reset(sampleRate, 0.01);
        smoothedVelocity.setCurrentAndTargetValue(velocityParam->get() * 0.01f);
        velocitySlewStep = 1.0f / (0.005f * (float)sampleRate);
        riseWindowSamples = (int)(0.01 * sampleRate); // twice Poly MIDI's 5 ms gate rise
        for (int v = 0; v < MAX_VOICES; ++v) {
            voiceVelocity[v] = 1.0f;
            velocityScale[v] = 1.0f;
        }
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        restedLastBlock_.store(false, std::memory_order_relaxed);
        if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
            return;
        // Pure source / CV generator: there is no dry audio path, so both branches clear. Kept as two conditions so a
        // fused `isBypassed() || isMuted()` cannot sneak back in.
        if (isBypassed()) {
            renderSilence(buffer);
            return;
        }
        if (isMuted()) {
            renderSilence(buffer);
            return;
        }

        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();

        // Sustain is read fresh every sample directly off `smoothedSustain` in each per-sample
        // loop below (never pre-computed into a buffer sized off `numSamples`): a host is free
        // to hand a block larger than the `samplesPerBlock` given to `prepareToPlay`, and the
        // audio callback must never allocate (root CLAUDE.md), so there is deliberately no
        // scratch vector here to resize.
        // Sustain CV: a LEVEL, not a stage time, so tempo sync -- which only recomputes
        // the four *time* params below -- never gates it; it always applies. Read once per block
        // like every other parameter-CV jack added under the normalised-CV convention
        // (docs/modules/modulation.md#cv-in-normalised-units), then fed into the same per-sample
        // smoother the base parameter already used.
        const float modulatedSustain =
            modulateNormalised(*sustainParam, *sustainParam, blockCV(buffer, kSustainChannel));
        smoothedSustain.setTargetValue(modulatedSustain);
        modulatedSustainLevel.store(modulatedSustain, std::memory_order_relaxed);

        // Velocity amount: a level (an output gain), so like Sustain it is never gated by tempo sync.
        smoothedVelocity.setTargetValue(
            0.01f * modulateNormalised(*velocityParam, velocityParam->get(), blockCV(buffer, kVelocityChannel)));

        const bool poly = *polyParam;
        const float baseThreshold = thresholdParam->get();
        const float* thresholdCV = numChannels > kThresholdChannel ? buffer.getReadPointer(kThresholdChannel) : nullptr;

        const StageTimes times = resolveStageTimes(buffer);
        const float attack = times.attack;
        const float hold = times.hold;
        const float decay = times.decay;
        const float release = times.release;
        const float attackCurve = *attackCurveParam;
        const float decayCurve = *decayCurveParam;
        const float releaseCurve = *releaseCurveParam;

        if (renderShortcutsEnabled() && renderIdleBlock(buffer, midiMessages, poly, baseThreshold, thresholdCV))
            return;

        const RenderSettings settings{baseThreshold, thresholdCV, attack,     hold,         decay,
                                      release,       attackCurve, decayCurve, releaseCurve, minLengthSamples(buffer)};
        const RenderResult result =
            poly ? renderPoly(buffer, midiMessages, settings) : renderMono(buffer, midiMessages, settings);

        meterLevel.store(result.meterPeak, std::memory_order_relaxed);
        effectiveThreshold.store(result.lastThreshold, std::memory_order_relaxed);
        overThreshold.store(poly ? gateTriggers[0].high : previousActive[0], std::memory_order_relaxed);
        if (result.fired > 0)
            triggerCount.fetch_add(result.fired, std::memory_order_relaxed);

        // Lock-free UI playhead for the most recently (re)triggered voice, written once per
        // block -- not per sample -- for a future graph-editor overlay.
        publishPlayhead(numSamples);
    }

    // processBlock consumes note-on/off to drive heldNotes (a MIDI fallback for the Gate
    // input) but never writes to the MIDI buffer.
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    /** The four *Div lists gained triplets and dotted values at their end; plugin-host blobs saved before that hold
     *  a value normalised over the old eight choices. */
    int legacyChoiceCount(const juce::String& paramId) const override {
        const bool isDivision =
            paramId == "attackDiv" || paramId == "holdDiv" || paramId == "decayDiv" || paramId == "releaseDiv";
        return isDivision ? synth::kLegacyNoteDivisionCount : ModuleBase::legacyChoiceCount(paramId);
    }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::Envelope; }
    // An envelope rises from 0, it never swings negative -- the depth band is [base, base+amount].
    bool isModSourceBipolar() const override { return false; }
    juce::String getInputPortLabel(int i) const override {
        switch (i) {
        case 0:
            return "Gate";
        case 1:
            return "Threshold";
        case 2:
            return "Attack";
        case 3:
            return "Hold";
        case 4:
            return "Decay";
        case 5:
            return "Sustain";
        case 6:
            return "Release";
        case 7:
            return "Velocity";
        case 8:
            return "Min Length";
        default:
            return ModuleBase::getInputPortLabel(i);
        }
    }
    juce::String getOutputPortLabel(int) const override { return "Env"; }
    int getVisibleInputPortCount() const override {
        return 9;
    } // Gate, Threshold, Attack, Hold, Decay, Sustain, Release, Velocity, Min Length
    int getVisibleOutputPortCount() const override { return 1; }
    ModuleType getModuleType() const override { return ModuleType::ADSR; }

    std::vector<ModulationTarget> getModulationTargets() const override {
        return {{"Threshold", kThresholdChannel},
                {"Attack", kAttackChannel, "attack"},
                {"Hold", kHoldChannel, "hold"},
                {"Decay", kDecayChannel, "decay"},
                {"Sustain", kSustainChannel, "sustain"},
                {"Release", kReleaseChannel, "release"},
                {"Velocity", kVelocityChannel, "velocity"},
                {"Min Length", kMinLengthChannel, "minLength"}};
    }

    LogicalPort mapInputChannel(int raw) const override {
        LogicalPort p;
        if (polyParam->get()) {
            if (raw >= 0 && raw <= 7) {
                p.visibleJackIndex = 0;
                p.role = PortRole::Gate;
                p.isPolyGroupHead = (raw == 0);
                p.polyVoiceSpan = (raw == 0) ? 8 : 1;
                return p;
            }
        } else if (raw == 0) {
            p.visibleJackIndex = 0;
            p.role = PortRole::Gate;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        } else if (raw >= 1 && raw <= 7) {
            // Mono raw 1-7 are poly's gate voices and carry nothing. Left to the default they would head jacks 1-7
            // beside the real CV channels, and a cable from an audio-role jack (a Macro In) would pick the empty one.
            p.visibleJackIndex = raw;
            p.role = PortRole::Other;
            p.isPolyGroupHead = false;
            return p;
        }
        // Threshold + the five stage-time/level CV jacks: shared across every voice,
        // exactly like Threshold -- each is its own mono jack, never a poly fan, so a signal on
        // ch9-13 alone is never mistaken for a poly gate head (mapInputChannel is what decides
        // that, not the raw channel range alone -- see docs/modules/poly-channel-layout.md).
        struct SharedCvJack {
            int channel;
            int jack;
        };
        static constexpr SharedCvJack kSharedCvJacks[] = {
            {kThresholdChannel, 1}, {kAttackChannel, 2},  {kHoldChannel, 3},     {kDecayChannel, 4},
            {kSustainChannel, 5},   {kReleaseChannel, 6}, {kVelocityChannel, 7}, {kMinLengthChannel, 8},
        };
        for (const auto& jack : kSharedCvJacks) {
            if (raw == jack.channel) {
                p.visibleJackIndex = jack.jack;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
        }
        return ModuleBase::mapInputChannel(raw);
    }

    LogicalPort mapOutputChannel(int raw) const override {
        LogicalPort p;
        if (polyParam->get()) {
            if (raw >= 0 && raw <= 7) {
                p.visibleJackIndex = 0;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = (raw == 0);
                p.polyVoiceSpan = (raw == 0) ? 8 : 1;
                return p;
            }
        } else if (raw == 0) {
            p.visibleJackIndex = 0;
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        }
        return ModuleBase::mapOutputChannel(raw);
    }

    float getMeterLevel() const override { return meterLevel.load(std::memory_order_relaxed); }
    float getEffectiveThreshold() const override { return effectiveThreshold.load(std::memory_order_relaxed); }
    bool isOverThreshold() const override { return overThreshold.load(std::memory_order_relaxed); }
    int getTriggerCount() const override { return triggerCount.load(std::memory_order_relaxed); }
    ThresholdScale getThresholdScale() const override { return ThresholdScale::Unipolar; }
    juce::String getThresholdParamID() const override { return "gateThreshold"; }
    juce::String getMeterIdleLabel() const override { return "no gate"; }

    static constexpr float getTriggerHysteresis() { return SchmittTrigger::kHysteresis; }

    // Lock-free UI playhead accessors: the stage/progress/level of the most recently
    // (re)triggered voice, refreshed once per block. Not yet consumed by any UI.
    synth::EnvelopeStage getPlayheadStage() const noexcept { return playheadStage.load(std::memory_order_relaxed); }
    float getPlayheadProgress() const noexcept { return playheadProgress.load(std::memory_order_relaxed); }
    /** Stage and progress together, with what the card needs to move its marker between blocks. */
    synth::PlayheadSnapshot getPlayheadForUI() const noexcept { return uiPlayhead_.load(); }
    float getPlayheadLevel() const noexcept { return playheadLevel.load(std::memory_order_relaxed); }

    // The tempo (BPM) resolveStageTimes last read off the playhead, refreshed every block whether
    // or not tempoSync is on; default 120 before the first processBlock. The envelope
    // card's BPM-mode graph/pickers read this rather than touching getPlayHead() themselves.
    double getLastSeenBpm() const noexcept { return lastSeenBpm.load(std::memory_order_relaxed); }

    // Lock-free UI getters: the stage time (seconds; the tempo division's seconds while tempoSync is on) or
    // sustain level the sound plays, knob plus CV, stored once per block; the knob itself before the first
    // block and while bypassed or muted.
    float getModulatedAttack() const noexcept { return publishedOr(modulatedAttack, attackParam->get()); }
    float getModulatedHold() const noexcept { return publishedOr(modulatedHold, holdParam->get()); }
    float getModulatedDecay() const noexcept { return publishedOr(modulatedDecay, decayParam->get()); }
    float getModulatedRelease() const noexcept { return publishedOr(modulatedRelease, releaseParam->get()); }
    float getModulatedSustain() const noexcept { return publishedOr(modulatedSustainLevel, sustainParam->get()); }

    /** Any thread: the last block this module rendered was its idle fast path (every voice at rest, output +0), so
        with no MIDI and no gate the next block outputs +0 too. False before the first block. */
    bool restedLastBlock() const noexcept { return restedLastBlock_.load(std::memory_order_relaxed); }

private:
    // Everything a render loop reads that is fixed for the block.
    struct RenderSettings {
        float baseThreshold;
        const float* thresholdCV;
        float attack, hold, decay, release;
        float attackCurve, decayCurve, releaseCurve;
        std::int64_t minLength; // samples
    };

    // What a render loop reports back for the meters.
    struct RenderResult {
        float meterPeak = 0.0f;
        float lastThreshold = 0.0f;
        int fired = 0;
    };

    RenderResult renderMono(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages,
                            const RenderSettings& settings) {
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        RenderResult result;
        result.lastThreshold = settings.baseThreshold;
        const float* gateIn = buffer.getReadPointer(0);
        float* envOut = buffer.getWritePointer(0);

        for (int smp = 0; smp < numSamples; ++smp) {
            const float velocityAmount = smoothedVelocity.getNextValue();
            bool midiNoteOnThisSample = false;
            for (const auto metadata : midiMessages) {
                if (metadata.samplePosition != smp)
                    continue;
                const auto message = metadata.getMessage();
                if (message.isNoteOn()) {
                    const auto note = static_cast<size_t>(message.getNoteNumber());
                    // Legato: a note-on while another note is still held keeps the envelope running.
                    const bool overlapping = heldNotes.any() && !(heldNotes.count() == 1 && heldNotes.test(note));
                    heldNotes.set(note);
                    midiNoteOnThisSample = true;
                    if (legatoParam->get() && overlapping)
                        continue;
                    // The note-on EVENT drives the retrigger, not an edge in a held/not-held
                    // flag -- a note-off + note-on landing on the same sample (a gapless
                    // mono legato transition) nets out to "still held" on the flag, but must
                    // still re-articulate.
                    armVelocity(0, message.getFloatVelocity(), velocityAmount);
                    startNote(0, settings);
                    ++result.fired;
                } else if (message.isNoteOff()) {
                    heldNotes.reset(static_cast<size_t>(message.getNoteNumber()));
                } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
                    heldNotes.reset();
                    minLength_[0].cut();
                }
            }

            const float gateSample = gateIn[smp];
            if (std::abs(gateSample) > std::abs(result.meterPeak))
                result.meterPeak = gateSample;

            float threshold = settings.baseThreshold;
            if (settings.thresholdCV != nullptr)
                threshold = juce::jlimit(0.0f, 1.0f, threshold + settings.thresholdCV[smp]);
            threshold = std::max(threshold, kMinGateThreshold);
            result.lastThreshold = threshold;

            gateTriggers[0].process(gateSample, threshold);
            // Release only once every held note is gone AND the Gate CV is low -- the OR
            // with the Schmitt trigger's own held state is unchanged from before.
            const bool active = heldNotes.any() || gateTriggers[0].high;
            if (active && !previousActive[0] && !midiNoteOnThisSample) {
                armVelocity(0, gateSample, velocityAmount); // no MIDI velocity: the gate level is it
                startNote(0, settings);
                ++result.fired;
            } else if (!active && previousActive[0]) {
                minLength_[0].keyUp();
            } else if (!active && midiNoteOnThisSample && settings.minLength > 0) {
                minLength_[0].keyUp(); // pressed and let go on one sample: still a note of the minimum length
            }
            previousActive[0] = active;
            releaseIfDue(0);

            envOut[smp] = envelopes[0].getNextSample(makeParameters(settings, smoothedSustain.getNextValue())) *
                          velocityScaleFor(0, velocityAmount);
        }

        for (const auto metadata : midiMessages) {
            if (metadata.samplePosition < numSamples)
                continue;
            const auto message = metadata.getMessage();
            if (message.isNoteOn())
                heldNotes.set(static_cast<size_t>(message.getNoteNumber()));
            else if (message.isNoteOff())
                heldNotes.reset(static_cast<size_t>(message.getNoteNumber()));
            else if (message.isAllNotesOff() || message.isAllSoundOff()) {
                heldNotes.reset();
                minLength_[0].cut();
            }
        }

        for (int ch = 1; ch < numChannels; ++ch)
            buffer.clear(ch, 0, numSamples);

        if (auto* vb = getVisualBuffer())
            vb->pushBlock(envOut, numSamples);
        return result;
    }

    RenderResult renderPoly(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages,
                            const RenderSettings& settings) {
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        RenderResult result;
        result.lastThreshold = settings.baseThreshold;
        float* voiceData[MAX_VOICES] = {};
        const int voices = std::min(MAX_VOICES, numChannels);
        for (int v = 0; v < voices; ++v)
            voiceData[v] = buffer.getWritePointer(v);

        for (int smp = 0; smp < numSamples; ++smp) {
            // Poly takes its notes from the gates; only an all-notes-off is read from MIDI, to end minimum lengths.
            if (hasAllNotesOffAt(midiMessages, smp))
                for (auto& minimum : minLength_)
                    minimum.cut();
            float threshold = settings.baseThreshold;
            if (settings.thresholdCV != nullptr)
                threshold = juce::jlimit(0.0f, 1.0f, threshold + settings.thresholdCV[smp]);
            threshold = std::max(threshold, kMinGateThreshold);
            result.lastThreshold = threshold;

            const float velocityAmount = smoothedVelocity.getNextValue();
            const synth::EnvelopeParameters ep = makeParameters(settings, smoothedSustain.getNextValue());

            for (int v = 0; v < voices; ++v) {
                const float gateSample = voiceData[v][smp];
                if (v == 0 && std::abs(gateSample) > std::abs(result.meterPeak))
                    result.meterPeak = gateSample;

                const auto edge = gateTriggers[v].process(gateSample, threshold);
                if (edge == SchmittTrigger::Edge::Rising) {
                    armVelocity(v, gateSample, velocityAmount);
                    riseSamplesLeft[v] = riseWindowSamples;
                    startNote(v, settings);
                    if (v == 0)
                        ++result.fired;
                } else if (edge == SchmittTrigger::Edge::Falling) {
                    minLength_[v].keyUp();
                    riseSamplesLeft[v] = 0;
                } else if (riseSamplesLeft[v] > 0) {
                    trackGateRise(v, gateSample, velocityAmount);
                }
                releaseIfDue(v);
                voiceData[v][smp] = envelopes[v].getNextSample(ep) * velocityScaleFor(v, velocityAmount);
            }
        }

        for (int ch = voices; ch < numChannels; ++ch)
            buffer.clear(ch, 0, numSamples);

        if (auto* vb = getVisualBuffer())
            vb->pushBlock(buffer.getReadPointer(0), numSamples);
        return result;
    }

    void startNote(int voice, const RenderSettings& settings) noexcept {
        envelopes[voice].noteOn();
        minLength_[voice].trigger(settings.minLength);
        lastTriggeredVoice = voice;
    }

    // The one place a note's release happens: once its key or gate is up and its minimum length has passed.
    void releaseIfDue(int voice) noexcept {
        if (minLength_[voice].advance())
            envelopes[voice].noteOff();
    }

    static bool hasAllNotesOffAt(const juce::MidiBuffer& midiMessages, int sample) noexcept {
        for (const auto metadata : midiMessages) {
            if (metadata.samplePosition != sample)
                continue;
            const auto message = metadata.getMessage();
            if (message.isAllNotesOff() || message.isAllSoundOff())
                return true;
        }
        return false;
    }

    // Read once per block; the value a note latches when it starts.
    std::int64_t minLengthSamples(const juce::AudioBuffer<float>& buffer) const {
        const float seconds =
            modulateNormalised(*minLengthParam, minLengthParam->get(), blockCV(buffer, kMinLengthChannel));
        return std::llround((double)seconds * preparedSampleRate_);
    }

    // A stop ends every minimum length at once. Only the playing-to-stopped edge: with the transport at rest, live
    // notes keep their minimum.
    void followTransport(bool playing) noexcept {
        if (wasPlaying_ && !playing)
            for (auto& minimum : minLength_)
                minimum.cut();
        wasPlaying_ = playing;
    }

    struct StageTimes {
        float attack, hold, decay, release;
    };

    // Per-block stage times: the ms knobs (plus their CV), or the tempo-synced divisions.
    StageTimes resolveStageTimes(const juce::AudioBuffer<float>& buffer) {
        // Tempo sync: recomputed once per block, same cadence LFOModule uses for its
        // own sync mode -- a live tempo change is picked up within one block, and because
        // EnvelopeGenerator turns a stage-time change mid-ramp into a slope change (never a
        // level jump), flipping tempoSync itself mid-note is exactly as click-free as automating
        // one of the ms params already was.
        float attack = *attackParam;
        float hold = *holdParam;
        float decay = *decayParam;
        float release = *releaseParam;
        double bpm = 120.0;
        bool playing = false;
        if (auto* ph = getPlayHead()) {
            if (auto pos = ph->getPosition()) {
                if (pos->getBpm().hasValue())
                    bpm = *pos->getBpm();
                playing = pos->getIsPlaying();
            }
        }
        followTransport(playing);
        // Published for the UI (the BPM-mode graph/pickers): read via getLastSeenBpm(), never
        // getPlayHead() directly -- TransportService's block-only lifetime (Source/CLAUDE.md) makes
        // it unsafe to hold or call from the message thread.
        lastSeenBpm.store(bpm, std::memory_order_relaxed);
        if (*tempoSyncParam) {
            attack = synth::envelopeNoteDivisionSeconds(attackDivParam->getIndex(), bpm);
            hold = synth::envelopeNoteDivisionSeconds(holdDivParam->getIndex(), bpm);
            decay = synth::envelopeNoteDivisionSeconds(decayDivParam->getIndex(), bpm);
            release = synth::envelopeNoteDivisionSeconds(releaseDivParam->getIndex(), bpm);
        } else {
            // Attack/Hold/Decay/Release CV: IGNORED while tempo-synced. A synced stage's
            // effective time already comes from its *Div param and the live tempo above -- a CV
            // jack expressed in seconds has no meaning overlaid on a beat-locked division, so the
            // jack stays visibly patchable but is a no-op until the module goes back to MS mode.
            attack = modulateNormalised(*attackParam, attack, blockCV(buffer, kAttackChannel));
            hold = modulateNormalised(*holdParam, hold, blockCV(buffer, kHoldChannel));
            decay = modulateNormalised(*decayParam, decay, blockCV(buffer, kDecayChannel));
            release = modulateNormalised(*releaseParam, release, blockCV(buffer, kReleaseChannel));
        }
        modulatedAttack.store(attack, std::memory_order_relaxed);
        modulatedHold.store(hold, std::memory_order_relaxed);
        modulatedDecay.store(decay, std::memory_order_relaxed);
        modulatedRelease.store(release, std::memory_order_relaxed);
        return {attack, hold, decay, release};
    }

    // The bypassed and muted output: silence, resting meters and a flat visual trace, with no stage values published.
    void renderSilence(juce::AudioBuffer<float>& buffer) {
        buffer.clear();
        resetMeters();
        clearModulatedStages();
        for (auto& minimum : minLength_)
            minimum.cut(); // nothing plays, so nothing is owed any length; a waiting release lands on return
        if (auto* vb = getVisualBuffer())
            vb->pushConstant(0.0f, buffer.getNumSamples());
    }

    // Returns the published stage values to "not yet rendered", so the getters fall back to the knobs.
    void clearModulatedStages() noexcept {
        modulatedAttack.store(kNoModulated, std::memory_order_relaxed);
        modulatedHold.store(kNoModulated, std::memory_order_relaxed);
        modulatedDecay.store(kNoModulated, std::memory_order_relaxed);
        modulatedRelease.store(kNoModulated, std::memory_order_relaxed);
        modulatedSustainLevel.store(kNoModulated, std::memory_order_relaxed);
    }

    /** Records the velocity (0..1) a voice was triggered with. A voice whose envelope is idle takes
        its new scale at once -- nothing is sounding to click -- so a soft note after a loud one
        does not start with the loud note's scale. */
    void armVelocity(int voice, float velocity, float amount) noexcept {
        voiceVelocity[voice] = juce::jlimit(0.0f, 1.0f, velocity);
        riseSnapsScale[voice] = envelopes[voice].getLevel() <= 1.0e-4f;
        if (riseSnapsScale[voice])
            velocityScale[voice] = 1.0f - amount + amount * voiceVelocity[voice];
    }

    /** A gate that ramps up (Poly MIDI's rises over 5 ms) is only part-way to its height where it crosses the
        Threshold, so for a short window after the crossing the velocity follows the highest level the gate
        reaches. A voice that started from silence takes the new scale at once, as armVelocity does. */
    void trackGateRise(int voice, float gateSample, float amount) noexcept {
        --riseSamplesLeft[voice];
        voiceVelocity[voice] = juce::jmax(voiceVelocity[voice], juce::jlimit(0.0f, 1.0f, gateSample));
        if (riseSnapsScale[voice])
            velocityScale[voice] = 1.0f - amount + amount * voiceVelocity[voice];
    }

    /** Output scale (1 - v + v * velocity) for a voice, slewed so a retrigger never steps it. At
        a Velocity of 0 the target is exactly 1 and the scale never leaves it. */
    float velocityScaleFor(int voice, float amount) noexcept {
        const float target = 1.0f - amount + amount * voiceVelocity[voice];
        float& scale = velocityScale[voice];
        scale += juce::jlimit(-velocitySlewStep, velocitySlewStep, target - scale);
        return scale;
    }

    static constexpr int MAX_VOICES = 8;
    static constexpr int kThresholdChannel = 8;
    // Stage-time/level CV jacks, appended after Threshold -- never inserted, so a saved
    // patch that modulates Threshold on ch8 keeps doing so once these arrive on ch9-13. See
    // docs/modules/modulation.md#every-continuous-parameter-is-a-target.
    static constexpr int kAttackChannel = 9;
    static constexpr int kHoldChannel = 10;
    static constexpr int kDecayChannel = 11;
    static constexpr int kSustainChannel = 12;
    static constexpr int kReleaseChannel = 13;
    static constexpr int kVelocityChannel = 14;
    static constexpr int kMinLengthChannel = 15;

    // Readout formatting for attack/hold/decay/release: below 1 s in milliseconds, at or above
    // 1 s in seconds. Decimal count shrinks as the magnitude grows so "0.10 ms" and "4999 ms"
    // both fit the knob's compact text box. valueFromString accepts an explicit "ms"/"s" suffix
    // (case-insensitive); a bare number is read as seconds, matching the parameter's own unit.
    static juce::AudioParameterFloatAttributes adsrTimeAttributes() {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                if (v < 1.0f) {
                    const float ms = v * 1000.0f;
                    const int decimals = ms < 10.0f ? 2 : (ms < 100.0f ? 1 : 0);
                    return juce::String(ms, decimals) + " ms";
                }
                return juce::String(v, 2) + " s";
            })
            .withValueFromStringFunction([](const juce::String& text) -> float {
                juce::String t = text.trim();
                if (t.endsWithIgnoreCase("ms"))
                    return juce::jmax(0.0f, t.dropLastCharacters(2).trim().getFloatValue() / 1000.0f);
                if (t.endsWithIgnoreCase("s"))
                    return juce::jmax(0.0f, t.dropLastCharacters(1).trim().getFloatValue());
                return juce::jmax(0.0f, t.getFloatValue());
            });
    }

    // Sustain is a LEVEL (0..1), read out as dB with 0.0 dB at unity and "-inf dB" at exactly
    // zero -- the parameter itself stays linear (see the constructor comment above).
    static juce::AudioParameterFloatAttributes adsrSustainAttributes() {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                if (v <= 0.0f)
                    return juce::String("-inf dB");
                return juce::String(20.0f * std::log10(v), 1) + " dB";
            })
            .withValueFromStringFunction([](const juce::String& text) -> float {
                juce::String t = text.trim();
                if (t.endsWithIgnoreCase("dB"))
                    t = t.dropLastCharacters(2).trim();
                if (t.equalsIgnoreCase("-inf") || t.equalsIgnoreCase("-infinity"))
                    return 0.0f;
                const float db = t.getFloatValue();
                return juce::jlimit(0.0f, 1.0f, std::pow(10.0f, db / 20.0f));
            });
    }

    // The three bend amounts (-1..1): not shown as their own knob (moved them onto the
    // envelope graph's bend handles), but a host's generic automation UI still reads this.
    static juce::AudioParameterFloatAttributes adsrCurveAttributes() { return synth::fractionPercentAttributes(); }

    static synth::EnvelopeParameters makeParameters(const RenderSettings& settings, float sustain) {
        synth::EnvelopeParameters ep;
        ep.attack = settings.attack;
        ep.hold = settings.hold;
        ep.decay = settings.decay;
        ep.sustain = sustain;
        ep.release = settings.release;
        ep.attackCurve = settings.attackCurve;
        ep.decayCurve = settings.decayCurve;
        ep.releaseCurve = settings.releaseCurve;
        return ep;
    }

    /** Renders a block whose every rendered voice is idle and whose gate is silent without running the per-sample
        loop; false (nothing touched) when any condition for a bit-identical result fails. */
    bool renderIdleBlock(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages, bool poly,
                         float baseThreshold, const float* thresholdCV) {
        // Every condition below makes the slow loop a no-op: no events (empty MIDI, no held note), nothing for a
        // Schmitt trigger to do (a zero gate cannot rise, and a low trigger cannot fall), no smoother stepping, and
        // an idle envelope returns +0 and changes nothing. The output is then +0 times a finite, non-negative scale
        // that velocityScaleFor would leave exactly where it is, i.e. +0.
        if (!midiMessages.isEmpty() || smoothedSustain.isSmoothing() || smoothedVelocity.isSmoothing())
            return false;
        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();
        const int voices = poly ? std::min(MAX_VOICES, numChannels) : 1;
        if (!poly && (heldNotes.any() || previousActive[0]))
            return false;
        const float amount = smoothedVelocity.getTargetValue();
        for (int v = 0; v < voices; ++v) {
            const auto& env = envelopes[v];
            const float level = env.getLevel();
            if (gateTriggers[v].high || riseSamplesLeft[v] != 0 || minLength_[v].isPending() ||
                env.getStage() != synth::EnvelopeStage::Idle || !(level == 0.0f) || std::signbit(level))
                return false;
            const float scale = velocityScale[v];
            const float target = 1.0f - amount + amount * voiceVelocity[v];
            const float next = scale + juce::jlimit(-velocitySlewStep, velocitySlewStep, target - scale);
            if (!(scale >= 0.0f && scale <= std::numeric_limits<float>::max()) ||
                std::memcmp(&next, &scale, sizeof(float)) != 0)
                return false;
            const float* gate = buffer.getReadPointer(v);
            for (int smp = 0; smp < numSamples; ++smp)
                if (gate[smp] != 0.0f)
                    return false;
        }

        float lastThreshold = baseThreshold;
        if (thresholdCV != nullptr)
            lastThreshold = juce::jlimit(0.0f, 1.0f, lastThreshold + thresholdCV[numSamples - 1]);
        lastThreshold = std::max(lastThreshold, kMinGateThreshold);

        buffer.clear();
        if (auto* vb = getVisualBuffer())
            vb->pushBlock(buffer.getReadPointer(0), numSamples);
        meterLevel.store(0.0f, std::memory_order_relaxed);
        effectiveThreshold.store(lastThreshold, std::memory_order_relaxed);
        overThreshold.store(false, std::memory_order_relaxed);
        publishPlayhead(numSamples);
        restedLastBlock_.store(true, std::memory_order_relaxed);
        return true;
    }

    /** Writes the playhead atomics from the most recently triggered voice. */
    void publishPlayhead(int numSamples) {
        const int voice = juce::jlimit(0, MAX_VOICES - 1, lastTriggeredVoice);
        playheadStage.store(envelopes[voice].getStage(), std::memory_order_relaxed);
        playheadProgress.store(envelopes[voice].getProgress(), std::memory_order_relaxed);
        playheadLevel.store(envelopes[voice].getLevel(), std::memory_order_relaxed);
        publishPlayheadSnapshot(voice, numSamples);
    }

    // The same stage and progress in one word, with how fast the stage is moving (from the block just rendered) and a
    // count of the jumps (another voice, another stage, a retrigger) so the card never glides across one.
    void publishPlayheadSnapshot(int voice, int numSamples) {
        const auto stage = envelopes[voice].getStage();
        const float progress = envelopes[voice].getProgress();
        const bool jumped = voice != publishedVoice_ || stage != publishedStage_ || progress < publishedProgress_;
        const float rate = jumped || numSamples <= 0
                               ? 0.0f
                               : (progress - publishedProgress_) * (float)(preparedSampleRate_ / numSamples);
        if (jumped)
            ++restartCount_;
        publishedVoice_ = voice;
        publishedStage_ = stage;
        publishedProgress_ = progress;
        uiPlayhead_.store({progress, rate, ++publishCount_, restartCount_, (std::uint8_t)stage});
    }

    void resetMeters() {
        meterLevel.store(0.0f, std::memory_order_relaxed);
        overThreshold.store(false, std::memory_order_relaxed);
    }

    synth::EnvelopeGenerator envelopes[MAX_VOICES];
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedSustain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedVelocity; // amount, 0..1
    std::array<float, MAX_VOICES> voiceVelocity{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, MAX_VOICES> velocityScale{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float velocitySlewStep = 0.01f;
    int riseWindowSamples = 441;
    std::array<int, MAX_VOICES> riseSamplesLeft{};
    std::array<bool, MAX_VOICES> riseSnapsScale{};
    // A gate that rests at 0 can only fall below a threshold above 0 (see SchmittTrigger::rearmLevel).
    static constexpr float kMinGateThreshold = 1.0e-4f;
    static constexpr float kDefaultGateThreshold = 0.1f;
    SchmittTrigger gateTriggers[MAX_VOICES];
    bool previousActive[MAX_VOICES] = {};
    juce::AudioParameterBool* legatoParam = nullptr;
    juce::AudioParameterFloat* minLengthParam = nullptr;
    std::array<synth::MinimumLength, MAX_VOICES> minLength_{};
    bool wasPlaying_ = false;   // audio thread only
    std::bitset<128> heldNotes; // keyed by MIDI note number only, channel-agnostic
    int lastTriggeredVoice = 0;
    juce::AudioParameterBool* polyParam = nullptr;

    juce::AudioParameterFloat* attackParam = nullptr;
    juce::AudioParameterFloat* decayParam = nullptr;
    juce::AudioParameterFloat* sustainParam = nullptr;
    juce::AudioParameterFloat* releaseParam = nullptr;
    juce::AudioParameterFloat* holdParam = nullptr;
    juce::AudioParameterFloat* attackCurveParam = nullptr;
    juce::AudioParameterFloat* decayCurveParam = nullptr;
    juce::AudioParameterFloat* releaseCurveParam = nullptr;
    juce::AudioParameterFloat* thresholdParam = nullptr;
    juce::AudioParameterFloat* velocityParam = nullptr;
    juce::AudioParameterBool* tempoSyncParam = nullptr;
    juce::AudioParameterChoice* attackDivParam = nullptr;
    juce::AudioParameterChoice* holdDivParam = nullptr;
    juce::AudioParameterChoice* decayDivParam = nullptr;
    juce::AudioParameterChoice* releaseDivParam = nullptr;

    std::atomic<float> meterLevel{0.0f};
    std::atomic<float> effectiveThreshold{kDefaultGateThreshold};
    std::atomic<bool> overThreshold{false};
    std::atomic<int> triggerCount{0};
    std::atomic<synth::EnvelopeStage> playheadStage{synth::EnvelopeStage::Idle};
    std::atomic<float> playheadProgress{0.0f};
    synth::AtomicPlayhead uiPlayhead_;
    double preparedSampleRate_ = 44100.0;
    int publishedVoice_ = 0; // these five: audio thread only
    synth::EnvelopeStage publishedStage_ = synth::EnvelopeStage::Idle;
    float publishedProgress_ = 0.0f;
    std::uint8_t publishCount_ = 0;
    std::uint8_t restartCount_ = 0;
    std::atomic<float> playheadLevel{0.0f};
    std::atomic<double> lastSeenBpm{120.0};
    static constexpr float kNoModulated = -1.0f;
    std::atomic<float> modulatedAttack{kNoModulated};
    std::atomic<float> modulatedHold{kNoModulated};
    std::atomic<float> modulatedDecay{kNoModulated};
    std::atomic<float> modulatedRelease{kNoModulated};
    std::atomic<float> modulatedSustainLevel{kNoModulated};
    static float publishedOr(const std::atomic<float>& published, float knob) noexcept {
        const float v = published.load(std::memory_order_relaxed);
        return v >= 0.0f ? v : knob;
    }
    std::atomic<bool> restedLastBlock_{false};
};
