#pragma once

#include "../ModuleBase.h"
#include "Modules/ParameterText.h"
#include <algorithm>
#include <cmath>

// Standard noise gate — Threshold/Attack/Hold/Release/Range, stereo-linked, with a Key (sidechain)
// input the detector listens to while a cable reaches it. See docs/modules/fx-modules.md#gate-module
// for the full spec (hysteresis rationale, why the detector is linked, the key input).
class GateModule : public ModuleBase {
public:
    // The gate opens once the linked envelope reaches Threshold and closes only once it falls
    // this many dB BELOW Threshold — a Schmitt trigger, so a signal hovering right at Threshold
    // does not chatter the gate open/closed every few samples. A few dB is standard practice for
    // hardware/software noise gates; kept as a named constant rather than a user parameter (v1
    // scope, documented in docs/modules/fx-modules.md#gate-module).
    static constexpr float kGateHysteresisDb = 3.0f;
    static constexpr int kNumCvInputs = 5;
    static constexpr int kLevelCvChannel = sidechainKeyBase(kNumCvInputs) + 2; // above the key pair, so nothing moves
    static constexpr int kMixCvChannel = kLevelCvChannel + 1;
    static constexpr int kPanCvChannel = kMixCvChannel + 1;
    static constexpr int kKeyBase = sidechainKeyBase(kNumCvInputs); // Key L = 7, Key R = 8

