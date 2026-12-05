// ChannelFlowDefaultFilterTests.cpp
//
// The default Oscillator or Wavetable instrument track carries one Filter, bypassed, between the VCA and the
// Gate. Built through the menu and through the AI's addInstrumentTrack op (the same builder), mono and poly.

#include "../../FakeAudioIODevice.h"
#include "AudioEngine/AudioEngine.h"
#include "ChannelFlowTestFixture.h"
#include "MacroSet.h"
#include "MainComponent/MainComponent.h"
#include "Modules/FilterModule.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

namespace {

juce::AudioProcessorParameterWithID* findParam(juce::AudioProcessor& processor, const juce::String& id) {
    for (auto* param : processor.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param); withId && withId->paramID == id)
            return withId;
    return nullptr;
}

int countMembersOfType(juce::AudioProcessorGraph& graph, const synth::Macro& macro, ModuleType type) {
    int count = 0;
    for (const auto& uuid : macro.members)
        if (isModuleOfTypeCFT(nodeForUuidCFT(graph, uuid), type))
            ++count;
    return count;
}

// Checks Oscillator/Wavetable -> ADSR/VCA -> Filter(bypassed) -> Gate, both legs, for the one track in `mc`.
// A collapsed poly VCA has no right jack, so only there the VCA -> Filter right cable is absent.
void expectFilterBetweenVcaAndGate(MainComponent& mc, bool poly, bool splitJacks) {
    auto& graph = mc.getAudioEngine().getGraph();
    const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
    ASSERT_EQ(countMembersOfType(graph, macro, ModuleType::Filter), 1) << (poly ? "poly" : "mono");
    auto* filter = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Filter);
    auto* vca = findMacroMemberOfTypeCFT(graph, macro, ModuleType::VCA);
    auto* gate = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Gate);
    ASSERT_NE(filter, nullptr);
    ASSERT_NE(vca, nullptr);
    ASSERT_NE(gate, nullptr);

    auto* module = dynamic_cast<FilterModule*>(filter->getProcessor());
    ASSERT_NE(module, nullptr);
    EXPECT_TRUE(module->isBypassed()) << "off until the user turns it on";
    EXPECT_EQ(juce::String(module->getNodeUuid()), filter->properties["uuid"].toString())
        << "the node uuid is mirrored";
    EXPECT_FALSE(*dynamic_cast<juce::AudioParameterBool*>(findParam(*module, "poly")))
        << "the VCA already summed the voices";

    EXPECT_TRUE(graph.isConnected({{vca->nodeID, 0}, {filter->nodeID, 0}}));
    if (splitJacks || !poly)
        EXPECT_TRUE(
            graph.isConnected({{vca->nodeID, VCAModule::kRightBase}, {filter->nodeID, FilterModule::kRightBase}}));
    EXPECT_FALSE(graph.isConnected({{vca->nodeID, 0}, {filter->nodeID, 1}})) << "ch1 is the Cutoff CV";
    EXPECT_TRUE(graph.isConnected({{filter->nodeID, 0}, {gate->nodeID, 0}}));
    EXPECT_TRUE(graph.isConnected({{filter->nodeID, FilterModule::kRightBase}, {gate->nodeID, 1}}));
    EXPECT_FALSE(graph.isConnected({{vca->nodeID, 0}, {gate->nodeID, 0}})) << "the Filter sits between them";
}

struct Levels {
    float left = 0.0f;
    float right = 0.0f;
};

// Renders blocks through the real engine with a note held and returns the output RMS of the last four.
Levels renderLevel(AudioEngine& engine, TimelineMidiSourceModule& trackIn, int blocks = 40) {
    synth::test::FakeAudioIODevice fake{0, 2};
    engine.audioDeviceAboutToStart(&fake);
    trackIn.pushAuditionNote(60, 100, true);
    const int n = synth::test::kFakeDeviceBlockSize;
    std::vector<float> left((size_t)n), right((size_t)n);
    float* outs[] = {left.data(), right.data()};
    Levels sum;
    for (int b = 0; b < blocks; ++b) {
        engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, n, {});
        if (b >= blocks - 4)
            for (int i = 0; i < n; ++i) {
                sum.left += left[(size_t)i] * left[(size_t)i];
                sum.right += right[(size_t)i] * right[(size_t)i];
            }
    }
    engine.audioDeviceStopped();
    return {std::sqrt(sum.left / (4.0f * (float)n)), std::sqrt(sum.right / (4.0f * (float)n))};
}

} // namespace

