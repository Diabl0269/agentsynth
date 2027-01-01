// MultibandCompressorModule.cpp -- the Multiband Compressor's parameters, jacks, gain law and band times.
// The render is MultibandCompressorProcess.cpp. docs/modules/fx-modules.md#multiband-compressor-module.
#include "Modules/FX/MultibandCompressorModule.h"
#include "Modules/ParameterText.h"
#include <algorithm>
#include <cmath>

namespace {

juce::NormalisableRange<float> frequencyRange(float lo, float hi, float centre) {
    juce::NormalisableRange<float> range(lo, hi);
    range.setSkewForCentre(centre);
    return range;
}

// Base detector times per band at Time 100%: the low band moves slowest so a bass cycle is not chopped, the mid and
// high bands are fast, which is the dense, buzzing grain of this kind of compressor.
constexpr std::array<float, 3> kBaseAttackMs{2.0f, 0.5f, 0.3f};
constexpr std::array<float, 3> kBaseReleaseMs{60.0f, 30.0f, 20.0f};

} // namespace

MultibandCompressorModule::MultibandCompressorModule()
    : ModuleBase("Multiband Compressor", kNumInputChannels, 2, synth::WithSnapshots{}) {
    // Depth blends the whole band processing (both directions and the band gains) in from none to all of it.
    addParameter(depthParam = synth::newFractionParameter("depth", "Depth", 1.0f));
    juce::NormalisableRange<float> timeRange(0.1f, 10.0f);
    timeRange.setSkewForCentre(1.0f);
    addParameter(timeParam = new juce::AudioParameterFloat("time", "Time", timeRange, 1.0f,
                                                           synth::multiplierPercentAttributes()));
    addParameter(thresholdParam = new juce::AudioParameterFloat("threshold", "Threshold",
                                                                juce::NormalisableRange<float>(-60.0f, 0.0f), -24.0f,
                                                                synth::decibelsAttributes()));
    addParameter(upwardParam = synth::newFractionParameter("upward", "Upward", 0.5f));
    addParameter(downwardParam = synth::newFractionParameter("downward", "Downward", 0.8f));
    addParameter(lowSplitParam =
                     new juce::AudioParameterFloat("lowSplit", "Low Split", frequencyRange(40.0f, 1000.0f, 200.0f),
                                                   120.0f, synth::frequencyAttributes()));
    addParameter(highSplitParam = new juce::AudioParameterFloat("highSplit", "High Split",
                                                                frequencyRange(1000.0f, 12000.0f, 3000.0f), 2500.0f,
                                                                synth::frequencyAttributes()));
    const char* gainIds[kNumBands] = {"lowGain", "midGain", "highGain"};
    const char* gainNames[kNumBands] = {"Low Gain", "Mid Gain", "High Gain"};
    for (int b = 0; b < kNumBands; ++b)
        addParameter(bandGainParams[(size_t)b] = new juce::AudioParameterFloat(
                         gainIds[b], gainNames[b], juce::NormalisableRange<float>(-24.0f, 24.0f), 0.0f,
                         synth::decibelsAttributes()));
    addOutputLevelParameter(1.0f, kLevelCvChannel);
    addMuteParameter();
    addPanParameter(kPanCvChannel);
    addSnapshotParameters();
}

juce::String MultibandCompressorModule::getInputPortLabel(int i) const {
    if (const auto snap = snapInputLabel(i, ownJackCount()))
        return *snap;
    const juce::String cv[] = {"Depth", "Time", "Threshold"};
    const juce::String appended[] = {"Upward",   "Downward",  "Low Split", "High Split", "Low Gain",
                                     "Mid Gain", "High Gain", "Level",     "Pan"};
    const int extra = i - stereoVisibleInputCount(kNumCvInputs);
    if (extra >= 0 && extra < (int)std::size(appended))
        return appended[extra];
    return stereoInputLabel(i, kNumCvInputs, cv);
}

int MultibandCompressorModule::ownJackCount() const {
    return stereoVisibleInputCount(kNumCvInputs) + (kNumInputChannels - kUpwardCvChannel);
}

int MultibandCompressorModule::getVisibleInputPortCount() const { return ownJackCount() + snapJackCount(); }

LogicalPort MultibandCompressorModule::mapInputChannel(int raw) const {
    if (const auto snap = snapInputPort(raw, ownJackCount()))
        return *snap;
    if (raw < kUpwardCvChannel)
        return mapStereoPairInput(raw, kNumCvInputs);
    LogicalPort p;
    p.visibleJackIndex = stereoVisibleInputCount(kNumCvInputs) + raw - kUpwardCvChannel;
    p.role = PortRole::ModCV;
    p.isPolyGroupHead = true;
    p.polyVoiceSpan = 1;
    return p;
}

// Depth, Time and Threshold have gutter jacks; the rest are reached through their knobs, like the Compressor's Mix.
std::vector<ModulationTarget> MultibandCompressorModule::getModulationTargets() const {
    return withSnapTargets({{"Depth", 2, "depth"},
                            {"Time", 3, "time"},
                            {"Threshold", 4, "threshold"},
                            {"Upward", kUpwardCvChannel, "upward", true},
                            {"Downward", kDownwardCvChannel, "downward", true},
                            {"Low Split", kLowSplitCvChannel, "lowSplit", true},
                            {"High Split", kHighSplitCvChannel, "highSplit", true},
                            {"Low Gain", kLowGainCvChannel, "lowGain", true},
                            {"Mid Gain", kLowGainCvChannel + 1, "midGain", true},
                            {"High Gain", kLowGainCvChannel + 2, "highGain", true},
                            {"Level", kLevelCvChannel, "outputLevel", true},
                            {"Pan", kPanCvChannel, "pan", true}});
}

float MultibandCompressorModule::getGainReductionDb() const {
    float deepest = 0.0f;
    for (int b = 0; b < kNumBands; ++b)
        deepest = std::max(deepest, meters.cut(b));
    return deepest;
}

const char* MultibandCompressorModule::getMeterBandName(int band) const {
    static const char* names[kNumBands] = {"Low", "Mid", "High"};
    return band >= 0 && band < kNumBands ? names[band] : "";
}

// One pivot for both directions: everything below Threshold is lifted toward it by `upward` (0 = untouched,
// 1 = all the way), everything above is pulled down toward it by `downward`. A shared pivot is what makes every band
// settle near one level, the dense sound this module is for; the lift cap keeps a fading tail from rising without
// limit.
float MultibandCompressorModule::bandGainDb(float levelDb, float thresholdDb, float upward, float downward) noexcept {
    const float distance = thresholdDb - levelDb;
    if (distance > 0.0f)
        return std::min(upward * distance, kMaxLiftDb);
    return downward * distance;
}

float MultibandCompressorModule::attackMs(int band, float time) noexcept {
    return std::max(0.01f, kBaseAttackMs[(size_t)juce::jlimit(0, kNumBands - 1, band)] * time);
}

float MultibandCompressorModule::releaseMs(int band, float time) noexcept {
    return std::max(0.5f, kBaseReleaseMs[(size_t)juce::jlimit(0, kNumBands - 1, band)] * time);
}