    GateModule()
        : ModuleBase("Gate", 12, 2, synth::WithSnapshots{}) { // 2 audio + 5 CV (Threshold, Attack, Hold, Release,
                                                              // Range) + Key L/R + Level, Mix, Pan
        addParameter(thresholdParam = new juce::AudioParameterFloat("threshold", "Threshold",
                                                                    juce::NormalisableRange<float>(-80.0f, 0.0f),
                                                                    -40.0f, synth::decibelsAttributes()));
        addParameter(attackParam =
                         new juce::AudioParameterFloat("attack", "Attack", juce::NormalisableRange<float>(0.1f, 200.0f),
                                                       2.0f, synth::millisecondsAttributes()));
        addParameter(holdParam =
                         new juce::AudioParameterFloat("hold", "Hold", juce::NormalisableRange<float>(0.0f, 500.0f),
                                                       10.0f, synth::millisecondsAttributes()));
        addParameter(releaseParam = new juce::AudioParameterFloat("release", "Release",
                                                                  juce::NormalisableRange<float>(5.0f, 2000.0f), 150.0f,
                                                                  synth::millisecondsAttributes()));
        // The gain applied when fully closed (the floor). -80 dB default is near-silent without
        // being a hard mute, so a gate left at default still reports honestly if something did
        // leak through underneath it. -20 dB, for example, leaves 0.1 linear amplitude through —
        // deliberately not silence; see GateModuleTest.RangeFloorIsNotSilence.
        addParameter(rangeParam =
                         new juce::AudioParameterFloat("range", "Range", juce::NormalisableRange<float>(-80.0f, 0.0f),
                                                       -80.0f, synth::decibelsAttributes(0)));
        // Every audio-output module needs a level control (docs/modules/fx-modules.md#output-level-shared-stage);
        // Range is the closed-state floor, not a general trim, so it cannot double as this the
        // way Compressor's makeupGain / Limiter's inputGain do — adopt the shared stage instead.
        addOutputLevelParameter(1.0f, kLevelCvChannel);
        addMuteParameter();
        addMixParameter(kMixCvChannel); // shared output stage: added after Mute so no existing index moves
        addPanParameter(kPanCvChannel);
        addSnapshotParameters();
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        juce::ignoreUnused(samplesPerBlock);
        sampleRate_ = sampleRate;

        smoothedThreshold.reset(sampleRate, 0.01);
        smoothedRange.reset(sampleRate, 0.01);
        smoothedThreshold.setCurrentAndTargetValue(*thresholdParam);
        smoothedRange.setCurrentAndTargetValue(*rangeParam);

        // Snap to the closed steady state — a fresh gate that has seen no signal yet is closed,
        // not open, and starting exactly at the Range floor keeps a static render deterministic.
        detectorOpen = false;
        holdCounter = 0;
        currentGainLin = juce::Decibels::decibelsToGain(smoothedRange.getCurrentValue());

        prepareOutputLevel(sampleRate);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Borrow Left into Right's raw channel, sample-exact, while Dual I/O is
        // split and only Left is patched. Must run before the bypass/mute branches below so
        // both see a filled Right leg exactly as if the user had cabled it.
        applyLeftRightNormalling(buffer);

        if (isBypassed()) {
            // Dry audio passes through untouched.
            return;
        }
        if (isMuted()) {
            clearOutputs(buffer);
            return;
        }

        juce::ignoreUnused(midiMessages);

        const int numSamples = buffer.getNumSamples();
        if (numSamples == 0 || buffer.getNumChannels() < 2)
            return;

        smoothedThreshold.setTargetValue(*thresholdParam);
        smoothedRange.setTargetValue(*rangeParam);

        // CV (ch2-6) follows the normalised convention (docs/modules/modulation.md#cv-in-normalised-units),
        // read once per block: every value below is already a per-block quantity (the smoothed
        // levels advance a block at a time; the time constants are sampled once per block).
        const float thresholdDb =
            modulateNormalised(*thresholdParam, smoothedThreshold.getCurrentValue(), blockCV(buffer, 2));
        const float attackMs = modulateNormalised(*attackParam, *attackParam, blockCV(buffer, 3));
        const float holdMs = modulateNormalised(*holdParam, *holdParam, blockCV(buffer, 4));
        const float releaseMs = modulateNormalised(*releaseParam, *releaseParam, blockCV(buffer, 5));
        const float rangeDb = modulateNormalised(*rangeParam, smoothedRange.getCurrentValue(), blockCV(buffer, 6));

        // Threshold and Range are levels that feed the gain computer directly (opening/closing
        // decision, closed-state floor), so — like Compressor's Threshold/Ratio — they are
        // smoothed a block at a time. Attack/Hold/Release are deliberately NOT smoothed: Attack
        // and Release are detector/ramp time constants (stepping one changes how fast the gate
        // moves, never the currently-applied gain — same reasoning as Compressor's own
        // Attack/Release), and Hold is consulted only at the discrete "signal just dropped below
        // the close level" event, the same category as a sequencer's gate length.
        const float openThreshLin = juce::Decibels::decibelsToGain(thresholdDb);
        const float closeThreshLin = juce::Decibels::decibelsToGain(thresholdDb - kGateHysteresisDb);
        const float rangeGainLin = juce::Decibels::decibelsToGain(rangeDb);

        const int attackSamples = juce::jmax(1, (int)(attackMs * 0.001 * sampleRate_));
        const int releaseSamples = juce::jmax(1, (int)(releaseMs * 0.001 * sampleRate_));
        const int holdSamples = juce::jmax(0, (int)(holdMs * 0.001 * sampleRate_));

        // Attack/Release ramp linearly across the full open<->closed span, so "Attack" always
        // means "time to fully open from fully closed" regardless of where Range currently sits.
        const float span = 1.0f - rangeGainLin;
        const float attackStep = span / (float)attackSamples;
        const float releaseStep = span / (float)releaseSamples;

        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);

        // Keyed only while a cable reaches a Key jack (published from the message thread, never
        // inferred from level) and the buffer carries the key channels; else it hears its own audio.
        const bool keyed = isSidechainConnected() && buffer.getNumChannels() >= kKeyBase + 2;
        const float* detectL = keyed ? buffer.getReadPointer(kKeyBase) : left;
        const float* detectR = keyed ? buffer.getReadPointer(kKeyBase + 1) : right;

