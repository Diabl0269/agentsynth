// AIIntegrationServiceProjectEditModuleTests.cpp
//
// An edit plan's "module" request through the service (docs/ai/patch-format.md#the-module-request): the preview words
// it on the plan card, the run refuses a member the patch did not create, a control on a parameter its module lacks
// and a host that cannot build one, "macros" stays refused beside it, and the apply hands the host the resolved module
// inside the plan's one batch. Then the REAL app host (MainComponentTimelineOpsHost): the new modules grouped into one
// folded macro wearing the requested face, the cable to the output through a port, ONE undo step that redo rebuilds,
// and the result surviving a save and a reopen. Kept in one file: every file that includes the service widens
// SongSteps.h's include reach.

#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "AIIntegrationServiceTestFixture.h"
#include "MacroFace.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace synth {

namespace {

juce::var parseME(const juce::String& json) {
    const juce::var value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << "test JSON did not parse: " << json;
    return value;
}

// A wobble bass: Oscillator 901 into Filter 902, LFO 903 sweeping the cutoff, grouped with three face controls.
// `module` replaces the request; `extra` adds root keys (comma first).
juce::var wobblePlan(const juce::String& module = {}, const juce::String& extra = {}) {
    const juce::String request = module.isNotEmpty() ? module : R"({"name": "Wobble Bass", "members": [901, 902, 903],
        "face": {"rows": [{"title": "Tone", "items": [{"node": 902, "param": "cutoff", "label": "Cutoff"}]},
                          {"title": "Wobble", "items": [{"node": 903, "param": "level", "label": "Wobble"},
                                                        {"node": 903, "param": "rateSync", "label": "Speed"}]}]}})";
    return parseME(R"({"mode": "merge",
        "nodes": [{"id": 901, "type": "Oscillator", "params": {"waveform": "Saw"}},
                  {"id": 902, "type": "Filter", "params": {"cutoff": 400}},
                  {"id": 903, "type": "LFO"}],
        "connections": [{"src": 901, "srcPort": 0, "dst": 902, "dstPort": 0}],
        "modulations": [{"source": 903, "dest": 902, "destParam": "cutoff", "amount": 0.6}],
        "module": )" +
                   request + extra + "}");
}

} // namespace

class AIIntegrationServiceProjectEditModuleTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        host->buildsModules = true;
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
    }

    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
};

