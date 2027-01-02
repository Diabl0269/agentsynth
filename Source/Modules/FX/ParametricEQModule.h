#pragma once

#include "Modules/FX/ParametricEQ/ParametricEQBandTypes.h"
#include "Modules/FX/ParametricEQ/ParametricEQSoloBank.h"
#include "Modules/FX/ParametricEQ/ParametricEQSuggestedBand.h"
#include "Modules/ModuleBase.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <juce_dsp/juce_dsp.h>
#include <memory>
#include <vector>

namespace synth::eq {
class EqPreview;
class EqDynamics;
} // namespace synth::eq

/** Parametric EQ with 24 fixed band slots, each with its own type and (for cuts) slope.
 *
 *  Slots 1-4 are the original four bands (Low Shelf, Bell, Bell, High Shelf by default, each with its own home
 *  frequency); slots 5-24 are added on demand. Every slot is shown on every surface and has a Type and a Slope.
 *  Every band starts off, so a fresh EQ is a straight wire. Saved ids, the append order of the
 *  parameters and the slope set: docs/modules/fx-modules.md#parametric-eq-module.
 */
class ParametricEQModule
    : public ModuleBase
    , private juce::AudioProcessorParameter::Listener {
public:
    using BandType = synth::eq::BandType;

    static constexpr int kMaxBands = 24;
    /** The original four slots: they keep their default types and home frequencies, their jacks and the 1-4 keys. */
    static constexpr int kOriginalBands = 4;
    static constexpr int kMaxStages = synth::eq::kMaxStages;
    static constexpr float kMaxGainDb = 24.0f;
    static constexpr float kMinFreq = 20.0f;
    static constexpr float kMaxFreq = 20000.0f;
    static constexpr float kMinQ = 0.1f;
    static constexpr float kMaxQ = 10.0f;
    /** Q = 1/sqrt(2): maximally flat. */
    static constexpr float kDefaultQ = 0.70710678f;
    static constexpr int kMixCvChannel = 15;
    static constexpr int kPanCvChannel = 16;
    /** Bands 5-24 each own three raw CV channels (Freq, Gain, Q) from here on, reached only through their knobs. */
    static constexpr int kFirstBandCvChannel = 17;
    static constexpr int kBandCvFields = 3;
    /** Eight stereo keys, raw: Key 1 L, Key 1 R, Key 2 L, ... */
    static constexpr int kFirstKeyChannel = kFirstBandCvChannel + (kMaxBands - kOriginalBands) * kBandCvFields;
    static constexpr int kNumKeys = 8;
    static constexpr int kTotalInputChannels = kFirstKeyChannel + kNumKeys * 2;
    /** A channel with no jack of its own on the card maps to this plus its raw number, past every jack. */
    static constexpr int kUndrawnJackBase = 64;
    /** Raw CV channel of band `band`'s Freq (field 0), Gain (1) or Q (2): the original four keep their old channels. */
    static int bandCvChannel(int band, int field) noexcept;

    /** Resolved (post-CV) settings of one band: what the visualiser draws. */
    struct BandSnapshot {
        BandType type = BandType::Peak;
        bool enabled = false;
        /** True while the band has a chip: it is on, or switched off and kept (setBandSwitchedOff). */
        bool shown = false;
        float freqHz = 1000.0f;
        float gainDb = 0.0f;
        float q = kDefaultQ;
        int slopeDbPerOct = synth::eq::kSlopesDbPerOct[synth::eq::kDefaultSlopeIndex];
    };
    using BandSnapshots = std::array<BandSnapshot, kMaxBands>;

    /** What a dynamic band is doing right now. */
    struct BandLiveState {
        /** The gain being played; a band that is not moving reads its Gain. */
        float gainNowDb = 0.0f;
        /** The level it listens to, on the scale of its Threshold; -100 while it is not listening. */
        float levelDb = -100.0f;
    };

    ParametricEQModule();
    ~ParametricEQModule() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::String getInputPortLabel(int i) const override;
    juce::String getOutputPortLabel(int i) const override { return stereoOutputLabel(i); }
    int getVisibleInputPortCount() const override;
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    LogicalPort mapInputChannel(int raw) const override;
    int sidechainKeyIndexOf(int raw) const override;
    /** The keys that have jacks, bit n = Key n + 1: every wired one, the lowest free one, and always Key 1. */
    juce::uint32 getShownKeys() const noexcept;
    bool hasStereoAudioInputPair() const override { return true; }
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }
    std::vector<ModulationTarget> getModulationTargets() const override;
    float cvForModulatedValue(const juce::RangedAudioParameter&, float base, float value) const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Filter; }
    ModuleType getModuleType() const override { return ModuleType::ParametricEQ; }

    // ---------- band model (message thread) ----------

    /** Parameter values, with a jack's CV-resolved value overlaid while that jack drives it. */
    BandSnapshots getBandSnapshots() const;
    /** Band `band` as an edit that moves it by an amount starts from: getBandSnapshots(), without what a modulated
     *  snapshot ring adds. */
    BandSnapshot getBandToEdit(int band) const;
    /** A hand on the band's Freq, Gain and Q until the handle is let go (see holdParameter); hold a band once. */
    std::shared_ptr<void> holdBand(int band);
    bool isBandEnabled(int band) const { return isValidBand(band) && bands[(size_t)band].on->get(); }
    /** True while band `band` is on or switched off and kept; false for a free slot. */
    bool isBandShown(int band) const;
    int getEnabledBandCount() const;
    BandType getBandType(int band) const;
    int getBandSlope(int band) const;

    // Setters take real-world units and notify the host; an out-of-range band is ignored.
    /** On, or off as a deletion: either way the band is no longer kept (true plays it, false frees its slot). Any other
     *  write of a band's On parameter to off (automation, MIDI, a patch) keeps the band, as setBandSwitchedOff does. */
    void setBandEnabled(int band, bool enabled);
    /** Off but kept: the band stays shown (dimmed) with its settings and its slot is not reused. */
    void setBandSwitchedOff(int band);
    void setBandFreq(int band, float freqHz);
    void setBandGain(int band, float gainDb);
    void setBandQ(int band, float q);
    void setBandType(int band, BandType type);
    /** `slopeDbPerOct` snaps to the nearest listed slope. */
    void setBandSlope(int band, int slopeDbPerOct);

    /** The free slot (1-4) a new curve point at `freqHz` takes, or -1 when all four are taken. */
    int findBandForNewPoint(float freqHz) const;
    /** The lowest slot of all 24 that is free (not shown), or -1 when every slot is taken. */
    int findFreeBand() const;
    /** Turns the lowest free slot on at `freqHz` as `type` (gain 0, default Q); returns it, or -1. */
    int addBand(float freqHz, BandType type);

    // ---------- dynamic bands ----------

    /** False for a cut, a Notch or a Band Pass: such a band keeps its dynamic settings but they do nothing. */
    bool canBandBeDynamic(int band) const;
    bool isBandDynamic(int band) const;
    /** The key band `band` listens to (0 = Key 1), or -1 for this EQ's own sound. */
    int getBandKey(int band) const;
    /** A dynamic setting (threshold, ratio...) of a band whose Dynamic is off. */
    bool isParameterIdle(const juce::String& paramId) const override;
    void setBandKey(int band, int key);
    /** True while the band's key has no cable, so it listens to this EQ's own sound instead. Any thread. */
    bool isBandSourceMissing(int band) const;
    /** Any thread, lock-free. */
    BandLiveState getBandLiveState(int band) const;
    /** Every dynamic setting of a band back to its default: for a slot about to be reused. */
    void resetBandDynamics(int band);
    void copyBandDynamics(int fromBand, int toBand);
    /** Who plugged a key when a source was picked from a list; an empty uuid means a cable the user made, or none. */
    struct PickedKey {
        juce::String sourceUuid;
        /** The source's name when it was picked, to name it once it is gone. */
        juce::String sourceName;
    };
    PickedKey getPickedKey(int key) const;
    void setPickedKey(int key, const PickedKey& picked);

    // ---------- auditions (any thread; not saved) ----------
    // A solo and "hear what it listens to" replace each other. Bands are given as bits: bit n is band n.

    static constexpr std::uint32_t kAllBands = (1u << kMaxBands) - 1u;
    static constexpr std::uint32_t bandBit(int band) noexcept { return isValidBand(band) ? 1u << band : 0u; }

    /** Plays only the regions of `bands` that are on; no band clears the audition. */
    void setSoloBands(std::uint32_t bands) { audition.store(bands & kAllBands, std::memory_order_relaxed); }
    /** The one-band case; an invalid band clears the audition. */
    void setSoloBand(int band) { setSoloBands(bandBit(band)); }
    void clearSolo() { setSoloBands(0); }
    std::uint32_t getSoloBands() const noexcept {
        const auto now = audition.load(std::memory_order_relaxed);
        return isListening(now) ? 0u : now;
    }
    bool isBandSoloed(int band) const noexcept { return (getSoloBands() & bandBit(band)) != 0; }
    /** The lowest soloed band, or -1. */
    int getSoloBand() const noexcept {
        const auto now = getSoloBands();
        return now == 0 ? -1 : std::countr_zero(now);
    }
    /** Plays what band `band` listens to, through its detector's filter; an invalid band clears the audition. */
    void setKeyListenBand(int band) {
        audition.store(isValidBand(band) ? kListenFlag | (std::uint32_t)band : 0u, std::memory_order_relaxed);
    }
    int getKeyListenBand() const noexcept {
        const auto now = audition.load(std::memory_order_relaxed);
        return isListening(now) ? listenedBand(now) : -1;
    }

    // ---------- trying a suggestion (message thread; not saved, not undone) ----------

    /** Plays suggested bands after the EQ's own, their gains scaled by `amount`; false while another owner's play. */
    bool setPreview(const void* owner, const std::vector<synth::eq::EqSuggestedBand>& bands, float amount);
    void clearPreview(const void* owner);
    bool isPreviewShowing() const noexcept;

    /** The bands switched off but kept, {"keptOff": [band numbers]}, and the picked keys, {"pickedKeys": [{"key",
     *  "source", "name"}]}; void when there are neither. */
    juce::var getExtraState() const override;
    /** Trusted only: a void or unknown state keeps no band and no picked key. */
    void setExtraState(const juce::var& state) override;

    float getOutputGainDb() const { return outputGainParam->get(); }
    double getLastSampleRate() const { return lastSampleRate; }

    /** The type slot `index` starts as: 0 Low Shelf, 3 High Shelf, every other slot Bell. */
    static BandType bandTypeFor(int index) noexcept;
    /** Row label / on-off toggle text for slot `index`, e.g. "1 Low Shelf". */
    static juce::String rowLabelFor(int index);
    /** Home frequency of slot `index`: its default, and what findBandForNewPoint ranks against. */
    static float defaultFreqFor(int index) noexcept;

    // ---------- pure static helpers ----------

    /** Analog magnitude in dB of one band at `freq`, every stage included. */
    static float
    bandMagnitudeDb(BandType type, float centreHz, float gainDb, float q, float freq,
                    int slopeDbPerOct = synth::eq::kSlopesDbPerOct[synth::eq::kDefaultSlopeIndex]) noexcept;
    /** Enabled bands plus the output trim, in dB, at `freq`. */
    static float responseDb(const BandSnapshots& bands, float outputGainDb, float freq) noexcept;
    /** One band's first stage into `dest[0..4]`, normalised as juce::dsp::IIR::Coefficients stores it. */
    static void writeBiquad(BandType type, float centreHz, float gainDb, float q, double sampleRate,
                            float* dest) noexcept;
    /** cv +1 sweeps to 20 kHz, -1 to 20 Hz, exponentially. */
    static float applyFreqCV(float base, float cv) noexcept;
    /** cv maps linearly onto +/-24 dB, added to the knob. */
    static float applyGainCV(float baseDb, float cv) noexcept;

