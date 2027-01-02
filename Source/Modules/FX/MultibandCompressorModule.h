#pragma once

#include "Modules/BandMeterSource.h"
#include "Modules/FX/MultibandCompressor/MultibandCrossover.h"
#include "Modules/GainReductionMeterSource.h"
#include "Modules/ModuleBase.h"
#include <array>

/** Three-band upward + downward compressor (the "OTT" sound): splits the input at Low Split and High Split, pulls each
 *  band toward Threshold from both sides, and blends the result in by Depth. Depth 0 is the plain band sum (flat).
 *  Spec, gain law and defaults: docs/modules/fx-modules.md#multiband-compressor-module.
 */
class MultibandCompressorModule
    : public ModuleBase
    , public GainReductionMeterSource
    , public BandMeterSource {
public:
    static constexpr int kNumBands = 3;
    static constexpr int kNumCvInputs = 3; // Depth, Time, Threshold: gutter jacks after the audio pair
    static constexpr int kUpwardCvChannel = 2 + kNumCvInputs;
    static constexpr int kDownwardCvChannel = kUpwardCvChannel + 1;
    static constexpr int kLowSplitCvChannel = kDownwardCvChannel + 1;
    static constexpr int kHighSplitCvChannel = kLowSplitCvChannel + 1;
    static constexpr int kLowGainCvChannel = kHighSplitCvChannel + 1; // then Mid Gain, High Gain
    static constexpr int kLevelCvChannel = kLowGainCvChannel + kNumBands;
    static constexpr int kPanCvChannel = kLevelCvChannel + 1;
    static constexpr int kNumInputChannels = kPanCvChannel + 1;
    /** The most a band is ever turned up, so a near-silent tail is lifted but never without limit. */
    static constexpr float kMaxLiftDb = 36.0f;

    MultibandCompressorModule();

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    juce::String getInputPortLabel(int i) const override;
    juce::String getOutputPortLabel(int i) const override { return stereoOutputLabel(i); }
    int getVisibleInputPortCount() const override;
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    LogicalPort mapInputChannel(int raw) const override;
    bool hasStereoAudioInputPair() const override { return true; }
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }
    std::vector<ModulationTarget> getModulationTargets() const override;

    float getGainReductionDb() const override;
    int getNumMeterBands() const override { return kNumBands; }
    const char* getMeterBandName(int band) const override;
    float getBandCutDb(int band) const override { return meters.cut(band); }
    float getBandLiftDb(int band) const override { return meters.lift(band); }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::MultibandCompressor; }

    /** The static gain law in decibels for a band whose detector reads `levelDb`: lifted toward `thresholdDb` by
     *  `upward` (capped at kMaxLiftDb) below it, pulled down toward it by `downward` above it. Pure; unit-tested. */
    static float bandGainDb(float levelDb, float thresholdDb, float upward, float downward) noexcept;

    /** The attack and release of `band` (0 = Low) at Time `time` (1 = the base times), in milliseconds. */
    static float attackMs(int band, float time) noexcept;
    static float releaseMs(int band, float time) noexcept;

private:
    int ownJackCount() const; // without the Snap jacks
    struct Controls;
    Controls readBlockControls(const juce::AudioBuffer<float>& buffer);
    void updateCrossover(float lowHz, float highHz) noexcept;
    void setBandTimes(float time) noexcept;
    void renderBands(juce::AudioBuffer<float>& buffer, const Controls& controls, int numSamples) noexcept;
    void resetDsp() noexcept;

    juce::AudioParameterFloat* depthParam = nullptr;
    juce::AudioParameterFloat* timeParam = nullptr;
    juce::AudioParameterFloat* thresholdParam = nullptr;
    juce::AudioParameterFloat* upwardParam = nullptr;
    juce::AudioParameterFloat* downwardParam = nullptr;
    juce::AudioParameterFloat* lowSplitParam = nullptr;
    juce::AudioParameterFloat* highSplitParam = nullptr;
    std::array<juce::AudioParameterFloat*, kNumBands> bandGainParams{};

    using Linear = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>;
    using Multiplicative = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;
    Linear smoothedDepth, smoothedThreshold, smoothedUpward, smoothedDownward;
    std::array<Linear, kNumBands> smoothedBandGain;
    Multiplicative smoothedLowSplit{120.0f}, smoothedHighSplit{2500.0f};

    synth::multiband::CrossoverCoefficients lowSplitCoefficients, highSplitCoefficients;
    std::array<synth::multiband::CrossoverLegState, 2> legs;
    std::array<float, kNumBands> envelope{};
    std::array<int, kNumBands> wakeSamplesLeft{}; // > 0 while a band that woke from rest uses the fast attack
    std::array<int, kNumBands> restSamples{};     // how long each band has sat at rest, in samples
    std::array<float, kNumBands> attackCoefficient{}, releaseCoefficient{};
    std::array<float, kNumBands> wakeAttackCoefficient{};
    double sampleRate_ = 44100.0;
    synth::BandMeters meters;
};