// Regression test for FRO700: a new Oscillator or Wavetable track had no Filter; now it has one, bypassed.
TEST_F(ChannelFlowTest, NewOscillatorAndWavetableTracksGetOneBypassedFilterBetweenVcaAndGate) {
    for (const bool splitJacks : {true, false})
        for (const juce::String instrument : {"Oscillator", "Wavetable"})
            for (const bool poly : {false, true}) {
                SCOPED_TRACE(splitJacks ? "split jacks" : "collapsed jacks");
                MainComponent mc(std::make_unique<MockProviderCFT>());
                mc.setSize(1600, 900);
                mc.getAudioEngine().suspendDeviceCallback();
                mc.getGraphEditor().setDefaultDualIOForNewModules(splitJacks);
                addInstrumentTrack(mc, instrument, poly);
                ASSERT_EQ(mc.getGraphEditor().getMacros().size(), 1) << instrument;
                expectFilterBetweenVcaAndGate(mc, poly, splitJacks);
            }
}

// Regression test for FRO700: the Filter is a macro member, so it moves, folds and deletes with its track.
TEST_F(ChannelFlowTest, TheDefaultFilterIsAMemberOfTheTrackMacro) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    addInstrumentTrack(mc, "Oscillator");
    auto& graph = mc.getAudioEngine().getGraph();
    const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
    EXPECT_EQ(countMembersOfType(graph, macro, ModuleType::Filter), 1);
}

// Regression test for FRO700: a Sampler track is untouched.
TEST_F(ChannelFlowTest, ASamplerTrackGetsNoDefaultFilter) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    addInstrumentTrack(mc, "Sampler");
    auto& graph = mc.getAudioEngine().getGraph();
    const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
    EXPECT_EQ(countMembersOfType(graph, macro, ModuleType::Filter), 0);
}

// Regression test for FRO700: with the Filter bypassed the track sounds exactly like the chain without it, and
// turning it on changes the sound (so the stage is really in the path).
TEST_F(ChannelFlowTest, ABypassedDefaultFilterLeavesTheRenderUnchanged) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    mc.getGraphEditor().setDefaultDualIOForNewModules(true);
    addInstrumentTrack(mc, "Oscillator");
    auto& graph = mc.getAudioEngine().getGraph();
    const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
    auto* filter = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Filter);
    auto* vca = findMacroMemberOfTypeCFT(graph, macro, ModuleType::VCA);
    auto* gate = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Gate);
    auto* trackInNode = findMacroMemberOfTypeCFT(graph, macro, ModuleType::TimelineMidiSource);
    ASSERT_NE(filter, nullptr);
    ASSERT_NE(vca, nullptr);
    ASSERT_NE(gate, nullptr);
    ASSERT_NE(trackInNode, nullptr);
    auto* trackIn = dynamic_cast<TimelineMidiSourceModule*>(trackInNode->getProcessor());
    ASSERT_NE(trackIn, nullptr);
    auto* module = dynamic_cast<FilterModule*>(filter->getProcessor());
    ASSERT_NE(module, nullptr);
    ASSERT_TRUE(module->isBypassed());

    auto& engine = mc.getAudioEngine();
    const auto withBypassedFilter = renderLevel(engine, *trackIn);
    ASSERT_GT(withBypassedFilter.left, 0.05f);

    // On with a very low cutoff: the level must fall, so the Filter is in the path on both legs.
    module->setBypassed(false);
    *dynamic_cast<juce::AudioParameterFloat*>(findParam(*module, "cutoff")) = 30.0f;
    const auto filtered = renderLevel(engine, *trackIn);
    EXPECT_LT(filtered.left, withBypassedFilter.left * 0.5f);
    EXPECT_LT(filtered.right, withBypassedFilter.right * 0.5f);

    // The old chain: the Filter's cables replaced by VCA -> Gate. Same level as the bypassed Filter.
    module->setBypassed(true);
    graph.removeNode(filter->nodeID);
    graph.addConnection({{vca->nodeID, 0}, {gate->nodeID, 0}});
    graph.addConnection({{vca->nodeID, VCAModule::kRightBase}, {gate->nodeID, 1}});
    const auto withoutFilter = renderLevel(engine, *trackIn);
    EXPECT_NEAR(withBypassedFilter.left, withoutFilter.left, withoutFilter.left * 0.02f);
    EXPECT_NEAR(withBypassedFilter.right, withoutFilter.right, withoutFilter.right * 0.02f);
}

