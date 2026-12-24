// ModulationCvLawTests.cpp -- ModuleBase::cvForModulatedValue against what each module does with that CV: a knob at
// `base` with the returned CV on its input must behave like the knob at the wanted value. Filter cutoff and EQ band
// frequency are read back from the module; the rest of the factory is compared by rendering.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/FilterModule.h"
#include "Modules/ModuleBase.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

juce::RangedAudioParameter* parameter(juce::AudioProcessor& module, const juce::String& id) {
    for (auto* p : module.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            return ranged;
    return nullptr;
}

void set(juce::RangedAudioParameter& param, float value) { param.setValueNotifyingHost(param.convertTo0to1(value)); }

float valueOf(const juce::RangedAudioParameter& param) { return param.convertFrom0to1(param.getValue()); }

// Runs `blocks` blocks of silence with a constant CV on one input channel.
void run(ModuleBase& module, int channel, float cv, int blocks = 20) {
    const int channels = juce::jmax(module.getTotalNumInputChannels(), module.getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer(channels, kBlock);
    juce::MidiBuffer midi;
    for (int i = 0; i < blocks; ++i) {
        buffer.clear();
        juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), cv, kBlock);
        module.processBlock(buffer, midi);
    }
}

int channelOf(ModuleBase& module, const juce::String& paramId) {
    for (const auto& target : module.getModulationTargets())
        if (target.paramId == paramId)
            return target.channelIndex;
    return -1;
}

} // namespace

// Regression test for FRO3251: the Filter's cutoff sweeps exponentially, not along the knob's travel.
TEST(ModulationCvLaw, TheFilterReachesTheWantedCutoffInEveryTypeAndInPoly) {
    FilterModule probe;
    const int types = dynamic_cast<juce::AudioParameterChoice*>(parameter(probe, "filterType"))->choices.size();
    for (const bool poly : {false, true})
        for (int type = 0; type < types; ++type)
            for (const auto& [base, wanted] : {std::pair{260.0f, 5600.0f}, std::pair{4000.0f, 300.0f}}) {
                FilterModule filter;
                set(*parameter(filter, "poly"), poly ? 1.0f : 0.0f);
                set(*parameter(filter, "filterType"), (float)type);
                set(*parameter(filter, "keyTrack"), 0.0f);
                auto& cutoff = *parameter(filter, "cutoff");
                set(cutoff, base);
                filter.prepareToPlay(kRate, kBlock);
                const float cv = filter.cvForModulatedValue(cutoff, base, wanted);
                run(filter, channelOf(filter, "cutoff"), cv);
                EXPECT_NEAR(filter.getCurrentCutoff(), wanted, wanted * 0.01f)
                    << "poly " << poly << " type " << type << " " << base << " -> " << wanted;
            }
}

// Regression test for FRO3251: the EQ's bell bands sweep their frequency and gain by their own laws.
TEST(ModulationCvLaw, TheEqBellBandsReachTheWantedFrequencyAndGain) {
    for (const int band : {1, 2}) { // the two bell bands
        ParametricEQModule eq;
        const auto targets = eq.getModulationTargets();
        eq.setBandEnabled(band, true);
        eq.prepareToPlay(kRate, kBlock);
        const int freqChannel = ParametricEQModule::bandCvChannel(band, 0);
        const int gainChannel = ParametricEQModule::bandCvChannel(band, 1);
        juce::RangedAudioParameter* freq = nullptr;
        juce::RangedAudioParameter* gain = nullptr;
        for (const auto& target : targets) {
            if (target.channelIndex == freqChannel)
                freq = parameter(eq, target.paramId);
            if (target.channelIndex == gainChannel)
                gain = parameter(eq, target.paramId);
        }
        ASSERT_NE(freq, nullptr);
        ASSERT_NE(gain, nullptr);
        set(*freq, 300.0f);
        set(*gain, -6.0f);

        run(eq, freqChannel, eq.cvForModulatedValue(*freq, valueOf(*freq), 6000.0f));
        EXPECT_NEAR(eq.getBandSnapshots()[(size_t)band].freqHz, 6000.0f, 60.0f) << "band " << band;
        run(eq, gainChannel, eq.cvForModulatedValue(*gain, valueOf(*gain), 9.0f));
        EXPECT_NEAR(eq.getBandSnapshots()[(size_t)band].gainDb, 9.0f, 0.1f) << "band " << band;
    }
}

