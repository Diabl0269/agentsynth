// AIIntegrationServiceQuickControlsTests.cpp
//
// Knobs for a sound the project has (docs/ai/quick-controls.md) through the service: the request lists the sounds, the
// preview changes nothing, a refusal refuses the whole plan and Apply checks again. Then the REAL app host: loose
// modules folded into one card with the wanted front as ONE undo step that redo rebuilds, a front that is there
// already, a sound of one module, a save and a reopen, and the same audio sample for sample. Kept in one file: every
// file that includes the service widens SongSteps.h's include reach.

#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/QuickControls.h"
#include "AIIntegrationServiceTestFixture.h"
#include "MacroFace.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"

namespace {

using NodeQS = juce::AudioProcessorGraph::Node::Ptr;

juce::String idQS(const NodeQS& node) { return juce::String((int)node->nodeID.uid); }

juce::var planQS(const juce::String& sound, const juce::StringArray& members, const juce::String& controls,
                 const juce::String& extra = {}) {
    const auto plan = juce::JSON::parse(
        R"({"mode": "merge", "nodes": [], "connections": [], "quickControls": {"sound": ")" + sound +
        R"(", "members": [)" + members.joinIntoString(",") + R"(], "controls": [)" + controls + "]" + extra + "}}");
    EXPECT_FALSE(plan.isVoid());
    return plan;
}

juce::String controlQS(const juce::String& node, const juce::String& param) {
    return R"({"node": )" + node + R"(, "param": ")" + param + "\"}";
}

} // namespace

namespace synth {

class AIIntegrationServiceQuickControlsTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        host->buildsModules = true;
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
        service->setScopeContext(&host->macros, [this] { return selected; });
        osc = add("Oscillator");
        filter = add("Filter");
        ASSERT_TRUE(graph->addConnection({{osc->nodeID, 0}, {filter->nodeID, 0}}));
    }
    NodeQS add(const juce::String& type) {
        auto node = graph->addNode(AIStateMapper::createModule(type));
        AIStateMapper::ensureNodeUuid(node.get());
        return node;
    }
    juce::var plan(const juce::String& param = "cutoff", const juce::String& extra = {}) const {
        return planQS("Keys", {idQS(osc), idQS(filter)}, controlQS(idQS(filter), param), extra);
    }
    juce::String groupKeys() {
        Macro macro;
        macro.name = "Keys";
        macro.members = {osc->properties["uuid"].toString(), filter->properties["uuid"].toString()};
        return host->macros.add(macro);
    }

    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
    std::vector<juce::AudioProcessorGraph::NodeID> selected;
    NodeQS osc, filter;
};

TEST_F(AIIntegrationServiceQuickControlsTest, TheRequestListsTheSoundsForTheServersPrompt) {
    groupKeys();
    selected = {filter->nodeID};
    const auto body = service->buildProjectRequestBody("give me 4 macro knobs for this sound");
    EXPECT_EQ((int)body["promptVersion"], 16);
    const auto sounds = body["sounds"];
    ASSERT_EQ(sounds.size(), 1);
    EXPECT_EQ(sounds[0]["name"].toString(), "Keys");
    EXPECT_EQ(sounds[0]["nodes"].size(), 2);
    EXPECT_TRUE((bool)sounds[0]["selected"]);
    EXPECT_FALSE(sounds[0].hasProperty("front")) << "a sound with no front sends none";
}

TEST_F(AIIntegrationServiceQuickControlsTest, AProjectWithNoSoundSendsNoList) {
    graph->clear();
    EXPECT_FALSE(service->buildProjectRequestBody("make a bass").hasProperty("sounds"));
}

TEST_F(AIIntegrationServiceQuickControlsTest, ThePreviewListsEachKnobAndChangesNothing) {
    const auto before = juce::JSON::toString(AIStateMapper::graphToJSON(*graph));
    const auto preview =
        service->previewProjectEdit(plan("cutoff", R"(, "count": 4, "note": "I found no useful second one.")"));
    ASSERT_TRUE(preview.ok) << preview.message;
    ASSERT_EQ(preview.changeRows.size(), 1u);
    EXPECT_EQ(preview.previewText,
              "Puts 1 knob on the front of Keys. I found no useful second one. The sound stays the same.");
    EXPECT_EQ(preview.intro, "I picked the control that shapes Keys the most.");
    EXPECT_FALSE(preview.changesNothing);
    EXPECT_EQ(host->quickControlApplies, 0);
    EXPECT_TRUE(host->macros.getAll().empty());
    EXPECT_EQ(juce::JSON::toString(AIStateMapper::graphToJSON(*graph)), before);
}