// Regression test for FRO700: an AI-created track gets the same chain as the menu's (one builder behind both).
TEST_F(ChannelFlowTest, AnAiCreatedOscillatorTrackGetsTheSameBypassedFilter) {
    for (const bool poly : {false, true}) {
        MainComponent mc(std::make_unique<MockProviderCFT>());
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        mc.getGraphEditor().setDefaultDualIOForNewModules(true);
        const juce::var envelope =
            juce::JSON::parse(juce::String("{\"timelineOps\": [{\"op\": \"addInstrumentTrack\", \"name\": \"Lead\", ") +
                              "\"instrument\": \"Oscillator\", \"poly\": " + (poly ? "true" : "false") + "}]}");
        const auto applied = mc.getAiServiceForTest().applyTimelineOps(envelope);
        ASSERT_TRUE(applied.ok) << applied.message;
        ASSERT_EQ(mc.getGraphEditor().getMacros().size(), 1);
        expectFilterBetweenVcaAndGate(mc, poly, /*splitJacks=*/true);
    }
}

namespace {

// Applies `plan` (AI timeline ops, optionally with a patch) to a fresh app and returns the apply's own result.
bool applyPlan(MainComponent& mc, const juce::String& plan) {
    const auto applied = mc.getAiServiceForTest().applyTimelineOps(juce::JSON::parse(plan));
    EXPECT_TRUE(applied.ok) << applied.message;
    return applied.ok;
}

juce::String instrumentTrack(const juce::String& instrument, bool poly, const juce::String& inserts) {
    return "{\"timelineOps\": [{\"op\": \"addInstrumentTrack\", \"name\": \"Bass\", \"instrument\": \"" + instrument +
           "\", \"poly\": " + (poly ? "true" : "false") + ", \"inserts\": [" + inserts + "]}]}";
}

} // namespace

// Bug kind duplicate-default-stage: for every default stage of an instrument track, an insert of that type leaves
// one module of it, on. ADSR and VCA are left out: they are the envelope itself, not an effect an op inserts.
TEST_F(ChannelFlowTest, AnInsertOfADefaultStageTypeLeavesOneModuleOfItSwitchedOn) {
    const std::pair<const char*, ModuleType> stages[] = {{"Filter", ModuleType::Filter},
                                                         {"Gate", ModuleType::Gate},
                                                         {"Parametric EQ", ModuleType::ParametricEQ},
                                                         {"Compressor", ModuleType::Compressor}};
    for (const auto& [type, moduleType] : stages)
        for (const juce::String instrument : {"Oscillator", "Wavetable"})
            for (const bool poly : {false, true}) {
                SCOPED_TRACE(juce::String(type) + " " + instrument + (poly ? " poly" : " mono"));
                MainComponent mc(std::make_unique<MockProviderCFT>());
                mc.setSize(1600, 900);
                mc.getAudioEngine().suspendDeviceCallback();
                ASSERT_TRUE(
                    applyPlan(mc, instrumentTrack(instrument, poly, juce::String("{\"type\": \"") + type + "\"}")));
                auto& graph = mc.getAudioEngine().getGraph();
                const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
                ASSERT_EQ(countMembersOfType(graph, macro, moduleType), 1);
                auto* node = findMacroMemberOfTypeCFT(graph, macro, moduleType);
                EXPECT_FALSE(dynamic_cast<ModuleBase*>(node->getProcessor())->isBypassed());
            }
}

// A Filter the op puts after another effect stays there; two Filter inserts are a deliberate chain.
TEST_F(ChannelFlowTest, ThePlansFiltersKeepTheirPlaceAndNumber) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(
        applyPlan(mc, instrumentTrack("Oscillator", false, "{\"type\": \"Distortion\"}, {\"type\": \"Filter\"}")));
    auto& graph = mc.getAudioEngine().getGraph();
    const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
    auto* vca = findMacroMemberOfTypeCFT(graph, macro, ModuleType::VCA);
    auto* distortion = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Distortion);
    auto* filter = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Filter);
    EXPECT_TRUE(graph.isConnected({{vca->nodeID, 0}, {distortion->nodeID, 0}}));
    EXPECT_TRUE(graph.isConnected({{distortion->nodeID, 0}, {filter->nodeID, 0}}));

    MainComponent two(std::make_unique<MockProviderCFT>());
    two.setSize(1600, 900);
    two.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(applyPlan(two, instrumentTrack("Oscillator", false, "{\"type\": \"Filter\"}, {\"type\": \"Filter\"}")));
    EXPECT_EQ(countMembersOfType(two.getAudioEngine().getGraph(), two.getGraphEditor().getMacros().getAll().front(),
                                 ModuleType::Filter),
              2);
}