private:
    static constexpr int kNumAudioChannels = 2;
    static constexpr int kNumCvInputs = 15;
    static constexpr int kNumBellBands = 2;
    static constexpr int kBellBandIndex[kNumBellBands] = {1, 2};

    using Coefs = juce::dsp::IIR::Coefficients<float>;
    using Filter = juce::dsp::IIR::Filter<float>;
    using FreqSmoother = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;
    using GainSmoother = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;

    struct BandParams {
        juce::AudioParameterBool* on = nullptr;
        juce::AudioParameterFloat* freq = nullptr;
        juce::AudioParameterFloat* gain = nullptr;
        juce::AudioParameterFloat* q = nullptr;
        juce::AudioParameterChoice* type = nullptr;
        juce::AudioParameterChoice* slope = nullptr;
        juce::AudioParameterBool* dyn = nullptr;
        juce::AudioParameterFloat* start = nullptr;
        juce::AudioParameterFloat* threshold = nullptr;
        juce::AudioParameterFloat* ratio = nullptr;
        juce::AudioParameterFloat* attack = nullptr;
        juce::AudioParameterFloat* release = nullptr;
        juce::AudioParameterChoice* when = nullptr;
        juce::AudioParameterChoice* listen = nullptr;
        juce::AudioParameterChoice* listenRange = nullptr;
        juce::AudioParameterFloat* keyFreq = nullptr;
        juce::AudioParameterFloat* keyQ = nullptr;

        std::array<juce::RangedAudioParameter*, 11> dynamics() const;
    };

    static constexpr bool isValidBand(int band) noexcept { return band >= 0 && band < kMaxBands; }
    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int, bool) override {}
    void addBandParameters(int band);
    void addTypeAndSlopeParameters(int band);
    void addDynamicsParameters(int band);
    BandType typeOf(int band) const noexcept;
    int slopeOf(int band) const noexcept;
    static float readCV(const juce::AudioBuffer<float>& buffer, int channel, int numSamples) noexcept;
    void readTargetsAndCV(const juce::AudioBuffer<float>& buffer, int numSamples);
    int ownJackCount() const; // without the Snap jacks
    /** `numSamples` is the block about to be rendered; 0 settles every band on its settings. */
    void updateCoefficients(int numSamples);
    void updateDynamicBand(int band, float freqHz, float gainDb, float q, bool justOn, int numSamples) noexcept;
    void updateSoloCoefficients(const float* freq, const float* q);
    /** The raw channel of the left leg band `band` listens to, 0 for the EQ's own input. */
    int listenChannelOf(int band) const noexcept;
    std::uint32_t requestedAudition() const noexcept;
    void copyAuditioned(int set, std::uint32_t which, const juce::AudioBuffer<float>& buffer, int numAudioCh, int start,
                        int numSamples);
    void renderBands(juce::AudioBuffer<float>& buffer, int numAudioCh, int start, int numSamples);
    void restDynamics() noexcept;
    void filterRange(juce::AudioBuffer<float>& buffer, int numAudioCh, int start, int numSamples);
    /** True while an export or a host's offline render runs: then neither a solo nor a preview may sound. */
    bool areAuditionsSuspended() const noexcept;
    void dropAuditions() noexcept;
    void moveSmoothers(int numSamples) noexcept;
    void renderSoloed(juce::AudioBuffer<float>& buffer, int numAudioCh, int numSamples);

    // [channel][band][stage]; coefficients are shared by both channels (state lives in the Filter).
    std::array<std::array<std::array<Filter, kMaxStages>, kMaxBands>, kNumAudioChannels> filters;
    std::array<std::array<Coefs::Ptr, kMaxStages>, kMaxBands> coefficients;
    std::array<int, kMaxBands> activeStages{};
    // Two solo filter sets (A/B): a change of what is soloed cross-fades from the audible set to the other one, so the
    // output never passes through the EQ in between.
    std::array<synth::eq::SoloBank, 2> soloBanks;
    std::array<juce::AudioBuffer<float>, 2> soloScratch;
    /** An audition: 0 nothing, the soloed bands as bits, or kListenFlag with one band number (bits 0-7). */
    static constexpr std::uint32_t kListenFlag = 1u << 31;
    static constexpr int kListenChannelShift = 8;
    static bool isListening(std::uint32_t which) noexcept { return (which & kListenFlag) != 0; }
    static int listenedBand(std::uint32_t which) noexcept { return (int)(which & 0xffu); }
    /** The filters of a SoloBank that `which` plays: one per soloed band, or the first for what a band listens to. */
    static std::uint32_t bankSlots(std::uint32_t which) noexcept { return isListening(which) ? 1u : which; }
    /** What the user asked for. */
    std::atomic<std::uint32_t> audition{0};
    /** What the audible solo filters are designed for (audio thread only); starts and ends only while soloMix is at 0.
     *  "What band b listens to" also holds the raw channel it comes from, so a change of source cross-fades too. */
    std::uint32_t appliedSolo = 0;
    /** The solo filter set designed for `appliedSolo` (audio thread only). */
    int soloSet = 0;
    /** True while a cross-fade runs from `soloSet` to the other set, designed for `fadeTo`. */
    bool soloFading = false;
    std::uint32_t fadeTo = 0;
    /** 0 = `soloSet`, 1 = the other set; only ramps during a band-to-band switch. */
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> soloBlend{0.0f};
    /** 0 = the EQ output, 1 = the soloed band-pass: the solo cross-fades instead of switching. */
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> soloMix{0.0f};
    static constexpr double kSoloFadeSeconds = 0.015;
    /** This block belongs to an export (audio thread only). */
    bool auditionsOff = false;
    /** Made with the module and never replaced; behind a pointer so this widely included header stays light. */
    const std::unique_ptr<synth::eq::EqPreview> preview;
    const std::unique_ptr<synth::eq::EqDynamics> dynamics;

    double lastSampleRate = 44100.0;

    std::array<FreqSmoother, kMaxBands> smoothedFreq{};
    std::array<GainSmoother, kMaxBands> smoothedGain{};
    std::array<FreqSmoother, kMaxBands> smoothedQ{};
    GainSmoother smoothedOutputGain{1.0f};

    std::array<BandParams, kMaxBands> bands{};
    std::array<std::atomic<bool>, kMaxBands> kept{};
    std::array<PickedKey, kNumKeys> pickedKeys; // message thread only
    std::array<std::atomic<bool>, kMaxBands> wasOn{};
    juce::AudioParameterFloat* outputGainParam = nullptr;

    // Written by the audio thread each block, read by getBandSnapshots on the message thread.
    std::array<std::atomic<float>, kMaxBands> resolvedFreq{};
    std::array<std::atomic<float>, kMaxBands> resolvedGain{};
    std::array<std::atomic<float>, kMaxBands> resolvedQ{};
    std::array<std::atomic<bool>, kMaxBands> freqCVActive{};
    std::array<std::atomic<bool>, kMaxBands> gainCVActive{};
    std::array<std::atomic<bool>, kMaxBands> qCVActive{};

    JUCE_DECLARE_WEAK_REFERENCEABLE(ParametricEQModule)
};
