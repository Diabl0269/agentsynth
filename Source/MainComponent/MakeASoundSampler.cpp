#include "MainComponent/MakeASoundSampler.h"

#include "Modules/SamplerModule.h"
#include <algorithm>
#include <cmath>

namespace synth::makeasound {

namespace {
constexpr int kBlock = 512;
constexpr float kGrainScanPercent = 100.0f; // the grain cloud walks through the sound at the speed it was played
constexpr int kNoteVelocity = 100;

void setParam(SamplerModule& module, const juce::String& id, float value) {
    if (auto* param = findParameterByID(&module, id))
        param->setValueNotifyingHost(param->convertTo0to1(value));
}

bool configureLooped(SamplerModule& sampler, const juce::File& wav) {
    if (!sampler.loadInstrumentFromFiles(juce::StringArray(wav.getFullPathName())))
        return false;
    auto regions = sampler.getInstrumentRegions();
    for (auto& region : regions) {
        region.loKey = 0;
        region.hiKey = 127;
        region.rootKey = kRootKey;
        region.loop = synth::sampler::RegionSpec::Loop::Continuous;
        region.loopStart = -1; // the whole file
        region.loopEnd = -1;
    }
    return sampler.editInstrumentRegions(regions);
}
} // namespace

bool configureSampler(SamplerModule& sampler, const juce::File& wav, Kind kind) {
    if (kind == Kind::Looped)
        return configureLooped(sampler, wav);
    if (kind != Kind::Grains || !sampler.loadSampleFile(wav))
        return false;
    setParam(sampler, "playMode", (float)SamplerModule::kModeGranular);
    setParam(sampler, "scan", kGrainScanPercent);
    return true;
}

juce::String title(Kind kind) {
    switch (kind) {
    case Kind::Grains:
        return "Play as grains";
    case Kind::Looped:
        return "Looped instrument";
    case Kind::Slices:
        return "Cut into slices";
    case Kind::NewClip:
        return "New audio clip";
    }
    return {};
}

juce::String trackNameSuffix(Kind kind) {
    switch (kind) {
    case Kind::Grains:
        return "grains";
    case Kind::Looped:
        return "loop";
    case Kind::Slices:
        return "slices";
    case Kind::NewClip:
        return "audio";
    }
    return {};
}

juce::AudioBuffer<float> renderNotes(const juce::File& wav, Kind kind, const std::vector<int>& pitches,
                                     double sampleRate, double holdSeconds, double tailSeconds) {
    if (pitches.empty() || sampleRate <= 0.0)
        return {};
    SamplerModule sampler;
    sampler.prepareToPlay(sampleRate, kBlock);
    if (!configureSampler(sampler, wav, kind))
        return {};

    const int hold = (int)std::llround(holdSeconds * sampleRate);
    const int slot = hold + (int)std::llround(tailSeconds * sampleRate);
    const int total = slot * (int)pitches.size();
    juce::AudioBuffer<float> out(2, total);
    out.clear();
    for (int start = 0; start < total; start += kBlock) {
        const int n = std::min(kBlock, total - start);
        juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kBlock);
        block.clear();
        juce::MidiBuffer midi;
        for (int i = 0; i < (int)pitches.size(); ++i) {
            const int on = i * slot;
            const int off = on + hold;
            if (on >= start && on < start + n)
                midi.addEvent(juce::MidiMessage::noteOn(1, pitches[(size_t)i], (juce::uint8)kNoteVelocity), on - start);
            if (off >= start && off < start + n)
                midi.addEvent(juce::MidiMessage::noteOff(1, pitches[(size_t)i]), off - start);
        }
        sampler.processBlock(block, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom(ch, start, block, ch, 0, n);
    }
    return out;
}

} // namespace synth::makeasound