// A channel stage that is not at the end of the inserts cannot take the insert over without moving it.
TEST_F(ChannelFlowTest, AMidChainEqInsertStaysItsOwnModule) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(applyPlan(
        mc, instrumentTrack("Oscillator", false, "{\"type\": \"Parametric EQ\"}, {\"type\": \"Distortion\"}")));
    EXPECT_EQ(countMembersOfType(mc.getAudioEngine().getGraph(), mc.getGraphEditor().getMacros().getAll().front(),
                                 ModuleType::ParametricEQ),
              2);
}

// A filter envelope aimed at the plan's Filter, or at an id nothing defines (repaired into a Filter insert), lands
// on the track's only Filter.
TEST_F(ChannelFlowTest, AFilterEnvelopeLandsOnTheTracksOnlyFilter) {
    for (const juce::String inserts : {"{\"type\": \"Filter\", \"id\": 50}", ""}) {
        MainComponent mc(std::make_unique<MockProviderCFT>());
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        const juce::String plan =
            "{\"mode\": \"merge\", \"nodes\": [], \"timelineOps\": [{\"op\": \"addInstrumentTrack\", \"name\": "
            "\"Bass\", "
            "\"instrument\": \"Oscillator\", \"envelope\": {\"id\": 40}, \"inserts\": [" +
            inserts +
            "]}], \"modulations\": [{\"source\": 40, \"dest\": 50, \"destParam\": \"cutoff\", \"amount\": 0.5}]}";
        const auto applied = mc.getAiServiceForTest().applyProjectEdit(juce::JSON::parse(plan));
        ASSERT_TRUE(applied.ok) << applied.message;
        auto& graph = mc.getAudioEngine().getGraph();
        const auto& macro = mc.getGraphEditor().getMacros().getAll().front();
        ASSERT_EQ(countMembersOfType(graph, macro, ModuleType::Filter), 1);
        auto* filter = findMacroMemberOfTypeCFT(graph, macro, ModuleType::Filter);
        EXPECT_FALSE(dynamic_cast<ModuleBase*>(filter->getProcessor())->isBypassed());
        EXPECT_TRUE(std::any_of(graph.getConnections().begin(), graph.getConnections().end(), [&](const auto& c) {
            return c.destination.nodeID == filter->nodeID && c.destination.channelIndex == 1;
        })) << "the envelope reaches the cutoff";
    }
}

// On an existing track the default Filter is reused: an edit that moves it turns it on, unless it says otherwise.
TEST_F(ChannelFlowTest, AnEditThatMovesTheBypassedFilterTurnsItOn) {
    for (const bool saysBypassed : {false, true}) {
        MainComponent mc(std::make_unique<MockProviderCFT>());
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        addInstrumentTrack(mc, "Oscillator");
        auto& graph = mc.getAudioEngine().getGraph();
        auto* filter =
            findMacroMemberOfTypeCFT(graph, mc.getGraphEditor().getMacros().getAll().front(), ModuleType::Filter);
        ASSERT_NE(filter, nullptr);
        const auto id = juce::String(static_cast<juce::int64>(filter->nodeID.uid));
        const juce::String params = saysBypassed ? "{\"cutoff\": 600, \"bypassed\": true}" : "{\"cutoff\": 600}";
        const auto applied = mc.getAiServiceForTest().applyProjectEdit(
            juce::JSON::parse("{\"mode\": \"merge\", \"nodes\": [{\"id\": " + id +
                              ", \"type\": \"Filter\", \"params\": " + params + "}]}"));
        ASSERT_TRUE(applied.ok) << applied.message;
        EXPECT_EQ(dynamic_cast<ModuleBase*>(filter->getProcessor())->isBypassed(), saysBypassed);
        EXPECT_EQ(countMembersOfType(graph, mc.getGraphEditor().getMacros().getAll().front(), ModuleType::Filter), 1);
    }
}

// An automation sweep onto the bypassed default Filter turns it on too.
TEST_F(ChannelFlowTest, ALaneOnTheBypassedFilterTurnsItOn) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    addInstrumentTrack(mc, "Oscillator");
    auto& graph = mc.getAudioEngine().getGraph();
    auto* filter =
        findMacroMemberOfTypeCFT(graph, mc.getGraphEditor().getMacros().getAll().front(), ModuleType::Filter);
    ASSERT_NE(filter, nullptr);
    const auto applied = mc.getAiServiceForTest().applyProjectEdit(juce::JSON::parse(
        "{\"timelineOps\": [{\"op\": \"writeLane\", \"nodeUuid\": \"" + filter->properties["uuid"].toString() +
        "\", \"paramId\": \"cutoff\", \"points\": [{\"beat\": 0, \"value\": 300}, {\"beat\": 8, \"value\": 4000}]}]}"));
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_FALSE(dynamic_cast<ModuleBase*>(filter->getProcessor())->isBypassed());
}