TEST_F(AIIntegrationServiceProjectEditModuleTest, ThePlanCardSaysItAddsACustomModule) {
    const auto preview = service->previewProjectEdit(wobblePlan());
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.previewLines.contains(
        "Adds a custom module \"Wobble Bass\" with 3 modules and 3 controls on its face."))
        << preview.previewLines.joinIntoString(" | ");
    EXPECT_EQ(host->moduleBuilds, 0) << "a preview builds nothing";
    EXPECT_TRUE(host->macros.getAll().empty());
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, TheApplyHandsTheHostTheModuleInsideTheOneBatch) {
    const auto applied = service->applyProjectEdit(wobblePlan());
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(host->batches, 1);
    EXPECT_EQ(host->moduleBuilds, 1);
    ASSERT_EQ(host->macros.getAll().size(), 1u);
    const auto& macro = host->macros.getAll().front();
    EXPECT_EQ(macro.name, "Wobble Bass");
    ASSERT_EQ(macro.members.size(), 3u);
    ASSERT_TRUE(macro.face.has_value());
    ASSERT_EQ((*macro.face).layout.sections.size(), 2u);
    const auto& wobble = (*macro.face).layout.sections[1];
    EXPECT_EQ(wobble.title, juce::String("Wobble"));
    ASSERT_EQ(wobble.items.size(), 2u);
    const auto& speed = std::get<CardParamItem>(wobble.items[1]);
    EXPECT_EQ(speed.paramId, "rateSync");
    EXPECT_EQ(speed.label, juce::String("Speed"));
    EXPECT_EQ(*speed.node, macro.members[2]) << "a control names its member by uuid";
    EXPECT_FALSE(speed.at.has_value()) << "the app lays the face out";

    ASSERT_TRUE(host->undo.undo());
    EXPECT_TRUE(host->macros.getAll().empty());
    EXPECT_EQ(graph->getNumNodes(), 0);
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, AHostThatCannotGroupPutsEverythingBack) {
    host->failModuleBuild = true;
    const auto applied = service->applyProjectEdit(wobblePlan());
    EXPECT_FALSE(applied.ok);
    EXPECT_TRUE(applied.message.contains("custom module could not be built")) << applied.message;
    EXPECT_EQ(graph->getNumNodes(), 0);
    EXPECT_TRUE(host->macros.getAll().empty());
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, AMemberTheMergeOnlyEditsIsRefused) {
    auto existing = graph->addNode(AIStateMapper::createModule("LFO"));
    ASSERT_NE(existing, nullptr);
    const auto liveId = juce::String((int)existing->nodeID.uid);
    const auto plan = parseME(R"({"mode": "merge", "nodes": [{"id": 901, "type": "Filter"},
        {"id": )" + liveId + R"(, "type": "LFO", "params": {"level": 0.5}}],
        "module": {"name": "M", "members": [901, )" +
                              liveId + R"(], "face": {"rows": [{"items": [{"node": 901, "param": "cutoff"}]}]}}})");
    const auto preview = service->previewProjectEdit(plan);
    EXPECT_FALSE(preview.ok);
    EXPECT_TRUE(preview.message.contains("groups only new modules")) << preview.message;
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, AControlOnAParameterItsModuleLacksIsRefused) {
    const auto preview = service->previewProjectEdit(wobblePlan(R"({"name": "W", "members": [901, 902],
        "face": {"rows": [{"items": [{"node": 902, "param": "notAParam"}]}]}})"));
    EXPECT_FALSE(preview.ok);
    EXPECT_TRUE(preview.message.contains("unknown parameter")) << preview.message;
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, ABadRequestRefusesTheWholePlan) {
    const auto preview = service->previewProjectEdit(wobblePlan(R"({"name": "W", "members": [901, 77],
        "face": {"rows": [{"items": [{"node": 901, "param": "waveform"}]}]}})"));
    EXPECT_FALSE(preview.ok);
    EXPECT_TRUE(preview.message.contains("does not create")) << preview.message;
    EXPECT_FALSE(service
                     ->applyProjectEdit(wobblePlan(R"({"name": "W", "members": [901, 77],
        "face": {"rows": [{"items": [{"node": 901, "param": "waveform"}]}]}})"))
                     .ok);
    EXPECT_EQ(graph->getNumNodes(), 0) << "a refused module applies none of the patch";
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, MacrosStayRefusedBesideAModule) {
    const auto preview = service->previewProjectEdit(wobblePlan({}, R"(, "macros": [])"));
    EXPECT_FALSE(preview.ok);
    EXPECT_TRUE(preview.message.contains("\"macros\"")) << preview.message;
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, AHostWithoutCustomModulesRefusesTheRequest) {
    host->buildsModules = false;
    const auto preview = service->previewProjectEdit(wobblePlan());
    EXPECT_FALSE(preview.ok);
    EXPECT_TRUE(preview.message.contains("cannot build a custom module")) << preview.message;
}

TEST_F(AIIntegrationServiceProjectEditModuleTest, APatchOnlyApplyWithNoHostRefusesTheRequest) {
    service->setTimelineOpsHost(nullptr);
    const auto applied = service->applyProjectEdit(wobblePlan());
    EXPECT_FALSE(applied.ok);
    EXPECT_TRUE(applied.message.contains("cannot build a custom module")) << applied.message;
    EXPECT_EQ(graph->getNumNodes(), 0);
}

} // namespace synth

// -- the real app host --------------------------------------------------------------------------

namespace {

constexpr const char* kWobblePlan = R"({"mode": "merge",
    "nodes": [{"id": 9901, "type": "Oscillator", "params": {"waveform": "Saw"}},
              {"id": 9902, "type": "Filter", "params": {"cutoff": 400}},
              {"id": 9903, "type": "LFO", "params": {"rateSync": "1/8"}}],
    "connections": [{"src": 9901, "srcPort": 0, "dst": 9902, "dstPort": 0}],
    "modulations": [{"source": 9903, "dest": 9902, "destParam": "cutoff", "amount": 0.6}],
    "module": {"name": "Wobble Bass", "members": [9901, 9902, 9903],
        "face": {"rows": [{"title": "Tone", "items": [{"node": 9902, "param": "cutoff", "label": "Cutoff"}]},
                          {"title": "Wobble", "items": [{"node": 9903, "param": "level", "label": "Wobble"},
                                                        {"node": 9903, "param": "rateSync", "label": "Speed"}]}]}}})";