namespace {

// The last blocks a fresh `type` renders with `paramId` set to `knob` and `cv` on the jack at `channel`, with a tone on
// its first two inputs and one held note.
std::vector<float> render(const juce::String& type, const juce::String& paramId, float knob, int channel, float cv) {
    auto processor = synth::AIStateMapper::createModule(type);
    auto* module = dynamic_cast<ModuleBase*>(processor.get());
    set(*parameter(*module, paramId), knob);
    module->prepareToPlay(kRate, kBlock);
    const int channels = juce::jmax(module->getTotalNumInputChannels(), module->getTotalNumOutputChannels(), 1);
    juce::AudioBuffer<float> buffer(channels, kBlock);
    std::vector<float> out;
    constexpr int kBlocks = 24;
    for (int block = 0; block < kBlocks; ++block) {
        juce::MidiBuffer midi;
        if (block == 1) // after the CV has been read once: a hit takes the values of the block before
            midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.8f), 0);
        buffer.clear();
        for (int ch = 0; ch < juce::jmin(2, channels); ++ch)
            for (int i = 0; i < kBlock; ++i)
                buffer.setSample(ch, i, 0.6f * std::sin((float)(block * kBlock + i) * 0.031f));
        juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), cv, kBlock);
        module->processBlock(buffer, midi);
        if (block >= kBlocks - 4)
            for (int ch = 0; ch < module->getTotalNumOutputChannels(); ++ch)
                out.insert(out.end(), buffer.getReadPointer(ch), buffer.getReadPointer(ch) + kBlock);
    }
    return out;
}

double distance(const std::vector<float>& a, const std::vector<float>& b) {
    double sum = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
        sum += (double)(a[i] - b[i]) * (double)(a[i] - b[i]);
    return std::sqrt(sum / (double)juce::jmax((size_t)1, a.size()));
}

} // namespace

// Every parameter-bound jack of every factory module, by ear: the knob at `base` with the CV the module asks for must
// sound like the knob at the wanted value. A jack whose move cannot be heard here (or a random output) is listed.
TEST(ModulationCvLaw, EveryFactoryJackRendersTheWantedValueFromTheReturnedCv) {
    int compared = 0;
    juce::StringArray unheard;
    for (const auto& type : synth::AIStateMapper::authorableModuleTypes()) {
        auto probe = synth::AIStateMapper::createModule(type);
        auto* module = dynamic_cast<ModuleBase*>(probe.get());
        if (module == nullptr)
            continue;
        for (const auto& target : module->getModulationTargets()) {
            const auto* bound = module->parameterForModTarget(target);
            if (bound == nullptr)
                continue;
            const juce::String id = bound->paramID, name = type + "/" + id;
            auto* param = parameter(*module, id);
            const float base = param->convertFrom0to1(0.375f);
            float wanted = param->convertFrom0to1(0.5f);
            float cv = module->cvForModulatedValue(*param, base, wanted);
            for (int i = 0; i < 6 && std::abs(cv) > 1.0f; ++i) {
                wanted = param->convertFrom0to1(param->convertTo0to1(0.5f * (base + wanted)));
                cv = module->cvForModulatedValue(*param, base, wanted);
            }
            const auto want = render(type, id, wanted, target.channelIndex, 0.0f);
            const double moved = distance(render(type, id, base, target.channelIndex, 0.0f), want);
            const double missed = distance(render(type, id, base, target.channelIndex, cv), want);
            if (moved < 1e-4 || distance(render(type, id, wanted, target.channelIndex, 0.0f), want) > 1e-6) {
                unheard.add(name);
                continue;
            }
            ++compared;
            EXPECT_LT(missed, 0.1 * moved) << name << " base " << base << " wanted " << wanted << " cv " << cv;
        }
    }
    std::printf("[ laws ] compared %d, not comparable: %s\n", compared, unheard.joinIntoString(", ").toRawUTF8());
    EXPECT_GT(compared, 40);
}
