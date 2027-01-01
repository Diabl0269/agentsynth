#pragma once

#include "ModuleBase.h"
#include "Modules/ParameterText.h"
#include "Modules/SoftLimit.h"
#include <array>
#include <atomic>
#include <cmath>
#include <optional>

class VCAModule : public ModuleBase {
public:
    // -------------------------------------------------------------------------
    // Channel map
    //
    // Audio L: ch0 in mono, ch0-7 in poly. Gain CV: ch1 (mono) / ch8-15 (poly). Both unchanged.
    //
    // Two ways to move the level, two laws (docs/modules/modules.md#vca-amplifier-module):
    //   * the CV jack is the gate: out = in * Level' * CV while a cable is in it, so an envelope resting at 0 between
    //     notes leaves silence. With no cable in it the gate is 1 and the VCA passes its Level.
    //   * the Level knob's own modulation (a mod dot, kLevelCVChannel, knob-only) moves Level the way every other
    //     knob moves: Level' = ModuleBase::modulateNormalised(Level, cv), so Level 0 plus an envelope opens with the
    //     envelope. Read per sample: an amplitude path, so a 1 ms attack stays 1 ms.
    //
    // Audio R is a dedicated block at kRightBase, in AND out — a VCA is a processor, so the
    // right leg needs an input jack too. It does NOT go on ch1: that is the gain CV input.
    //
    // Legacy quirk, deliberately preserved: mono still copies ch0 onto ch1 after gating, and poly
    // still writes its voice sum to BOTH ch0 and ch1. That was the module's old "mono to stereo"
    // affordance and three tests pin it, so patches relying on it keep working. It is vestigial now
    // that there is a real right leg — prefer the Audio R jack.
    // -------------------------------------------------------------------------
    static constexpr int kNumVoices = 8;
    static constexpr int kPolyCVBase = kNumVoices;                  // per-voice CV fan in poly mode
    static constexpr int kNumInputs = kPolyCVBase + kNumVoices;     // 16
    static constexpr int kRightBase = kNumInputs;                   // Audio R block starts here
    static constexpr int kLevelCVChannel = kRightBase + kNumVoices; // 24: the Level knob's modulation, knob-only
    static constexpr int kNumChannels = kLevelCVChannel + 1;        // 25, in and out

    /** Raw head channel of audio leg `leg` (0 = L, 1 = R). */
    static constexpr int legBaseChannel(int leg) { return leg == 0 ? 0 : kRightBase; }