TEST_F(AIIntegrationServiceQuickControlsTest, TheApplyIsOneBatch) {
    const auto applied = service->applyProjectEdit(plan());
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(host->batches, 1);
    ASSERT_EQ(host->macros.getAll().size(), 1u);
    EXPECT_TRUE(host->macros.getAll().front().face.has_value());
    EXPECT_NE(applied.liveBefore, nullptr) << "the card's Undo needs both";
    EXPECT_NE(applied.liveAfter, nullptr);
    ASSERT_TRUE(host->undo.undo());
    EXPECT_TRUE(host->macros.getAll().empty());
}

TEST_F(AIIntegrationServiceQuickControlsTest, AnyRefusalRefusesTheWholePlan) {
    const auto lone = add("LFO");
    const auto known = controlQS(idQS(filter), "cutoff");
    for (const auto& bad :
         {planQS("Keys", {idQS(osc), idQS(filter)}, known + "," + controlQS(idQS(filter), "notAParam")),
          planQS("Keys", {idQS(osc), idQS(filter)}, known + "," + controlQS(idQS(lone), "level")),
          planQS("Keys", {idQS(osc), idQS(filter), idQS(lone)}, known),
          planQS("Keys", {idQS(filter), "4000"}, known)}) {
        EXPECT_FALSE(service->previewProjectEdit(bad).ok) << juce::JSON::toString(bad);
        EXPECT_FALSE(service->applyProjectEdit(bad).ok) << juce::JSON::toString(bad);
    }
    auto alsoEdits = plan();
    alsoEdits.getDynamicObject()->setProperty(
        "nodes", juce::JSON::parse(R"([{"id": )" + idQS(filter) + R"(, "type": "Filter", "params": {"cutoff": 90}}])"));
    EXPECT_FALSE(service->applyProjectEdit(alsoEdits).ok);
    EXPECT_EQ(host->quickControlApplies, 0);
    EXPECT_EQ(host->batches, 0);
}

// Regression guard for the security boundary: a plug-in's control is refused by the app itself.
TEST_F(AIIntegrationServiceQuickControlsTest, APlugInsControlIsRefused) {
    auto hosted = graph->addNode(std::make_unique<HostedPluginModule>());
    AIStateMapper::ensureNodeUuid(hosted.get());
    const auto preview =
        service->previewProjectEdit(planQS("Synth", {idQS(hosted)}, controlQS(idQS(hosted), "anything")));
    EXPECT_FALSE(preview.ok);
    EXPECT_TRUE(preview.message.contains("the controls of a plug-in cannot be put on the front of a card"))
        << preview.message;
}

TEST_F(AIIntegrationServiceQuickControlsTest, ASoundEditedSinceThePreviewIsRefusedOnApply) {
    ASSERT_TRUE(service->previewProjectEdit(plan()).ok);
    graph->removeNode(osc->nodeID);
    const auto applied = service->applyProjectEdit(plan());
    EXPECT_FALSE(applied.ok);
    EXPECT_EQ(host->batches, 0);
    EXPECT_TRUE(host->macros.getAll().empty());
}

TEST_F(AIIntegrationServiceQuickControlsTest, KnobsThatAreAllThereAlreadyChangeNothing) {
    groupKeys();
    ASSERT_TRUE(service->applyProjectEdit(plan()).ok);
    const auto again = service->applyProjectEdit(plan());
    EXPECT_TRUE(again.ok);
    EXPECT_TRUE(again.changesNothing);
    EXPECT_EQ(host->batches, 1) << "no empty undo step";
}