const synth::Macro* wobbleMacro(MainComponent& mc) {
    for (const auto& macro : mc.getGraphEditor().getMacros().getAll())
        if (macro.name == "Wobble Bass")
            return &macro;
    return nullptr;
}

juce::String typeOfMember(juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    for (auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == uuid)
            return synth::AIStateMapper::getFactoryTypeName(node->getProcessor());
    return {};
}

// The folded module as built: three members plus the ports its crossing cables got, a face of three controls.
void expectTheWobbleModule(MainComponent& mc) {
    const auto* macro = wobbleMacro(mc);
    ASSERT_NE(macro, nullptr);
    EXPECT_TRUE(macro->collapsed);
    std::multiset<juce::String> types;
    for (const auto& uuid : macro->members)
        types.insert(typeOfMember(mc.getAudioEngine().getGraph(), uuid));
    EXPECT_EQ(types.count("Oscillator"), 1u);
    EXPECT_EQ(types.count("Filter"), 1u);
    EXPECT_EQ(types.count("LFO"), 1u);
    EXPECT_FALSE(macro->ports.empty()) << "the cable to the output leaves through a port";
    ASSERT_TRUE(macro->face.has_value());
    const auto& face = *macro->face;
    ASSERT_EQ(face.layout.sections.size(), 2u);
    EXPECT_EQ(face.layout.sections[0].items.size(), 1u);
    EXPECT_EQ(face.layout.sections[1].items.size(), 2u);
    std::set<juce::String> nodes(macro->members.begin(), macro->members.end());
    EXPECT_EQ(synth::validateMacroFace(face, nodes, synth::macroFaceParamsInGraph(mc.getAudioEngine().getGraph())), "");
}

} // namespace

TEST_F(ChannelFlowTest, AnEditPlanBuildsAFoldedCustomModuleAsOneUndoStep) {
    MainComponent mc(std::make_unique<MockProviderCFT>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    const auto before = snapshotCFT(mc);
    const size_t macrosBefore = mc.getGraphEditor().getMacros().getAll().size();

    const auto plan = juce::JSON::parse(kWobblePlan);
    const auto preview = mc.getAiServiceForTest().previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.previewLines.contains(
        "Adds a custom module \"Wobble Bass\" with 3 modules and 3 controls on its face."));
    expectSameSnapshotCFT(snapshotCFT(mc), before);

    const auto applied = mc.getAiServiceForTest().applyProjectEdit(plan);
    ASSERT_TRUE(applied.ok) << applied.message;
    expectTheWobbleModule(mc);
    EXPECT_EQ(mc.getGraphEditor().getMacros().getAll().size(), macrosBefore + 1);

    // One Cmd+Z takes the modules, the macro and its face away together; redo brings all of it back.
    expectOneUndoStepCFT(mc, before);
    expectTheWobbleModule(mc);
    ASSERT_TRUE(mc.getUndoManager().undo());
    EXPECT_EQ(wobbleMacro(mc), nullptr);
    expectSameSnapshotCFT(snapshotCFT(mc), before);
}

TEST_F(ChannelFlowTest, ACustomModuleTheAssistantBuiltSurvivesASaveAndAReopen) {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("fro988-module-" + juce::String(juce::Random::getSystemRandom().nextInt64()));
    const auto bundle = root.getChildFile("wobble.agsproj");
    juce::String savedMacros;
    {
        MainComponent mc(std::make_unique<MockProviderCFT>());
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        const auto applied = mc.getAiServiceForTest().applyProjectEdit(juce::JSON::parse(kWobblePlan));
        ASSERT_TRUE(applied.ok) << applied.message;
        savedMacros = juce::JSON::toString(mc.getGraphEditor().getMacros().toVar());
        ASSERT_TRUE(mc.saveProjectForTest(bundle));
        mc.getGraphEditor().detachAllModuleComponents();
    }

    MainComponent reopened(std::make_unique<MockProviderCFT>());
    reopened.setSize(1600, 900);
    reopened.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(reopened.openProjectForTest(bundle));
    expectTheWobbleModule(reopened);
    EXPECT_EQ(juce::JSON::toString(reopened.getGraphEditor().getMacros().toVar()), savedMacros);
    root.deleteRecursively();
}