        for (int i = 0; i < numSamples; ++i) {
            // Stereo-linked detector: ONE gain computer driven by max(|L|,|R|) of the audio or the
            // key, so the stereo image never shifts (docs/modules/fx-modules.md#gate-module).
            const float envelope = std::max(std::abs(detectL[i]), std::abs(detectR[i]));

            if (!detectorOpen) {
                if (envelope >= openThreshLin) {
                    detectorOpen = true;
                    holdCounter = holdSamples;
                }
            } else if (envelope < closeThreshLin) {
                // Below the close level: keep counting down the hold window before releasing.
                if (holdCounter > 0)
                    --holdCounter;
                else
                    detectorOpen = false;
            } else {
                // Still at or above the close level (even if below Threshold — that's the
                // hysteresis gap): the gate stays open and the hold window resets, so Hold always
                // measures from the moment the signal actually drops below Threshold - hysteresis.
                holdCounter = holdSamples;
            }

            const float target = detectorOpen ? 1.0f : rangeGainLin;
            if (currentGainLin < target)
                currentGainLin = std::min(target, currentGainLin + attackStep);
            else if (currentGainLin > target)
                currentGainLin = std::max(target, currentGainLin - releaseStep);

            left[i] *= currentGainLin;
            right[i] *= currentGainLin;
        }

        smoothedThreshold.skip(numSamples);
        smoothedRange.skip(numSamples);

        applyOutputLevel(buffer, 2);
    }

    juce::String getInputPortLabel(int i) const override {
        if (const auto snap = snapInputLabel(i, stereoKeyVisibleInputCount(kNumCvInputs) + 3))
            return *snap;
        const juce::String cv[] = {"Threshold", "Attack", "Hold", "Release", "Range"};
        const juce::String appended[] = {"Level", "Mix", "Pan"};
        const int extra = i - stereoKeyVisibleInputCount(kNumCvInputs);
        if (extra >= 0 && extra < 3)
            return appended[extra];
        return stereoKeyInputLabel(i, kNumCvInputs, cv);
    }
    juce::String getOutputPortLabel(int i) const override { return stereoOutputLabel(i); }
    int getVisibleInputPortCount() const override {
        return stereoKeyVisibleInputCount(kNumCvInputs) + 3 + snapJackCount();
    }
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    LogicalPort mapInputChannel(int raw) const override {
        if (const auto snap = snapInputPort(raw, stereoKeyVisibleInputCount(kNumCvInputs) + 3))
            return *snap;
        if (raw < kLevelCvChannel)
            return mapStereoKeyInput(raw, kNumCvInputs);
        LogicalPort p;
        p.visibleJackIndex = stereoKeyVisibleInputCount(kNumCvInputs) + raw - kLevelCvChannel;
        p.role = PortRole::ModCV;
        p.isPolyGroupHead = true;
        p.polyVoiceSpan = 1;
        return p;
    }
    // This module reads its audio input through mapStereoPairInput/mapStereoKeyInput
    // above -- a genuine stereo pair, eligible for render-time L->R normalling.
    bool hasStereoAudioInputPair() const override { return true; }
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }

    // Level, Mix and Pan are appended last and reached through their knobs (paramId binds "Threshold" to the "Threshold
    // (dB)" knob, and so on). These are parameter CVs; the Key pair is not a modulation target.
    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"Threshold", 2, "threshold"},
                                {"Attack", 3, "attack"},
                                {"Hold", 4, "hold"},
                                {"Release", 5, "release"},
                                {"Range", 6, "range"},
                                {"Level", kLevelCvChannel, "outputLevel", true},
                                {"Mix", kMixCvChannel, "mix", true},
                                {"Pan", kPanCvChannel, "pan", true}});
    }
    // Pure audio FX — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::Gate; }

private:
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedThreshold;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedRange;

    juce::AudioParameterFloat* thresholdParam;
    juce::AudioParameterFloat* attackParam;
    juce::AudioParameterFloat* holdParam;
    juce::AudioParameterFloat* releaseParam;
    juce::AudioParameterFloat* rangeParam;

    double sampleRate_ = 44100.0;
    bool detectorOpen = false;
    int holdCounter = 0;
    float currentGainLin = 0.0f;
};
