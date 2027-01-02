#pragma once

#include "GateEdges.h"
#include "ModTargetList.h"
#include "ModuleBase.h"
#include "Modules/ParameterText.h"
#include "Modules/VoiceCountSource.h"
#include "Oscillator/HeldNotes.h"
#include "Oscillator/PitchGlide.h"
#include "ParameterText.h"
#include "RestartFade.h"
#include "RestartGhosts.h"
#include "UnisonMix.h"
#include "UnisonVoicing.h"
#include <array>
#include <cmath>
#include <limits>
#include <memory>

namespace synth {
struct OscillatorSleepCone;
}

class OscillatorModule
    : public ModuleBase
    , public synth::VoiceCountSource {
public:
    // -------------------------------------------------------------------------
    // Channel map
    //
    // Inputs (28): mono mode puts jack j on raw ch j for j 0-6 (Pitch, Waveform, Octave, Coarse,
    // Fine, Level, Pan); poly mode fans Pitch across ch0-7 and puts the shared mod-CV block at
    // kPolyModCVBase, so jack j (1 <= j <= 6) lands on kPolyModCVBase + j - 1. Pan took the
    // channels that were already declared and unused — ch6 in mono, ch13 in poly — so every
    // older CV routing keeps its raw channel.
    //
    // Unison, Detune, Pulse Width, Glide, Blend and Width are appended AFTER the poly shared-CV block, at the
    // SAME raw channel in both voice modes (ch14-19) — they are global params, not per-voice, so
    // there is no separate poly variant to place. ch14-19 alias the Audio R output block's first
    // channels (kRightBase..kRightBase+5): exactly the same shared-channel pattern ch0 already
    // uses for Pitch CV in vs. Audio L out, so it is safe on the same condition — the CV must be
    // cached before this module writes any output to that channel (see readGlobalParamCV).
    //
    // Gate is appended last, at the SAME raw channel in both voice modes: mono reads one channel at
    // kGateBase, poly an eight-wide fan at kGateBase..kGateBase+7, one per voice. A rising edge restarts
    // that voice's phase at Phase/Rand on its own sample, so a held pitch CV (what Poly MIDI leaves after a
    // note-off) still restarts on the next note. The fan's first two channels alias Audio R's last two
    // (voices 6 and 7), so it is scanned before any write, like ch14-19.
    //
    // Outputs: Audio L on the voice block (ch0, or ch0-7 in poly) and Audio R on a dedicated
    // block at kRightBase. R deliberately does NOT live on ch1: that is the Waveform CV input,
    // and relabelling it would break both the CV routing and every saved patch using it.
    // -------------------------------------------------------------------------
    static constexpr int kNumVoices = 8;
    static constexpr int kJackPan = 6; // last of the original jacks
    static constexpr int kJackUnison = 7;
    static constexpr int kJackDetune = 8;
    static constexpr int kJackPulseWidth = 9;
    static constexpr int kJackGlide = 10;
    static constexpr int kJackBlend = 11;
    static constexpr int kJackWidth = 12;
    static constexpr int kJackGate = 13;
    static constexpr int kJackFixedRate = 14;
    static constexpr int kNumJacks = kJackFixedRate + 1;               // Pitch..Gate, then Fixed rate
    static constexpr int kPolyModCVBase = kNumVoices;                  // poly shared-CV block start
    static constexpr int kGateBase = 20;                               // mono: one channel; poly: 8-wide fan
    static constexpr int kFixedRateCVChannel = kGateBase + kNumVoices; // appended after the fan, same in both modes
    /** The knobs that take a cable and have no jack, one channel each after Fixed rate. Append only. */
    static constexpr std::array<synth::ModTargetSpec, 2> kModTargets{
        {{"phase", synth::ModRead::NoteOn}, {"randomPhase", synth::ModRead::NoteOn}}};
    static constexpr int kJackInputs = kFixedRateCVChannel + 1; // 8 pitch + 6 shared CV + 6 global CV + 8 gate + Fixed
    static constexpr int kNumInputs = kJackInputs + (int)kModTargets.size();
    static constexpr int kUnisonCVChannel = 14; // same raw channel, mono and poly
    static constexpr int kDetuneCVChannel = 15;
    static constexpr int kPulseWidthCVChannel = 16;
    static constexpr int kGlideCVChannel = 17;
    static constexpr int kBlendCVChannel = 18;
    static constexpr int kWidthCVChannel = 19;
    // Audio R's OUTPUT channel index. Deliberately a LITERAL, not derived from kNumInputs: it is a
    // different JUCE channel-index space (output channels vs. input channels), and growing
    // kNumInputs must never move it — every patch already routed FROM Audio R depends on raw
    // output channel 14 staying 14.
    static constexpr int kRightBase = 14;
    // Outputs must stay at or above every input channel (the Gate fan ends at kGateBase + 7): JUCE only
    // copies a shared input buffer for channels below the output count, and the bypass/mute clear would
    // otherwise wipe a Poly MIDI gate that also feeds the ADSR.
    static constexpr int kNumOutputs = kNumInputs; // 31
    static_assert(kNumOutputs >= kNumInputs, "outputs must cover every input channel");

    /** Raw channel carrying jack `jack`'s CV, for the current voice mode. Only valid for the
        original Pitch..Pan jacks (1 <= jack <= kJackPan) — Unison/Detune use the fixed
        kUnisonCVChannel/kDetuneCVChannel constants instead, the same in both voice modes. */
    static constexpr int modCVChannelFor(int jack, bool poly) { return poly ? (kPolyModCVBase + jack - 1) : jack; }

    OscillatorModule()
        // 29 in: 8 per-voice pitch CV (0-7) + 6 shared mod CV (8-13) + Unison/Detune/Pulse Width/Glide/
        // Blend/Width CV (14-19) + Gate (20-27) + Fixed rate CV (28).
        // 29 out: Audio L on 0-7, silent pass-throughs on 8-13, Audio R on 14-21, silent on 22-28. Declaring outputs
        // ABOVE every CV input channel below kRightBase is what makes JUCE copy shared-mod-CV input
        // buffers when they fan out to several downstream nodes, so our post-render clear cannot
        // corrupt them — see the processPolyMode clear note. ch14-19 are the one exception (they
        // alias Audio R, see the channel-map comment above): those are cached before any write,
        // exactly like ch0's Pitch-CV/Audio-L sharing. Do NOT reduce kNumOutputs below kNumInputs.
        //
        // StereoAudio::Declared: with 28 outputs the Auto shape test cannot see the stereo pair —
        // Audio R is the kRightBase block, not ch1. Ships SPLIT.
        : ModuleBase("Oscillator", kNumInputs, kNumOutputs, synth::WithSnapshots{.splitStereo = true}) {
        addParameter(waveformParam = new juce::AudioParameterChoice("waveform", "Waveform",
                                                                    {"Sine", "Square", "Saw", "Triangle"}, 0));
        addParameter(octaveParam = new juce::AudioParameterInt(juce::ParameterID("octave", 1), "Octave", -4, 4, 0,
                                                               synth::octaveStepAttributes()));
        addParameter(coarseParam = new juce::AudioParameterInt(juce::ParameterID("coarse", 1), "Coarse", -12, 12, 0,
                                                               synth::semitoneStepAttributes()));
        addParameter(fineParam =
                         new juce::AudioParameterFloat("fine", "Fine", juce::NormalisableRange<float>(-100.0f, 100.0f),
                                                       0.0f, synth::centsAttributes()));
        addParameter(levelParam =
                         new juce::AudioParameterFloat("level", "Level", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       1.0f, synth::fractionPercentAttributes()));
        addParameter(polyParam = new juce::AudioParameterBool("poly", "Poly", false));
        addParameter(unisonParam = new juce::AudioParameterInt(juce::ParameterID("unison", 1), "Unison", 1, 8, 1));
        // Detune is stored in cents; the skew only gives the small, musical amounts more knob travel.
        juce::NormalisableRange<float> detuneRange(0.0f, 100.0f);
        detuneRange.setSkewForCentre(25.0f);
        addParameter(detuneParam = new juce::AudioParameterFloat(
                         "detune", "Detune", detuneRange, synth::kDefaultUnisonDetuneCents, synth::centsAttributes()));
        addParameter(panParam = new juce::AudioParameterFloat("pan", "Pan", juce::NormalisableRange<float>(-1.0f, 1.0f),
                                                              0.0f, synth::panAttributes()));
        // Pulse Width is the Square's duty cycle in percent (50 = today's square); Glide is the
        // portamento time in ms (0 = off, today's behaviour).
        addParameter(pulseWidthParam = new juce::AudioParameterFloat("pulseWidth", "Pulse Width",
                                                                     juce::NormalisableRange<float>(5.0f, 95.0f), 50.0f,
                                                                     synth::percentAttributes()));
        addParameter(glideParam =
                         new juce::AudioParameterFloat("glide", "Glide", juce::NormalisableRange<float>(0.0f, 2000.0f),
                                                       0.0f, synth::millisecondsAttributes()));
        // Dual I/O comes from the ctor's StereoAudio::Declared above, defaulting to split: this
        // module is stereo, so showing both legs is the honest out-of-the-box state. The Preferences
        // default overrides it for newly dropped modules.
        addMuteParameter();
        // Appended after the mute parameter so no earlier parameter moves. Phase and Rand are the
        // start phase of each unison voice on a new note; Blend and Width shape the unison stack.
        addParameter(phaseParam =
                         new juce::AudioParameterFloat("phase", "Phase", juce::NormalisableRange<float>(0.0f, 360.0f),
                                                       0.0f, synth::degreesAttributes()));
        addParameter(randomPhaseParam = new juce::AudioParameterFloat(
                         "randomPhase", "Rand", juce::NormalisableRange<float>(0.0f, 100.0f),
                         synth::kDefaultUnisonRand * 100.0f, synth::percentAttributes()));
        addParameter(blendParam =
                         new juce::AudioParameterFloat("blend", "Blend", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       synth::kDefaultUnisonBlend, synth::fractionPercentAttributes()));
        addParameter(widthParam =
                         new juce::AudioParameterFloat("width", "Width", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       synth::kDefaultUnisonWidth, synth::fractionPercentAttributes()));
        // Mono voice feel. Glide Mode "Scaled" makes Glide the time per octave; Glide Curve "Exponential" is
        // fast at the start and slow at the end; Legato (mono only) glides and keeps the phase only for
        // overlapping notes.
        addParameter(glideModeParam =
                         new juce::AudioParameterChoice("glideMode", "Glide Mode", {"Always", "Scaled"}, 0));
        addParameter(glideCurveParam =
                         new juce::AudioParameterChoice("glideCurve", "Glide Curve", {"Linear", "Exponential"}, 0));
        addParameter(legatoParam = new juce::AudioParameterBool("legato", "Legato", false));
        // Rate mode: "Fixed" runs the oscillator at Fixed rate (Hz) whatever note is played, so it can serve as an
        // audio-rate modulation source.
        addParameter(rateModeParam = new juce::AudioParameterChoice("rateMode", "Rate", {"Follow notes", "Fixed"}, 0));
        juce::NormalisableRange<float> fixedRateRange(0.1f, 2000.0f);
        fixedRateRange.setSkewForCentre(20.0f);
        addParameter(fixedRateParam = new juce::AudioParameterFloat("fixedRate", "Fixed Rate", fixedRateRange, 50.0f,
                                                                    synth::frequencyAttributes()));
        addPitchKey("coarse", 12.0f); // modlaw::kSemitonesPerCv
        limitPitchKeyToNotes();
        mods_.bind(*this);
        enableVisualBuffer(true);
        addSnapshotParameters();
    }

    /** A stored Oscillator node with no Detune, Blend, Width or Rand predates the current defaults: it keeps the
        sound it had (Detune 0, Blend 100 %, Width 0, Rand 0). A model-authored node was never stored, so it keeps
        the current defaults for any of them it leaves out. */
    void applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) override {
        restorePitchKey([&](const char* key) { return storedParams.contains(key); });
        if (!trusted)
            return;
        synth::restoreLegacyUnisonDefaults([&](const char* key) { return storedParams.contains(key); }, *detuneParam,
                                           *blendParam, *widthParam, *randomPhaseParam);
    }
    /** The binary state of a module saved before these defaults has no key for them: it keeps the legacy values. */
    void setStateInformation(const void* data, int sizeInBytes) override {
        ModuleBase::setStateInformation(data, sizeInBytes);
        if (auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr && xml->hasTagName("ModuleState")) {
            const auto stored = [&](const char* key) { return xml->hasAttribute(key); };
            restorePitchKey(stored);
            synth::restoreLegacyUnisonDefaults(stored, *detuneParam, *blendParam, *widthParam, *randomPhaseParam);
        }
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        juce::ignoreUnused(samplesPerBlock);
        prepareSnapshots(sampleRate);
        currentSampleRate = sampleRate;
        lowBandK = synth::lowBandCoefficient(sampleRate);
        syncEdgeSamples = (int)(sampleRate * synth::kSyncEdgeSeconds);

        // A prepared module starts where a new one does: the pitch of the last note played must not become the
        // starting pitch of the next playback.
        voices[0].lastMidiNote = 69.0f;
        const float initFreq = baseFrequencyHz();

        for (int v = 0; v < MAX_VOICES; ++v) {
            voices[v].smoothedFreq.reset(sampleRate, 0.005);
            voices[v].smoothedFreq.setCurrentAndTargetValue(initFreq);
        }

        // Level is a straight output gain, so an automated step is a click. 10 ms is the same
        // anti-click ramp ModuleBase::prepareOutputLevel uses. Snapped to the current knob value
        // so a static render is bit-identical to the un-smoothed version.
        smoothedLevel.reset(sampleRate, 0.01);
        smoothedLevel.setCurrentAndTargetValue(levelParam->get());
        smoothedPan.reset(sampleRate, 0.01);
        smoothedPan.setCurrentAndTargetValue(panParam->get());
        smoothedPulseWidth.reset(sampleRate, 0.01);
        smoothedPulseWidth.setCurrentAndTargetValue(pulseWidthParam->get() * 0.01f);
        unisonMix.primed = false; // the next block starts the voice gains at their targets
        for (auto& v : voices) {
            v.glide.reset();
            v.active = false;
            v.ghosts.count = 0;
            v.lastBaseDt = 0.0f;
            v.sync.reset();
            // Every playback starts from the same phases: the first note's run-out must not depend on where the
            // previous playback (or render) happened to leave the free-running oscillators.
            for (auto& osc : v.unisonOscs)
                osc.phase = 0.0f;
        }
        resetNoteState();
    }

    /** MIDI notes this module received itself and holds (poly: up to kNumVoices, mono: one); notes arriving over
        the Pitch/Gate fan from a Poly MIDI module are counted there. Held ~200 ms so a short note shows. */
    int displayVoiceCount() const noexcept override { return voiceCountLatch.value(); }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Held notes are tracked whatever the state, so a note released while muted is not left held.
        scanMidi(midiMessages, buffer.getNumSamples(), /*audible*/ !isBypassed() && !isMuted());

        // Two separate branches, per docs/architecture/module-base.md#bypassmute-contract. A pure
        // source has no dry audio path to pass through, so bypass clears here rather than
        // returning early — but it stays its own branch so the two cases can never be conflated.
        if (isBypassed()) {
            clearOutputs(buffer);
            voiceCountLatch.reset();
            if (auto* vb = getVisualBuffer())
                vb->pushConstant(0.0f, buffer.getNumSamples());
            return;
        }

        if (isMuted()) {
            clearOutputs(buffer);
            voiceCountLatch.reset();
            if (auto* vb = getVisualBuffer())
                vb->pushConstant(0.0f, buffer.getNumSamples());
            return;
        }

        beginPitchKeyBlock();
        const bool poly = polyParam->get();
        if (poly)
            processPolyMode(buffer, buffer.getNumSamples());
        else
            processMonoMode(buffer, midiMessages);
        clearPendingRestarts();
        voiceCountLatch.publish(poly ? std::min(blockPeakHeld, kNumVoices) : (blockPeakHeld > 0 ? 1 : 0),
                                buffer.getNumSamples(), currentSampleRate);
    }

    /** Render thread (mono only): advances the voice exactly as processModuleBlock would and outputs zeros while the
        published cone proves nothing downstream can hear it (OscillatorModuleSleep.cpp). */
    bool renderSilentBlock(juce::AudioBuffer<float>& buffer) noexcept override;
    /** Message thread: hands the render the cone of this Oscillator's output; a cone equal to the last one is dropped.
     */
    void publishSleepCone(std::unique_ptr<synth::OscillatorSleepCone> cone);
    /** Message thread: frees cones the render has replaced. */
    void collectSleepCones() noexcept;

    /** The held note's pitch with the Octave/Coarse/Fine knobs, whatever the Rate mode. */
    float getTargetFrequency() const { return getTargetFrequency(voices[0].lastMidiNote); }
    float getTargetFrequency(float midiNote) const;
    /** The frequency the knobs set before any CV: the note's pitch, or in Fixed rate mode the Fixed rate. */
    float baseFrequencyHz() const { return baseFrequencyHz(voices[0].lastMidiNote); }
    float baseFrequencyHz(float midiNote) const;
    /** True while the Rate mode is Fixed. */
    bool isFixedRate() const { return rateModeParam->getIndex() == 1; }
    /** The lowest frequency a voice renders at in the current Rate mode. */
    float minRenderHz() const;

    float cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const override;

    std::vector<ModulationTarget> getModulationTargets() const override {
        if (polyParam->get())
            return withSnapTargets({{"Waveform", 8, "waveform"},
                                    {"Octave", 9, "octave"},
                                    {"Coarse", 10, "coarse"},
                                    {"Fine", 11, "fine"},
                                    {"Level", 12, "level"},
                                    {"Pan", 13, "pan"},
                                    {"Unison", kUnisonCVChannel, "unison"},
                                    {"Detune", kDetuneCVChannel, "detune"},
                                    {"Pulse Width", kPulseWidthCVChannel, "pulseWidth"},
                                    {"Glide", kGlideCVChannel, "glide"},
                                    {"Blend", kBlendCVChannel, "blend"},
                                    {"Width", kWidthCVChannel, "width"},
                                    {"Fixed Rate", kFixedRateCVChannel, "fixedRate", true},
                                    mods_.targets()[0],
                                    mods_.targets()[1]});
        return withSnapTargets({{"Pitch", 0},
                                {"Waveform", 1, "waveform"},
                                {"Octave", 2, "octave"},
                                {"Coarse", 3, "coarse"},
                                {"Fine", 4, "fine"},
                                {"Level", 5, "level"},
                                {"Pan", 6, "pan"},
                                {"Unison", kUnisonCVChannel, "unison"},
                                {"Detune", kDetuneCVChannel, "detune"},
                                {"Pulse Width", kPulseWidthCVChannel, "pulseWidth"},
                                {"Glide", kGlideCVChannel, "glide"},
                                {"Blend", kBlendCVChannel, "blend"},
                                {"Width", kWidthCVChannel, "width"},
                                {"Fixed Rate", kFixedRateCVChannel, "fixedRate", true},
                                mods_.targets()[0],
                                mods_.targets()[1]});
    }
    juce::String getInputPortLabel(int i) const override {
        const juce::String labels[] = {"Pitch", "Waveform", "Octave", "Coarse",  "Fine",
                                       "Level", "Pan",      "Unison", "Detune",  "Pulse Width",
                                       "Glide", "Blend",    "Width",  "Restart", "Fixed Rate"};
        if (mods_.ownsChannel(i))
            return mods_.label(i);
        if (auto snap = snapInputLabel(i, kNumJacks))
            return *snap;
        return (i >= 0 && i < kNumJacks) ? labels[i] : ModuleBase::getInputPortLabel(i);
    }
    /** What the last input does, shown when the pointer rests on its jack. The jack keeps its channel and its
        PortRole::Gate, so saved cables and patches are untouched; only the name the card shows changed. */
    static juce::String restartJackTooltip() {
        return "Restarts the wave on each rising edge, like oscillator sync; poly instruments wire it automatically";
    }
    juce::String getOutputPortLabel(int i) const override { return splitAudioLabel(i); }
    int getVisibleInputPortCount() const override { return kNumJacks + snapJackCount(); }
    int getVisibleOutputPortCount() const override { return splitAudioJackCount(); }
    int rightAudioLegChannel() const override { return kRightBase; }
    int polyGateInputChannel() const override { return kGateBase; }

    // processBlock consumes note-on for the mono-mode MIDI pitch fallback (see the loop at the
    // top of processBlock) but never writes to the MIDI buffer.
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::Oscillator; }
    ModuleType getModuleType() const override { return ModuleType::Oscillator; }

    LogicalPort mapInputChannel(int raw) const override {
        if (auto snap = snapInputPort(raw, kNumJacks))
            return *snap;
        LogicalPort p;
        if (polyParam->get()) {
            // Poly mode: raw 0-7 = per-voice Pitch fan; raw 8-12 = shared ModCV
            if (raw >= 0 && raw <= 7) {
                p.visibleJackIndex = 0;
                p.role = PortRole::Pitch;
                p.isPolyGroupHead = (raw == 0);
                p.polyVoiceSpan = (raw == 0) ? 8 : 1;
                return p;
            }
            if (raw == 8) {
                p.visibleJackIndex = 1;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw == 9) {
                p.visibleJackIndex = 2;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw == 10) {
                p.visibleJackIndex = 3;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw == 11) {
                p.visibleJackIndex = 4;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw == 12) {
                p.visibleJackIndex = 5;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw == modCVChannelFor(kJackPan, /*poly*/ true)) { // ch13
                p.visibleJackIndex = kJackPan;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw >= kGateBase && raw < kGateBase + kNumVoices) { // per-voice Gate fan
                p.visibleJackIndex = kJackGate;
                p.role = PortRole::Gate;
                p.isPolyGroupHead = (raw == kGateBase);
                p.polyVoiceSpan = (raw == kGateBase) ? kNumVoices : 1;
                return p;
            }
        } else {
            // Mono mode: raw 0-6 = ModCV jacks 0-6 (Pitch..Pan). Deliberately kJackPan + 1, not
            // kNumJacks: Unison/Detune (jacks 7-8) do NOT live at raw 7-8 in mono, they share
            // kUnisonCVChannel/kDetuneCVChannel with poly (handled below).
            if (raw >= 0 && raw < kJackPan + 1) {
                p.visibleJackIndex = raw;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw > kJackPan && raw < modCVChannelFor(kJackPan, /*poly*/ true)) {
                // Mono raw 7-12 carry nothing (poly's voice 8 and shared CV). Left to the default they would head jacks
                // 7-12 beside the real Unison..Width channels, and a cable from an Audio-role jack (a Macro In) would
                // pick the empty channel: a Glide cable that moved nothing and drew no ring.
                p.visibleJackIndex = raw;
                p.role = PortRole::Other;
                p.isPolyGroupHead = false;
                return p;
            }
            if (raw == modCVChannelFor(kJackPan, /*poly*/ true)) {
                // Mono raw 13 is unused; left to the default it would head the Gate jack as an audio input.
                p.visibleJackIndex = kJackGate;
                p.role = PortRole::Gate;
                p.isPolyGroupHead = false;
                p.polyVoiceSpan = 1;
                return p;
            }
            if (raw == kGateBase) { // mono Gate is one channel; raw 21-27 fall through
                p.visibleJackIndex = kJackGate;
                p.role = PortRole::Gate;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
        }
        // Unison/Detune/Pulse Width/Glide/Blend/Width CV: same raw channel in both voice modes (see the
        // class-level channel-map comment) — checked after the mode-specific blocks so neither can
        // shadow it.
        struct GlobalJack {
            int channel;
            int jack;
        };
        static constexpr GlobalJack kGlobalJacks[] = {
            {kUnisonCVChannel, kJackUnison},         {kDetuneCVChannel, kJackDetune},
            {kPulseWidthCVChannel, kJackPulseWidth}, {kGlideCVChannel, kJackGlide},
            {kBlendCVChannel, kJackBlend},           {kWidthCVChannel, kJackWidth},
            {kFixedRateCVChannel, kJackFixedRate}};
        for (const auto& jack : kGlobalJacks) {
            if (raw == jack.channel) {
                p.visibleJackIndex = jack.jack;
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = true;
                p.polyVoiceSpan = 1;
                return p;
            }
        }
        return mods_.ownsChannel(raw) ? mods_.portOf(raw) : ModuleBase::mapInputChannel(raw);
    }

    /** Audio L lives on the voice block (ch0, or ch0-7 in poly) and Audio R on a dedicated block
        starting at kRightBase, so neither output ever collides with a mod-CV input channel. Poly
        fans both blocks eight wide, which is what carries a panned poly chord into the Voice Mixer
        as a stereo pair. */
    LogicalPort mapOutputChannel(int raw) const override {
        const bool poly = polyParam->get();
        const int span = poly ? kNumVoices : 1;

        LogicalPort p;
        p.role = PortRole::Audio;
        p.polyVoiceSpan = 1;

        if (raw >= 0 && raw < span) {
            p.visibleJackIndex = 0;
            p.isPolyGroupHead = (raw == 0);
            p.polyVoiceSpan = (raw == 0) ? span : 1;
            // Collapsed (Dual I/O off) in mono mode: the one Audio jack owns both legs, kRightBase apart, so a
            // single cable carries the stack's right leg too (Width then spreads from it). Collapsed in poly mode
            // the right block still renders but is not exposed: nothing can be patched to it.
            if (raw == 0 && !isDualIO() && !poly) {
                p.polyVoiceSpan = 2;
                p.voiceStride = kRightBase;
            }
            return p;
        }
        // Collapsed: the right block is not exposed as a jack of its own. Falls through to the non-head case below.
        if (isDualIO() && raw >= kRightBase && raw < kRightBase + span) {
            p.visibleJackIndex = 1;
            p.isPolyGroupHead = (raw == kRightBase);
            p.polyVoiceSpan = (raw == kRightBase) ? span : 1;
            return p;
        }

        // Silent pass-through channels (the mod-CV block, and voices 1-7 in mono): addressable but
        // never a poly-bus head. Falling through to ModuleBase here would be wrong — its default
        // clamps the raw channel onto a visible jack index, so mono ch1 would advertise itself as
        // the head of the Audio R jack and a wire could be drawn off the Waveform CV channel.
        p.visibleJackIndex = 0;
        p.isPolyGroupHead = false;
        return p;
    }

    bool isAutoPromotableModTarget(int dstChannel) const override {
        if (polyParam->get() && !snapInputPort(dstChannel, 0))
            return false;
        return ModuleBase::isAutoPromotableModTarget(dstChannel);
    }

private:
    // -------------------------------------------------------------------------
    // Constants
    // -------------------------------------------------------------------------
    static constexpr int MAX_VOICES = 8;
    static constexpr int MAX_UNISON = 8;
    static constexpr int CROSSFADE_SAMPLES = synth::kRestartFadeSamples;
    static constexpr int kMaxGhosts = 5; ///< restarts that can be fading out at once

    // -------------------------------------------------------------------------
    // Per-voice state
    // -------------------------------------------------------------------------
    struct UnisonOsc {
        float phase = 0.0f;
    };

    /** The phases of every unison voice of one stack: the state a ghost keeps running. */
    struct UnisonStack {
        UnisonOsc oscs[MAX_UNISON];
        float baseDt = 0.0f;        ///< the pitch (phase increment before detune) the stack ran at; 0 = the current one
        synth::LowBandTrim lowTrim; ///< the trim it ran with, kept while it runs out
    };

    struct VoiceState {
        UnisonOsc unisonOscs[MAX_UNISON];
        /** The stacks of phases from before a restart, running out over CROSSFADE_SAMPLES while the restarted stack
            comes in. */
        synth::RestartGhosts<UnisonStack, kMaxGhosts> ghosts;
        float samplesSinceRestart = 1e9f; ///< samples since the last note start, for the stack's in-phase start
        float coherenceWeight = 0.0f;     ///< `unisonCoherenceWeight` at that start
        synth::LowBandTrim lowTrim;       ///< takes the in-phase start's extra low band back out of the live stack
        float lastBaseDt = 0.0f;          ///< the pitch the previous sample rendered at, which a ghost keeps running at
        bool active = false;              ///< poly: was this voice sounding last block?
        juce::SmoothedValue<float> smoothedFreq;
        synth::PitchGlide glide;
        GateEdges gateEdges;                 ///< this block's rising Gate edges, each a note that restarts the phases
        float restartDraws[MAX_UNISON] = {}; ///< each unison voice's random draw at the last note start, 0..1
        synth::SyncRestartRun sync;          ///< tells oscillator sync from a note, and holds the sub-sample lead
        float lastMidiNote = 69.0f;
        int previousWaveform = 0;
        int fadingFromWaveform = 0;
        int crossfadeSamplesRemaining = 0;
    };

    VoiceState voices[MAX_VOICES];

    /** Per-block smoothed ramps, materialised ONCE before the voice loop: poly mode renders one
        voice after another, so pulling a smoother inside that loop would advance it eight times
        per block. Level and Pulse Width are read per sample, Pan by placeVoiceInStereo. */
    void fillLevelRamp(int len) {
        smoothedLevel.setTargetValue(levelParam->get());
        for (int i = 0; i < len; ++i)
            levelRamp[(size_t)i] = smoothedLevel.getNextValue();
    }

    void fillPanRamp(int len) {
        len = std::min(len, (int)panRamp.size()); // same clamp contract as the level ramp's caller
        smoothedPan.setTargetValue(panParam->get());
        for (int i = 0; i < len; ++i)
            panRamp[(size_t)i] = smoothedPan.getNextValue();
    }

    /** `pulseWidthPercent` is the CV-modulated value from readGlobalParamCV; the ramp holds the
        duty cycle as a 0..1 fraction. */
    void fillPulseWidthRamp(int len, float pulseWidthPercent) {
        smoothedPulseWidth.setTargetValue(pulseWidthPercent * 0.01f);
        for (int i = 0; i < len; ++i)
            pulseWidthRamp[(size_t)i] = smoothedPulseWidth.getNextValue();
    }

    /** Whole-block "is anything patched here" guard shared by both voice modes. */
    static bool channelHasSignal(const juce::AudioBuffer<float>& buffer, int ch, int numSamples) {
        return ch < buffer.getNumChannels() && hasAnyNonZero(buffer.getReadPointer(ch), numSamples);
    }

    /** The six global (not per-voice) params after their CV, read once per block. Their CV
        channels (ch14-19) alias the Audio R output block, so a caller MUST read this before it
        clears or writes those channels. */
    struct GlobalParamCV {
        int unisonCount;
        float detuneCents;
        float pulseWidthPercent;
        float glideSeconds;
        float blend;
        float width;
        float fixedRateCv;
    };
    GlobalParamCV readGlobalParamCV(const juce::AudioBuffer<float>& buffer, int numSamples) const;

    // ---- Unison mix (OscillatorModuleVoicing.cpp) ----
    /** Per-voice leg gains of the unison stack for one block, ramped linearly from the block's start to
        its end. Each gain moves towards its target at a bounded rate, so an automated Blend or Width
        glides and a voice that enters or leaves with a Unison change fades instead of stepping. */
    synth::UnisonMix unisonMix;
    void prepareUnisonMix(int unisonCount, int numSamples, float blend, float width);
    void fillUnisonRatios(float* ratios, int unisonCount, int renderCount, float detuneCents) const;
    /** Whether the right leg reaches a cable: always when split, and from a collapsed jack in mono mode, whose one
        jack owns both legs (mapOutputChannel). A collapsed poly jack still shows the left legs only. */
    bool rightLegHeard() const { return isDualIO() || !polyParam->get(); }

    // ---- Notes and restart (OscillatorModuleNotes.cpp) ----
    /** A mono pitch change at a sample of this block: a note-on, or Legato going back to a held note. */
    struct PitchEvent {
        int offset = 0;
        float note = 69.0f;
        bool jumps = false; ///< true: land on the pitch at once (a Legato note-on that overlaps nothing)
    };
    /** Reads the block's MIDI: tracks held notes and, when `audible`, the pitch and the sample offsets of
        the note-ons that restart the voice. Never allocates. */
    void scanMidi(const juce::MidiBuffer& midi, int numSamples, bool audible);
    /** The single gate for restarting phase on a note-on; `overlapping` is true while another note is held. */
    bool shouldRestartOnNoteOn(bool overlapping) const;
    /** Records a mono pitch change at `offset`; past kMaxPitchEvents the last slot is overwritten. */
    void addPitchEvent(int offset, float note, bool jumps);
    void applyPitchEvent(const PitchEvent& event, float glideSeconds);
    /** Restarts every unison oscillator of `voice`; with `fadeFromOld` the previous phases run out over
     * CROSSFADE_SAMPLES. A restart during a fade starts from the output as it is at that sample. `lead` is how long
     * before this sample a gate edge really fell, in samples. */
    void restartVoice(VoiceState& voice, bool fadeFromOld, float lead = 0.0f, int sample = 0);
    /** Copies the Phase and Rand cables before the block's clear wipes their channels (OscillatorModuleRestartCv.cpp).
     */
    void cacheRestartCV(const juce::AudioBuffer<float>& buffer, int numSamples);
    /** Phase (degrees) and Rand (percent) as a restart on `sample` hears them: the knob moved by its cable there. */
    float startPhaseDegreesAt(int sample) const noexcept;
    float randomPhasePercentAt(int sample) const noexcept;
    void resetNoteState();
    synth::GlideTime glideTime() const {
        return knob(*glideModeParam) == 1 ? synth::GlideTime::Scaled : synth::GlideTime::Always;
    }
    synth::GlideCurve glideCurve() const {
        return knob(*glideCurveParam) == 1 ? synth::GlideCurve::Exponential : synth::GlideCurve::Linear;
    }
    void clearPendingRestarts();
    /** The Octave/Coarse/Fine knobs in semitones, added to each poly voice's pitch CV; 0 in Fixed rate mode, where
     *  baseFrequencyHz() already applies them to the rate. */
    float polyKnobSemitones() const;
    /** Adds a restart at sample `offset`, keeping `restartOffsets` sorted and free of duplicates; past
        kMaxRestartsPerBlock a further offset is dropped. `lead` is restartVoice's, for a gate edge. */
    void addRestartOffset(int offset, float lead = 0.0f);

    void processMonoMode(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);
    // ---- Sleep (OscillatorModuleSleep.cpp) ----
    bool canSleep(const juce::AudioBuffer<float>& buffer) noexcept;
    bool lowTrimAtRest(int unisonCount) const noexcept;
    void advanceAsleep(juce::AudioBuffer<float>& buffer) noexcept;
    // The handoff of the cone lives in OscillatorModuleSleep.cpp so this widely included header needs neither type.
    struct SleepHandoff;
    struct SleepHandoffDeleter {
        void operator()(SleepHandoff* handoff) const noexcept;
    };
    static std::unique_ptr<SleepHandoff, SleepHandoffDeleter> makeSleepHandoff();
    std::unique_ptr<SleepHandoff, SleepHandoffDeleter> sleepCone_ = makeSleepHandoff();
    std::vector<const juce::AudioProcessorGraph::Node*> publishedCone_; ///< message thread: the last cone's nodes
    void processPolyMode(juce::AudioBuffer<float>& buffer, int numSamples);
    /** `rightRendered`: Audio R already holds the stack's right leg, so Pan scales both legs in place. */
    void placeVoiceInStereo(juce::AudioBuffer<float>& buffer, int voiceIndex, int numSamples, const float* panCV,
                            int panCVLength, bool rightRendered);

    /** Poly helpers (OscillatorModulePoly.cpp). */
    struct PolyModCVPresence {
        bool waveform = false, octave = false, coarse = false, fine = false, level = false;
    } polyCV;
    void cachePolyModCV(const juce::AudioBuffer<float>& buffer, int numSamples);
    struct PolyVoiceSettings {
        int unisonCount;
        float detuneCents;
        float glideSeconds;
        int firstSample = 0;            ///< the voice renders from this sample on; the samples before it stay silent
        const float* pitchHz = nullptr; ///< per-sample pitch CV when it moves within the block, else null
    };
    // ---- A voice's own knobs while notes move the snapshot ring (OscillatorModuleVoiceKnobs.cpp) ----
    /** What a voice carries from block to block when its knobs are its own. */
    struct OwnKnobs {
        synth::UnisonMix mix;
        juce::SmoothedValue<float> pan, pulseWidth;
        GlobalParamCV global{};
    };
    std::array<OwnKnobs, MAX_VOICES> ownKnobs_;
    bool ownKnobsLive_ = false;
    void readOwnKnobs(const juce::AudioBuffer<float>& buffer, int numSamples);
    void playOwnKnobs(int voice, int numSamples, PolyVoiceSettings& settings);
    /** Fixed rate as the playing voice has it, whatever the note. */
    bool voiceIsFixedRate() const { return knob(*rateModeParam) == 1; }
    float voiceFixedRateHz() const;
    float voiceMinHz() const { return voiceIsFixedRate() ? 0.1f : 20.0f; }

    /** `outputR` is the voice's Audio R channel, or null when the stack renders to the left leg only. */
    void renderPolyVoice(int voice, float* output, float* outputR, int numSamples, float basePitchHz,
                         const PolyVoiceSettings& set);
    void renderPolyVoiceSteady(int voice, float* output, float* outputR, int numSamples, float basePitchHz,
                               const PolyVoiceSettings& set);
    void renderPolyVoiceModulated(int voice, float* output, float* outputR, int numSamples, float basePitchHz,
                                  const PolyVoiceSettings& set, bool gliding);

    // -------------------------------------------------------------------------
    // Unison stack
    // -------------------------------------------------------------------------
    struct StackSample {
        float left = 0.0f;
        float right = 0.0f;
    };

    /** Everything one sample of a stack depends on besides its own phases. */
    struct StackContext {
        const float* ratio; ///< per-voice frequency ratio (detune)
        int count;
        float baseDt; ///< phase increment before detune
        int waveform;
        int fadingFromWaveform;
        float waveformAlpha; ///< above 0 while crossfading from fadingFromWaveform
        float pulseWidth;
    };

    /** Weighted sum of one stack at sample `i` of the block, advancing every phase. Not yet normalised. */
    StackSample sumStack(UnisonOsc* oscs, const StackContext& c, int i, float baseDt) const {
        StackSample s;
        for (int u = 0; u < c.count; ++u) {
            const float uniDt = baseDt * c.ratio[u];
            float g;
            if (c.waveformAlpha > 0.0f) {
                g = generateSample(c.fadingFromWaveform, oscs[u].phase, uniDt, c.pulseWidth) * c.waveformAlpha +
                    generateSample(c.waveform, oscs[u].phase, uniDt, c.pulseWidth) * (1.0f - c.waveformAlpha);
            } else {
                g = generateSample(c.waveform, oscs[u].phase, uniDt, c.pulseWidth);
            }
            s.left += (unisonMix.leftStart[u] + unisonMix.leftStep[u] * (float)i) * g;
            if (unisonMix.stereo)
                s.right += (unisonMix.rightStart[u] + unisonMix.rightStep[u] * (float)i) * g;
            oscs[u].phase += uniDt;
            if (oscs[u].phase >= 1.0f)
                oscs[u].phase -= 1.0f;
        }
        return s;
    }

    /** One normalised sample of `voice`'s stack, blending in the run-out phases after a restart. */
    StackSample renderStack(VoiceState& voice, const StackContext& c, int i) const {
        voice.sync.tick();
        if (voice.sync.pendingLead > 0.0f) {
            // The restart fell between the last sample and this one, so the wave has already run that long.
            for (int u = 0; u < c.count; ++u) {
                auto& phase = voice.unisonOscs[u].phase;
                phase += voice.sync.pendingLead * c.baseDt * c.ratio[u];
                if (phase >= 1.0f)
                    phase -= 1.0f;
            }
            voice.sync.pendingLead = 0.0f;
        }
        StackSample s = sumStack(voice.unisonOscs, c, i, c.baseDt);
        // The in-phase start of Rand 0 adds coherently, but only in the low band: trim that band of the live stack
        // (a ghost keeps the trim it had), not the highs. A single voice has nothing to trim and keeps no band state,
        // so a sleeping voice (OscillatorModuleSleep.cpp) leaves exactly the state this one does.
        voice.samplesSinceRestart += 1.0f;
        if (c.count < 2) {
            voice.lowTrim = {};
        } else {
            const float span = c.ratio[c.count - 1] - c.ratio[0];
            const float coherence = synth::unisonStartCoherence(voice.samplesSinceRestart, (float)currentSampleRate,
                                                                c.baseDt, span, c.count, voice.coherenceWeight);
            voice.lowTrim.gain = coherence != 0.0f
                                     ? unisonMix.divisorAt((float)i, 0.0f) / unisonMix.divisorAt((float)i, coherence)
                                     : 1.0f;
            voice.lowTrim.apply(s.left, s.right, lowBandK);
        }
        voice.lastBaseDt = c.baseDt;
        if (voice.ghosts.count > 0) {
            // Each ghost leaves along its own raised cosine; the current stack takes whatever share they give up.
            float ghostTotal = 0.0f;
            StackSample mixed;
            for (int g = 0; g < voice.ghosts.count; ++g) {
                auto& ghost = voice.ghosts.items[g];
                // A ghost is the previous note's tail, so it keeps that note's pitch instead of taking the new one.
                const StackSample old =
                    sumStack(ghost.state.oscs, c, i, ghost.state.baseDt > 0.0f ? ghost.state.baseDt : c.baseDt);
                StackSample oldTrimmed = old;
                ghost.state.lowTrim.apply(oldTrimmed.left, oldTrimmed.right, lowBandK);
                const float w = synth::RestartGhosts<UnisonStack, kMaxGhosts>::share(ghost);
                mixed.left += oldTrimmed.left * w;
                mixed.right += oldTrimmed.right * w;
                ghostTotal += w;
                --ghost.remaining;
            }
            s.left = mixed.left + s.left * (1.0f - ghostTotal);
            s.right = mixed.right + s.right * (1.0f - ghostTotal);
            voice.ghosts.retireFinished();
        }
        const float divisor = unisonMix.divisorAt((float)i, 0.0f);
        s.left /= divisor;
        s.right /= divisor;
        return s;
    }

    // -------------------------------------------------------------------------
    // Waveform generators
    // -------------------------------------------------------------------------
    /** `pulseWidth` (0..1 duty cycle) shapes the Square only. Defined in OscillatorModuleWaves.cpp. */
    float generateSample(int waveform, float phase, float dt, float pulseWidth) const;

    // -------------------------------------------------------------------------
    // Member variables
    // -------------------------------------------------------------------------
    double currentSampleRate = 44100.0;
    float lowBandK = 0.07f; ///< `synth::lowBandCoefficient` at the current rate

    // Pre-allocated buffers to avoid heap allocation in audio thread
    std::array<std::array<float, 4096>, MAX_VOICES> pitchCVCache{};
    std::array<float, 4096> waveformCVCache{};
    std::array<float, 4096> octaveCVCache{};
    std::array<float, 4096> coarseCVCache{};
    std::array<float, 4096> fineCVCache{};
    std::array<float, 4096> levelCVCache{};
    std::array<float, 4096> levelRamp{};
    std::array<float, 4096> panRamp{};
    std::array<float, 4096> pulseWidthRamp{};
    std::array<float, 4096> panCVCache{};

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedLevel;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedPan;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedPulseWidth;

    // Note tracking. Fixed-size so the audio thread never allocates.
    static constexpr int kMaxRestartsPerBlock = 256;
    synth::HeldNotes heldNotes;
    int blockPeakHeld = 0;                  ///< audio thread: most notes held at any point in the block being scanned
    synth::VoiceCountLatch voiceCountLatch; ///< the status bar's count; audio thread writes
    std::array<int, kMaxRestartsPerBlock> restartOffsets{}; ///< sample offsets of this block's restarting note-ons
    std::array<float, kMaxRestartsPerBlock> restartLeads{}; ///< restartVoice's `lead` for each of restartOffsets
    int syncEdgeSamples = 1102;                             ///< kSyncEdgeSeconds at the current sample rate
    int numRestarts = 0;
    static constexpr int kMaxPitchEvents = 64;
    std::array<PitchEvent, kMaxPitchEvents> pitchEvents{};
    int numPitchEvents = 0;
    float noteAtBlockStart = 69.0f;    ///< the mono note sounding before the block's first pitch event
    bool voice0RestartPending = false; ///< poly: a MIDI note-on restarts voice 0 at the next block
    juce::Random phaseRandom{0x5EED1234};

    juce::AudioParameterChoice* waveformParam = nullptr;
    juce::AudioParameterInt* octaveParam = nullptr;
    juce::AudioParameterInt* coarseParam = nullptr;
    juce::AudioParameterFloat* fineParam = nullptr;
    juce::AudioParameterFloat* levelParam = nullptr;
    juce::AudioParameterBool* polyParam = nullptr;
    juce::AudioParameterInt* unisonParam = nullptr;
    juce::AudioParameterFloat* detuneParam = nullptr;
    juce::AudioParameterFloat* panParam = nullptr;
    juce::AudioParameterFloat* pulseWidthParam = nullptr;
    juce::AudioParameterFloat* glideParam = nullptr;
    juce::AudioParameterFloat* phaseParam = nullptr;
    juce::AudioParameterFloat* randomPhaseParam = nullptr;
    juce::AudioParameterFloat* blendParam = nullptr;
    juce::AudioParameterFloat* widthParam = nullptr;
    juce::AudioParameterChoice* glideModeParam = nullptr;
    juce::AudioParameterChoice* glideCurveParam = nullptr;
    juce::AudioParameterBool* legatoParam = nullptr;
    juce::AudioParameterChoice* rateModeParam = nullptr;
    juce::AudioParameterFloat* fixedRateParam = nullptr;
    float fixedRateCv_ = 0.0f; // this block's Fixed rate CV, render thread only
    void beginPitchKeyBlock();
    /** The key Octave and Coarse cables land on; null for none, and in Fixed rate, which plays no note. */
    const synth::PitchKey* movementKey() const noexcept;
    void limitPitchKeyToNotes();
    synth::ModTargetList mods_{kModTargets, kJackInputs};
    std::array<float, 4096> phaseCvCache_{}; ///< this block's Phase and Rand cables; empty when unpatched
    std::array<float, 4096> randCvCache_{};
    bool phaseCvActive_ = false, randCvActive_ = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OscillatorModule)
};