TEST_F(AIIntegrationServiceQuickControlsTest, AHostThatFailsOrHasNoCardsAppliesNothing) {
    host->failQuickControls = true;
    EXPECT_FALSE(service->applyProjectEdit(plan()).ok);
    EXPECT_TRUE(host->macros.getAll().empty());
    host->buildsModules = false;
    EXPECT_FALSE(service->previewProjectEdit(plan()).ok);
    service->setTimelineOpsHost(nullptr);
    EXPECT_FALSE(service->applyProjectEdit(plan()).ok);
}

} // namespace synth

// -- the real app host --------------------------------------------------------------------------

namespace {

// An app with an Oscillator into a Filter, in no macro, as a plan adds them.
struct AppQS {
    AppQS() {
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
    }
    void addLooseSound() {
        const auto added = mc.getAiService().applyProjectEdit(juce::JSON::parse(R"({"mode": "merge",
            "nodes": [{"id": 9901, "type": "Oscillator", "params": {"waveform": "Saw"}},
                      {"id": 9902, "type": "Filter", "params": {"cutoff": 400}}],
            "connections": [{"src": 9901, "srcPort": 0, "dst": 9902, "dstPort": 0}]})"));
        ASSERT_TRUE(added.ok) << added.message;
        for (auto* node : mc.getAudioEngine().getGraph().getNodes()) {
            const auto type = synth::AIStateMapper::getFactoryTypeName(node->getProcessor());
            if (type == "Oscillator")
                osc = node; // the last of each: the plan's own
            if (type == "Filter")
                filter = node;
        }
        ASSERT_NE(osc, nullptr);
        ASSERT_NE(filter, nullptr);
        ASSERT_TRUE(macros().outermostOf(uuid(filter)).isEmpty());
    }
    static juce::String uuid(const NodeQS& node) { return node->properties["uuid"].toString(); }
    synth::MacroSet& macros() { return mc.getGraphEditor().getMacros(); }
    juce::var fourKnobs(const juce::String& sound = "Keys") const {
        return planQS(sound, {idQS(osc), idQS(filter)},
                      controlQS(idQS(filter), "cutoff") + "," + controlQS(idQS(filter), "resonance") + "," +
                          controlQS(idQS(osc), "level") + "," + controlQS(idQS(filter), "drive"));
    }
    const synth::Macro* card(const juce::String& name = "Keys") {
        for (const auto& macro : macros().getAll())
            if (macro.name == name)
                return &macro;
        return nullptr;
    }
    MainComponent mc{std::make_unique<MockProviderCFT>()};
    NodeQS osc, filter;
};

size_t itemsQS(const synth::Macro& macro, size_t section) { return macro.face->layout.sections[section].items.size(); }

} // namespace

TEST_F(ChannelFlowTest, QuickControlsFoldLooseModulesIntoACardAsOneUndoStep) {
    AppQS app;
    app.addLooseSound();
    const auto before = snapshotCFT(app.mc);
    ASSERT_TRUE(app.mc.getAiService().previewProjectEdit(app.fourKnobs()).ok);
    expectSameSnapshotCFT(snapshotCFT(app.mc), before);

    const auto applied = app.mc.getAiService().applyProjectEdit(app.fourKnobs());
    ASSERT_TRUE(applied.ok) << applied.message;
    const auto* card = app.card();
    ASSERT_NE(card, nullptr);
    EXPECT_TRUE(card->collapsed);
    EXPECT_TRUE(card->hasMember(app.uuid(app.osc)));
    EXPECT_TRUE(card->hasMember(app.uuid(app.filter)));
    EXPECT_FALSE(card->ports.empty()) << "the cable to the output leaves through a port";
    ASSERT_TRUE(card->face.has_value());
    EXPECT_EQ(itemsQS(*card, 0), 4u);
    EXPECT_EQ(app.osc->getProcessor(), app.mc.getAudioEngine().getGraph().getNodeForId(app.osc->nodeID)->getProcessor())
        << "the sound's own modules, not copies";

    expectOneUndoStepCFT(app.mc, before);
    ASSERT_NE(app.card(), nullptr);
    EXPECT_TRUE(app.card()->face.has_value());
}

