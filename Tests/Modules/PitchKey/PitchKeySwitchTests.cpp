// PitchKeySwitchTests.cpp -- the Song key switch's parameters on each sound module: appended, off by default and after
// an old load, the own key (user scales included) through a save, and which key a block plays in.
#include "../../TestAudioHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/OscillatorModule.h"
#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Modules/SamplerModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Music/SongKey.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>

namespace ids = synth::pitch_key_ids;

namespace {

const std::vector<const char*> kIds = {ids::kSwitch, ids::kFollow, ids::kRoot, ids::kScale, ids::kCustomMask};

std::vector<std::unique_ptr<ModuleBase>> keyedModules() {
    std::vector<std::unique_ptr<ModuleBase>> modules;
    modules.push_back(std::make_unique<OscillatorModule>());
    auto wavetable = synth::AIStateMapper::createModule("Wavetable");
    modules.emplace_back(&dynamic_cast<ModuleBase&>(*wavetable.release()));
    modules.push_back(std::make_unique<SamplerModule>());
    return modules;
}

synth::PitchKeySwitch& switchOf(juce::AudioProcessor& module) {
    return *dynamic_cast<ModuleBase&>(module).getPitchKey();
}

void set(juce::AudioProcessor& module, const char* id, float plain) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}

// A user scale is stored by its notes; its name reads Custom.
bool sameNotes(const synth::MusicalScale& a, const synth::MusicalScale& b) {
    return a.rootPitchClass == b.rootPitchClass && a.mask == b.mask;
}

juce::AudioProcessor* onlyModule(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* base = dynamic_cast<ModuleBase*>(node->getProcessor());
            base != nullptr && base->getPitchKey() != nullptr)
            return node->getProcessor();
    return nullptr;
}

} // namespace

TEST(PitchKeySwitch, ItsParametersComeLastAndStartOff) {
    for (auto& module : keyedModules()) {
        // The snapshots' own go after them: those are the last each constructor adds.
        juce::StringArray last;
        for (auto* param : module->getParameters())
            if (const auto& id = dynamic_cast<juce::AudioProcessorParameterWithID&>(*param).paramID;
                !synth::isSnapParamId(id))
                last.add(id);
        ASSERT_GE(last.size(), 5);
        last.removeRange(0, last.size() - 5);
        EXPECT_EQ(last, juce::StringArray(kIds.data(), (int)kIds.size())) << module->getName();
        EXPECT_FALSE(switchOf(*module).isOn());
        EXPECT_TRUE(switchOf(*module).followsSongKey());
        EXPECT_FALSE(module->isParameterExposed(ids::kCustomMask));
        EXPECT_TRUE(module->isParameterExposed(ids::kSwitch));
    }
}

TEST(PitchKeySwitch, ABlockPlaysTheSongKeyTheOwnKeyOrNone) {
    synth::TransportService transport;
    OscillatorModule module;
    auto& pitchKey = switchOf(module);
    const auto dDorian = synth::makeScale(2, synth::scalePresetIndex("Dorian"));

    set(module, ids::kSwitch, 1.0f);
    pitchKey.beginBlock(&transport);
    EXPECT_FALSE(pitchKey.key().active) << "no song key";
    transport.setSongKey(dDorian);
    pitchKey.beginBlock(&transport);
    EXPECT_EQ(pitchKey.key(), (synth::PitchKey{true, 2, dDorian.mask}));
    pitchKey.beginBlock(nullptr);
    EXPECT_FALSE(pitchKey.key().active) << "no transport";

    pitchKey.setOwnKey(synth::makeScale(9, synth::scalePresetIndex("Natural Minor")));
    pitchKey.beginBlock(&transport);
    EXPECT_EQ(pitchKey.key(), (synth::PitchKey{true, 9, 0x05AD}));
    EXPECT_FALSE(pitchKey.followsSongKey());
    pitchKey.setOwnKey(std::nullopt);
    pitchKey.beginBlock(&transport);
    EXPECT_FALSE(pitchKey.key().active) << "No scale";
    pitchKey.followSongKey();
    pitchKey.beginBlock(&transport);
    EXPECT_EQ(pitchKey.key().rootPitchClass, 2);
    set(module, ids::kSwitch, 0.0f);
    pitchKey.beginBlock(&transport);
    EXPECT_FALSE(pitchKey.key().active) << "off";
}

TEST(PitchKeySwitch, AUserScaleSurvivesAProjectSaveAndABinaryState) {
    for (auto& source : keyedModules()) {
        const auto type = source->getName();
        const auto own = synth::makeScaleFromMask(4, 0b010010010001);
        juce::AudioProcessorGraph graph;
        auto* raw = source.get();
        graph.addNode(std::move(source));
        set(*raw, ids::kSwitch, 1.0f);
        switchOf(*raw).setOwnKey(own);

        juce::AudioProcessorGraph loaded;
        ASSERT_TRUE(
            synth::AIStateMapper::applyJSONToGraph(synth::AIStateMapper::graphToJSON(graph), loaded, true, true));
        auto* copy = onlyModule(loaded);
        ASSERT_NE(copy, nullptr) << type;
        const auto key = switchOf(*copy).getOwnKey();
        ASSERT_TRUE(key.has_value()) << type;
        EXPECT_TRUE(sameNotes(*key, own)) << type;
        EXPECT_TRUE(switchOf(*copy).isOn());
        EXPECT_FALSE(switchOf(*copy).followsSongKey());

        juce::MemoryBlock state;
        raw->getStateInformation(state);
        for (auto& fresh : keyedModules())
            if (fresh->getName() == type) {
                fresh->setStateInformation(state.getData(), (int)state.getSize());
                EXPECT_TRUE(sameNotes(*switchOf(*fresh).getOwnKey(), own)) << type;
            }
    }
}

TEST(PitchKeySwitch, AProjectFromBeforeItLoadsWithTheSwitchOff) {
    for (auto& source : keyedModules()) {
        juce::AudioProcessorGraph graph;
        auto* raw = source.get();
        graph.addNode(std::move(source));
        set(*raw, ids::kSwitch, 1.0f);
        auto json = synth::AIStateMapper::graphToJSON(graph);
        for (auto& node : *json.getProperty("nodes", {}).getArray())
            if (auto* params = node.getProperty("params", {}).getDynamicObject())
                for (const auto* id : kIds)
                    params->removeProperty(id);
        juce::AudioProcessorGraph loaded;
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, loaded, true, true));
        auto* copy = onlyModule(loaded);
        ASSERT_NE(copy, nullptr);
        EXPECT_FALSE(switchOf(*copy).isOn());
        EXPECT_TRUE(switchOf(*copy).followsSongKey());
    }
}

TEST(PitchKeySwitch, WhatAnOlderStateLeavesOutIsPutBack) {
    for (auto& module : keyedModules()) {
        auto& pitchKey = switchOf(*module);
        set(*module, ids::kSwitch, 1.0f);
        set(*module, ids::kFollow, 0.0f);
        pitchKey.restoreMissing([](const char*) { return false; });
        EXPECT_FALSE(pitchKey.isOn());
        EXPECT_TRUE(pitchKey.followsSongKey());
        set(*module, ids::kScale, 1.0f);
        pitchKey.restoreMissing([](const char* id) { return juce::String(id) == ids::kScale; });
        EXPECT_FALSE(pitchKey.followsSongKey()) << "a stored scale with no follow choice is its own key";
    }
}