    VCAModule()
        // 25 in / 25 out: Audio L on 0-7, gain CV on 8-15, Audio R on 16-23, Level mod on 24. Declaring the outputs
        // above every CV input index also makes JUCE hand this node private copies of shared CV
        // buffers, so the end-of-block clear can only ever zero its own copy.
        // StereoAudio::Declared: 24 outputs, so the Auto shape test cannot see the stereo pair — the
        // right leg is the kRightBase block, and it ships SPLIT.
        : ModuleBase("VCA", kNumChannels, kNumChannels,
                     synth::WithSnapshots{.splitStereo = true, .addsPitchInput = true}) {
        addParameter(gainParam =
                         new juce::AudioParameterFloat("gain", "Level", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.5f, synth::fractionPercentAttributes()));
        addParameter(polyParam = new juce::AudioParameterBool("poly", "Poly", false));
        // Dual I/O comes from the ctor's StereoAudio::Declared above (defaults to split: this module
        // gates in stereo). Collapsed, its jack layout is the plain mono one — Audio, CV.
        addMuteParameter();
        enableVisualBuffer(true);
        addSnapshotParameters();
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        prepareOutputStage(sampleRate, samplesPerBlock);
        smoothedGain.reset(sampleRate, 0.01);
        smoothedGain.setCurrentAndTargetValue(*gainParam);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Borrow each voice's Left into its matching Right (kRightBase + voice), sample-
        // exact, while Dual I/O is split and only Left is patched. Before the bypass/mute branches
        // below so both see a filled Right leg exactly as if the user had cabled it.
        applyLeftRightNormalling(buffer, polyParam->get() ? MAX_VOICES : 1);

        juce::ignoreUnused(midiMessages);

        int numSamples = buffer.getNumSamples();
        int numChannels = buffer.getNumChannels();
        if (numChannels == 0 || numSamples == 0)
            return;

        if (isMuted()) {
            clearOutputs(buffer);
            return;
        }

        if (isBypassed()) {
            // Dry pass-through: clear only the CV channels so mod CV does not leak downstream as
            // audio. Bounded at kRightBase — the Audio R block sits above the CV inputs and must
            // pass through untouched like Audio L.
            int cvStart = polyParam->get() ? kPolyCVBase : 1;
            for (int ch = cvStart; ch < kRightBase && ch < numChannels; ++ch)
                buffer.clear(ch, 0, numSamples);
            clearLevelCV(buffer);
            return;
        }

        smoothedGain.setTargetValue(*gainParam);
        // A cable in the CV jack gates (an envelope at 0 is silence); with none the gate is 1. Read once per block.
        const bool gated = gateCvConnected_.load(std::memory_order_relaxed);
        const float* levelCv =
            numChannels > kLevelCVChannel && hasAnyNonZero(buffer.getReadPointer(kLevelCVChannel), numSamples)
                ? buffer.getReadPointer(kLevelCVChannel)
                : nullptr;

        if (!polyParam->get()) {
            if (sleepMonoSilentBlock(buffer, numChannels, numSamples)) {
                clearLevelCV(buffer);
                return;
            }
            // --- Mono mode: read CV from ch1 (legacy) or ch8 (poly layout fallback) ---
            auto* audioData = buffer.getWritePointer(0);
            const float* cvData = (gated && numChannels > 1) ? buffer.getReadPointer(1) : nullptr;

            // If ch1 carries nothing at all this block, try ch8 (poly envelope routing). The whole
            // block is probed: an envelope that idles at 0 and fires mid-block would be missed by
            // a head-of-block probe, muting its attack and then stepping in a block later.
            if (cvData != nullptr && numChannels > 8 && !hasAnyNonZero(cvData, numSamples))
                cvData = buffer.getReadPointer(8);

            // The right leg is gated by the SAME gain ramp and the same CV, so both legs stay
            // level-matched; walking the smoother twice would leave R a block behind L. Skipped
            // when nothing is patched into Audio R, so a mono insert costs what it always did.
            const bool hasRight = numChannels > kRightBase && buffer.getRMSLevel(kRightBase, 0, numSamples) >= 1e-9f;
            float* rightData = hasRight ? buffer.getWritePointer(kRightBase) : nullptr;

            for (int s = 0; s < numSamples; ++s) {
                float cv = (cvData != nullptr) ? cvData[s] : 1.0f;
                const float g = levelAt(levelCv, s) * cv;
                audioData[s] *= g;
                if (rightData != nullptr)
                    rightData[s] *= g;
            }

            if (numChannels > 1) {
                buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);
            }
            if (auto* vb = getVisualBuffer())
                vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                             isDualIO() ? rightAudioLegChannel() : 0, numSamples);
        } else {
            // --- Poly mode: 8 voices summed to stereo (ch0/ch1) ---
            // Each voice is multiplied by its envelope CV and the master gain,
            // then all voices are accumulated into a single stereo sum, each at the fixed
            // synth::kPolyVoiceGain: a chord is louder than one note and nothing is normalised by
            // the voice count. synth::softLimit rounds only what passes 0.9.

            if (numChannels >= 2) {
                auto* outL = buffer.getWritePointer(0);
                auto* outR = buffer.getWritePointer(1);

                // The Audio R voice block is summed into its own head at kRightBase, keeping a
                // stereo poly chord stereo. ch1 keeps carrying the legacy duplicate of the left sum.
                const bool hasRight = numChannels > kRightBase;
                float* outRightLeg = hasRight ? buffer.getWritePointer(kRightBase) : nullptr;
                const bool perNote = knobsArePerVoice();
                moveOwnGains(buffer, gated);

                for (int s = 0; s < numSamples; ++s) {
                    const float sharedGain = levelAt(levelCv, s) * synth::kPolyVoiceGain;
                    float sum = 0.0f;
                    float sumRight = 0.0f;
                    for (int v = 0; v < MAX_VOICES && v < numChannels; ++v) {
                        const float voiceGain =
                            perNote ? levelAt(ownGains_[(size_t)v], levelCv, s) * synth::kPolyVoiceGain : sharedGain;
                        float cv = (gated && v + MAX_VOICES < numChannels) ? buffer.getSample(v + MAX_VOICES, s) : 1.0f;
                        sum += buffer.getSample(v, s) * voiceGain * cv;
                        if (hasRight && kRightBase + v < numChannels) {
                            sumRight += buffer.getSample(kRightBase + v, s) * voiceGain * cv;
                        }
                    }
                    float mixed = synth::softLimit(sum);
                    outL[s] = mixed;
                    outR[s] = mixed;
                    if (outRightLeg != nullptr)
                        outRightLeg[s] = synth::softLimit(sumRight);
                }

                // Zero out voice channels 2-7 so they don't leak downstream
                for (int v = 2; v < MAX_VOICES && v < numChannels; ++v)
                    buffer.clear(v, 0, numSamples);

                // Same for the right block's follower voices — its sum lives on kRightBase alone.
                for (int v = 1; v < MAX_VOICES && kRightBase + v < numChannels; ++v)
                    buffer.clear(kRightBase + v, 0, numSamples);
            }
            if (auto* vb = getVisualBuffer())
                vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                             isDualIO() ? rightAudioLegChannel() : 0, numSamples);
        }

        // Clear CV channels to prevent leaking to downstream modules.
        // Exception: in mono mode we copy audio to ch1 for visual feedback, so we only clear from
        // ch2 onwards. Clearing ch1 too would be cleaner but breaks that legacy duplicate.
        // Bounded at kRightBase: running to numChannels would erase the right leg we just gated.
        for (int ch = (polyParam->get() ? kPolyCVBase : 2); ch < kRightBase && ch < numChannels; ++ch)
            buffer.clear(ch, 0, numSamples);
        clearLevelCV(buffer);
    }

    // The CV jack is the gate and binds no knob (it multiplies, a ring would draw an add). A cable dropped on the
    // Level knob lands on the knob-only Level channel, which adds like every other knob's modulation.
    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"CV", 1}, {"Level", kLevelCVChannel, "gain", /*knobOnly*/ true}});
    }

    /** True for a raw input channel of the CV (gate) jack, every voice of it in poly. */
    static bool isGateCvChannel(int raw) { return raw == 1 || (raw >= kPolyCVBase && raw < kRightBase); }
    /** Message thread (synth::publishSidechainConnections): whether a cable is in the CV jack. */
    void setGateCvConnected(bool connected) { gateCvConnected_.store(connected, std::memory_order_relaxed); }
    bool isGateCvConnected() const { return gateCvConnected_.load(std::memory_order_relaxed); }
    /** Audio R sits next to Audio L; CV keeps its raw channel, only its visible slot moves. */
    juce::String getInputPortLabel(int i) const override {
        const int audioJacks = splitAudioJackCount();
        if (i >= 0 && i < audioJacks)
            return splitAudioLabel(i);
        if (i == audioJacks)
            return "CV";
        if (auto snap = snapInputLabel(i, audioJacks + 1))
            return *snap;
        return (i == levelSlot()) ? "Level" : ModuleBase::getInputPortLabel(i);
    }
    juce::String getOutputPortLabel(int i) const override { return splitAudioLabel(i); }
    int getVisibleInputPortCount() const override { return splitAudioJackCount() + 1 + snapJackCount(); }
    int getVisibleOutputPortCount() const override { return splitAudioJackCount(); }
    int rightAudioLegChannel() const override { return kRightBase; }
    // Audio L/R are read in place at ch0(-7)/kRightBase(+) above -- a genuine stereo
    // pair, eligible for render-time L->R normalling.
    bool hasStereoAudioInputPair() const override { return true; }
    // A joined mono jack fed only on its left leg still plays it on both sides (normalling), as the fan it replaced
    // did.
    bool normalsRightWhenJoined() const override { return joinedMonoJack(); }

    // Pure audio/CV processor — processBlock's midiMessages parameter is unused.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModuleType getModuleType() const override { return ModuleType::VCA; }

    LogicalPort mapInputChannel(int raw) const override {
        if (auto snap = snapInputPort(raw, splitAudioJackCount() + 1))
            return *snap;
        if (auto audio = mapAudioLeg(raw))
            return *audio;

        LogicalPort p;
        if (raw == kLevelCVChannel) { // knob-only: a slot past the drawn jacks, as the Filter's knob-only targets
            p.visibleJackIndex = levelSlot();
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        }
        if (polyParam->get()) {
            // Poly mode: raw 8-15 = per-voice ModCV fan
            if (raw >= kPolyCVBase && raw < kPolyCVBase + kNumVoices) {
                p.visibleJackIndex = splitAudioJackCount();
                p.role = PortRole::ModCV;
                p.isPolyGroupHead = (raw == kPolyCVBase);
                p.polyVoiceSpan = (raw == kPolyCVBase) ? kNumVoices : 1;
                return p;
            }
        } else if (raw == 1) {
            p.visibleJackIndex = splitAudioJackCount();
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        }

        // Unclaimed channels are addressable but never a jack head. Deliberately not ModuleBase's
        // default: it reports isPolyGroupHead for any raw channel below the VISIBLE jack count, so
        // going from 2 jacks to 3 would make mono raw ch2 a phantom second head on the CV jack.
        p.visibleJackIndex = 0;
        p.role = PortRole::Other;
        p.isPolyGroupHead = false;
        p.polyVoiceSpan = 1;
        return p;
    }

    /** In poly mode the LEFT leg is a voice fan but the OUTPUT is a summed pair, so the output map
        is deliberately not the input map: ch0 and kRightBase are plain mono jacks on the way out. */
    LogicalPort mapOutputChannel(int raw) const override {
        LogicalPort p;
        p.role = PortRole::Audio;
        p.polyVoiceSpan = 1;

        if (raw == 0) {
            p.visibleJackIndex = 0;
            p.isPolyGroupHead = true;
            if (joinedMonoJack()) {
                p.polyVoiceSpan = 2;
                p.voiceStride = kRightBase;
            }
            return p;
        }
        if (isDualIO() && raw == kRightBase) {
            p.visibleJackIndex = 1;
            p.isPolyGroupHead = true;
            return p;
        }

        // Everything else (the CV block, follower voices, and the vestigial ch1 duplicate) is
        // addressable but never a poly-bus head. Not ModuleBase's default, which would clamp a raw
        // channel onto a visible jack index and advertise ch1 as the Audio R head.
        p.visibleJackIndex = 0;
        p.isPolyGroupHead = false;
        return p;
    }

    int levelSlot() const { return getVisibleInputPortCount(); }

    /** Shared by the input map and the audio half of the output map. */
    std::optional<LogicalPort> mapAudioLeg(int raw) const {
        const int span = polyParam->get() ? kNumVoices : 1;
        const int legs = splitAudioJackCount(); // collapsed: the right block is not exposed
        for (int leg = 0; leg < legs; ++leg) {
            const int base = legBaseChannel(leg);
            if (raw >= base && raw < base + span) {
                LogicalPort p;
                p.visibleJackIndex = leg;
                p.role = PortRole::Audio;
                p.isPolyGroupHead = (raw == base);
                p.polyVoiceSpan = (raw == base) ? span : 1;
                if (joinedMonoJack() && raw == 0) {
                    p.polyVoiceSpan = 2;
                    p.voiceStride = kRightBase;
                }
                return p;
            }
        }
        return std::nullopt;
    }

    /** The legacy ch1 copy of the output is faded with the legs. Mono bypass clears it (ch1 is the gain CV
        jack there), so it has no dry path; in poly mode bypass leaves voice 1's audio input on it. */
    int duplicateOutputChannel() const override { return 1; }
    int bypassDryChannel(int outputChannel) const override {
        if (outputChannel == 1 && !polyParam->get())
            return -1;
        return ModuleBase::bypassDryChannel(outputChannel);
    }

    bool isAutoPromotableModTarget(int dstChannel) const override {
        if (polyParam->get() && !snapInputPort(dstChannel, 0))
            return false;
        return ModuleBase::isAutoPromotableModTarget(dstChannel);
    }

    bool isPolyMode() const noexcept { return polyParam->get(); }
    /** Render thread, mono path after the gain target is set: true when it skipped the block (VCAModuleSleep.cpp). */
    bool sleepMonoSilentBlock(juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept;

private:
    static constexpr int MAX_VOICES = 8;

    /** Dual I/O off in mono mode: the one Audio jack owns both legs (ch0 and kRightBase), like a joined Oscillator's.
     */
    bool joinedMonoJack() const { return !isDualIO() && !polyParam->get(); }

    juce::AudioParameterFloat* gainParam = nullptr;
    juce::AudioParameterBool* polyParam = nullptr;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedGain;
    // Until the graph says otherwise the CV jack gates, as it always did (a module never published stays legacy).
    std::atomic<bool> gateCvConnected_{true};

    /** The ramped Level moved by the knob's modulation at sample `s` (one smoother step per call). */
    float levelAt(const float* levelCv, int s) { return levelAt(smoothedGain, levelCv, s); }
    float levelAt(juce::SmoothedValue<float>& gain, const float* levelCv, int s) const {
        const float base = gain.getNextValue();
        return levelCv != nullptr ? modulateNormalised(*gainParam, base, levelCv[s]) : base;
    }
    // A voice's own Level while notes move the snapshot ring (VCAModuleNotes.cpp).
    std::array<juce::SmoothedValue<float>, MAX_VOICES> ownGains_;
    std::array<bool, MAX_VOICES> voiceHeard_{}; // in the last block
    bool ownGainsLive_ = false;
    void moveOwnGains(const juce::AudioBuffer<float>& buffer, bool gated);

    void clearLevelCV(juce::AudioBuffer<float>& buffer) const {
        if (buffer.getNumChannels() > kLevelCVChannel)
            buffer.clear(kLevelCVChannel, 0, buffer.getNumSamples());
    }
};