TEST_F(ChannelFlowTest, QuickControlsGoUnderAFrontThatIsThereAlready) {
    AppQS app;
    app.addLooseSound();
    ASSERT_TRUE(
        app.mc.getAiService()
            .applyProjectEdit(planQS("Keys", {idQS(app.osc), idQS(app.filter)}, controlQS(idQS(app.filter), "cutoff")))
            .ok);
    auto face = *app.card()->face;
    face.layout.sections[0].id = "tone";
    face.layout.sections[0].title = juce::String("Tone");
    app.mc.getGraphEditor().getMacroController().setMacroFace(app.card()->id, synth::MacroFaceRef(face), true);
    const auto id = app.card()->id;
    const auto ports = app.card()->ports.size();
    const auto graphBefore = snapshotCFT(app.mc).graph;

    ASSERT_TRUE(app.mc.getAiService().applyProjectEdit(app.fourKnobs()).ok);
    ASSERT_NE(app.card(), nullptr);
    EXPECT_EQ(app.card()->id, id) << "the same macro";
    EXPECT_EQ(app.card()->ports.size(), ports);
    ASSERT_EQ(app.card()->face->layout.sections.size(), 2u);
    EXPECT_TRUE(app.card()->face->layout.sections[0] == face.layout.sections[0]);
    EXPECT_EQ(itemsQS(*app.card(), 1), 3u) << "the cutoff is on the front already";
    EXPECT_EQ(snapshotCFT(app.mc).graph, graphBefore) << "no module, cable or value changed";

    ASSERT_TRUE(app.mc.getUndoManager().undo());
    ASSERT_NE(app.card(), nullptr);
    EXPECT_TRUE(*app.card()->face == face);
    ASSERT_TRUE(app.mc.getUndoManager().redo());
    EXPECT_EQ(app.card()->face->layout.sections.size(), 2u);
}

TEST_F(ChannelFlowTest, QuickControlsFoldAnOpenMacroAndOneUndoOpensIt) {
    AppQS app;
    app.addLooseSound();
    ASSERT_TRUE(app.mc.getAiService().applyProjectEdit(app.fourKnobs()).ok);
    auto& controller = app.mc.getGraphEditor().getMacroController();
    const auto id = app.card()->id;
    controller.setMacroFace(id, std::nullopt, true);
    controller.setMacroCollapsed(id, false);
    ASSERT_FALSE(app.card()->collapsed);
    ASSERT_TRUE(app.mc.getAiService().applyProjectEdit(app.fourKnobs()).ok);
    EXPECT_TRUE(app.card()->collapsed);
    EXPECT_TRUE(app.card()->face.has_value());
    ASSERT_TRUE(app.mc.getUndoManager().undo());
    EXPECT_FALSE(app.card()->collapsed);
    EXPECT_FALSE(app.card()->face.has_value()) << "fold and front go in one step";
}

TEST_F(ChannelFlowTest, QuickControlsWorkForASoundOfOneModule) {
    AppQS app;
    app.addLooseSound();
    app.mc.getAudioEngine().getGraph().disconnectNode(app.osc->nodeID);
    const auto applied = app.mc.getAiService().applyProjectEdit(
        planQS("Lone filter", {idQS(app.filter)}, controlQS(idQS(app.filter), "cutoff")));
    ASSERT_TRUE(applied.ok) << applied.message;
    ASSERT_NE(app.card("Lone filter"), nullptr);
    EXPECT_TRUE(app.card("Lone filter")->collapsed);
    ASSERT_TRUE(app.mc.getUndoManager().undo());
    EXPECT_EQ(app.card("Lone filter"), nullptr);
}

TEST_F(ChannelFlowTest, UndoOnTheCardTakesTheFrontOffAndKeepsAKnobTurnedSince) {
    AppQS app;
    app.addLooseSound();
    const auto applied = app.mc.getAiService().applyProjectEdit(app.fourKnobs());
    ASSERT_TRUE(applied.ok);
    auto* cutoff = findParameterByID(app.filter->getProcessor(), "cutoff");
    ASSERT_NE(cutoff, nullptr);
    cutoff->setValueNotifyingHost(0.9f);
    const auto now = app.mc.getAiService().capturePlanSnapshot();
    ASSERT_TRUE(now.has_value());
    ASSERT_NE(applied.liveBefore, nullptr);
    const auto target = synth::planrevert::revert(applied.liveBefore->asVar(), applied.liveAfter->asVar(), now->asVar(),
                                                  /*keepMine=*/true);
    ASSERT_TRUE(app.mc.getAiService().restorePlanSnapshot(synth::planrevert::PlanSnapshot::fromVar(target)).ok);
    EXPECT_EQ(app.card(), nullptr);
    auto* node = nodeForUuidCFT(app.mc.getAudioEngine().getGraph(), app.uuid(app.filter));
    ASSERT_NE(node, nullptr);
    EXPECT_NEAR(findParameterByID(node->getProcessor(), "cutoff")->getValue(), 0.9f, 0.001f);
}

TEST_F(ChannelFlowTest, QuickControlsSurviveASaveAndAReopen) {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("quick-controls-" + juce::Uuid().toDashedString());
    const auto bundle = root.getChildFile("keys.agsproj");
    juce::String savedMacros;
    {
        AppQS app;
        app.addLooseSound();
        ASSERT_TRUE(app.mc.getAiService().applyProjectEdit(app.fourKnobs()).ok);
        savedMacros = juce::JSON::toString(app.macros().toVar());
        ASSERT_TRUE(app.mc.saveProjectForTest(bundle));
        app.mc.getGraphEditor().detachAllModuleComponents();
    }
    AppQS reopened;
    ASSERT_TRUE(reopened.mc.openProjectForTest(bundle));
    EXPECT_EQ(juce::JSON::toString(reopened.macros().toVar()), savedMacros);
    ASSERT_NE(reopened.card(), nullptr);
    EXPECT_EQ(itemsQS(*reopened.card(), 0), 4u);
    root.deleteRecursively();
}

// Two projects made the same way, one with the knobs put on its sound: the card says "The sound stays the same".
TEST(QuickControlsAudio, TheSoundIsTheSameBeforeAndAfter) {
    const auto render = [](bool withKnobs, juce::Point<int>* foldedPorts) {
        HostedPatchCFT patch;
        auto& graph = patch.engine.getGraph();
        juce::String oscUuid, filterUuid;
        auto* osc = addPlainNodeCFT(graph, "Oscillator", {200, 0}, oscUuid);
        auto* filter = addPlainNodeCFT(graph, "Filter", {500, 0}, filterUuid);
        const int oscRight = dynamic_cast<ModuleBase*>(osc->getProcessor())->rightAudioLegChannel();
        const int filterRight = dynamic_cast<ModuleBase*>(filter->getProcessor())->rightAudioLegChannel();
        for (const auto [oscLeg, filterLeg, outLeg] : {std::array<int, 3>{0, 0, 0}, {oscRight, filterRight, 1}}) {
            graph.addConnection({{osc->nodeID, oscLeg}, {filter->nodeID, filterLeg}});
            graph.addConnection({{filter->nodeID, filterLeg}, {patch.output->nodeID, outLeg}});
        }
        GraphEditor editor(patch.engine);
        editor.updateComponents();
        if (withKnobs) {
            synth::QuickControlsRequest request;
            request.sound = "Keys";
            request.members = {osc->nodeID.uid, filter->nodeID.uid};
            request.controls.push_back({filter->nodeID.uid, "cutoff", std::nullopt, false});
            synth::ResolvedQuickControls resolved;
            EXPECT_EQ(synth::resolveQuickControls(request, graph, editor.getMacros(), resolved), "");
            EXPECT_TRUE(editor.getMacroController().applyQuickControls(resolved.macroId, resolved.sound,
                                                                       resolved.memberUuids, resolved.face));
            foldedPorts->x = (int)editor.getMacros().getAll().size();
            foldedPorts->y = (int)editor.getMacros().getAll().front().ports.size();
        }
        return patch.render(24);
    };
    juce::Point<int> made;
    const auto before = render(false, nullptr);
    const auto after = render(true, &made);
    EXPECT_EQ(made.x, 1);
    EXPECT_GT(made.y, 0) << "the sound now runs through its card's port";
    expectIdenticalRendersCFT(before, after);
}
