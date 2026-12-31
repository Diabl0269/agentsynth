// AIIntegrationServiceMacroHeaderTests.cpp
//
// A custom module's card header from the assistant (docs/ai/card-header.md): what the request says about it, the
// "macroHeader" gate, the header panel's own reasons, and Apply on a fake host and on the REAL app as one undo step.

#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "AI/MacroHeaderEdit.h"
#include "AI/PlanRejectionReasons.h"
#include "AI/ProjectGenerate/LocalProjectPrompt.h"
#include "AIIntegrationServiceTestFixture.h"
#include "MacroFace.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"

namespace {

using NodeMH = juce::AudioProcessorGraph::Node::Ptr;

juce::String idMH(const NodeMH& node) { return juce::String((int)node->nodeID.uid); }

juce::var planMH(const juce::String& sound, const juce::String& fields, const juce::String& extra = {}) {
    const auto plan = juce::JSON::parse(R"({"mode": "merge", "nodes": [], "connections": [], "macroHeader": )"
                                        R"({"sound": ")" +
                                        sound + "\"" + (fields.isEmpty() ? "" : ", ") + fields + "}" + extra + "}");
    EXPECT_FALSE(plan.isVoid());
    return plan;
}

} // namespace

namespace synth {

class AIIntegrationServiceMacroHeaderTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        host->buildsModules = true;
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
        service->setScopeContext(&host->macros, [] { return std::vector<juce::AudioProcessorGraph::NodeID>{}; });
        osc = add("Oscillator");
        filter = add("Filter");
        ASSERT_TRUE(graph->addConnection({{osc->nodeID, 0}, {filter->nodeID, 0}}));
        Macro macro;
        macro.name = "Wobble Bass";
        macro.collapsed = true;
        macro.members = {osc->properties["uuid"].toString(), filter->properties["uuid"].toString()};
        id = host->macros.add(macro);
    }
    NodeMH add(const juce::String& type) {
        auto node = graph->addNode(AIStateMapper::createModule(type));
        AIStateMapper::ensureNodeUuid(node.get());
        return node;
    }
    void giveAudioOutput() {
        MacroPort port;
        port.nodeUuid = filter->properties["uuid"].toString(); // a port is one of the macro's members
        port.kind = MacroPortKind::AudioCV;
        port.isInput = false;
        host->macros.find(id)->ports.push_back(port);
    }
    MacroFaceHeader header() const {
        const auto* macro = host->macros.find(id);
        return macro->face ? macro->face->header : MacroFaceHeader();
    }

    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
    NodeMH osc, filter;
    juce::String id;
};

TEST_F(AIIntegrationServiceMacroHeaderTest, TheRequestSaysTheAppTakesHeadersAndWhatEachModuleHasNow) {
    const auto body = service->buildProjectRequestBody("give Wobble Bass a large title");
    EXPECT_TRUE((bool)body["macroHeader"]);
    const auto header = body["sounds"][0]["header"];
    EXPECT_EQ(header["icon"].toString(), "none");
    EXPECT_EQ(header["title"].toString(), "normal");
    EXPECT_EQ(header["between"].toString(), "empty");
}

TEST_F(AIIntegrationServiceMacroHeaderTest, ALooseSoundSendsNoHeader) {
    host->macros.remove(id);
    EXPECT_FALSE(service->buildProjectRequestBody("hi")["sounds"][0].hasProperty("header"));
}

TEST_F(AIIntegrationServiceMacroHeaderTest, ApplySetsOnlyTheAskedSettingsAsOneBatch) {
    giveAudioOutput();
    MacroFace face;
    face.header.icon = MacroFaceHeader::Icon::Star;
    host->macros.setFace(id, MacroFaceRef(face));
    const auto plan = planMH("wobble bass", R"("title": "large", "between": "wave")");

    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_EQ(preview.previewText, "Changes the header of Wobble Bass. The sound stays the same.");
    ASSERT_EQ(preview.changeRows.size(), 2u);
    EXPECT_EQ(host->batches, 0) << "the preview changes nothing";

    const auto applied = service->applyProjectEdit(plan);
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(host->batches, 1);
    EXPECT_EQ(header().icon, MacroFaceHeader::Icon::Star) << "not asked, so kept";
    EXPECT_EQ(header().title, MacroFaceHeader::Title::Large);
    EXPECT_EQ(header().between, MacroFaceHeader::Between::Wave);
    ASSERT_TRUE(host->undo.undo());
    EXPECT_EQ(header().title, MacroFaceHeader::Title::Normal);
}

TEST_F(AIIntegrationServiceMacroHeaderTest, AnUnknownWordKeepsTheCurrentSetting) {
    const auto applied = service->applyProjectEdit(planMH("Wobble Bass", R"("icon": "skull")"));
    EXPECT_TRUE(applied.ok) << applied.message;
    EXPECT_TRUE(applied.changesNothing);
    EXPECT_EQ(applied.previewText, "Wobble Bass already has that header.");
    EXPECT_EQ(host->batches, 0) << "no empty undo step";
}

TEST_F(AIIntegrationServiceMacroHeaderTest, NothingToShowIsRefusedWithThePanelsOwnReason) {
    for (const auto& [word, reason] :
         {std::pair{"knobs", macro_face::kNoKnobReason}, std::pair{"wave", macro_face::kNoWaveReason}}) {
        const auto plan = planMH("Wobble Bass", R"("title": "large", "between": ")" + juce::String(word) + "\"");
        const auto preview = service->previewProjectEdit(plan);
        EXPECT_FALSE(preview.ok);
        EXPECT_TRUE(preview.message.contains(reason)) << preview.message;
        EXPECT_EQ(planrejection::plainReason(preview.message), juce::String(reason).replace(":", " -"));
        EXPECT_FALSE(service->applyProjectEdit(plan).ok);
    }
    EXPECT_EQ(host->batches, 0);
    EXPECT_EQ(header().title, MacroFaceHeader::Title::Normal) << "refused whole";
}

TEST_F(AIIntegrationServiceMacroHeaderTest, AModuleThatIsNotThereOrAnotherChangeIsRefused) {
    EXPECT_FALSE(service->applyProjectEdit(planMH("Pad", R"("title": "large")")).ok);
    const auto alsoRemoves = R"(, "remove": [)" + idMH(osc) + "]";
    EXPECT_FALSE(service->applyProjectEdit(planMH("Wobble Bass", R"("title": "large")", alsoRemoves)).ok);
    host->failMacroHeader = true;
    EXPECT_FALSE(service->applyProjectEdit(planMH("Wobble Bass", R"("title": "large")")).ok);
    host->buildsModules = false;
    EXPECT_FALSE(service->previewProjectEdit(planMH("Wobble Bass", R"("title": "large")")).ok);
    EXPECT_NE(graph->getNodeForId(osc->nodeID), nullptr);
}

TEST_F(AIIntegrationServiceMacroHeaderTest, KnobsAndHeaderForOneCardApplyTogether) {
    const auto quick = R"(, "quickControls": {"sound": "Wobble Bass", "members": [)" + idMH(osc) + "," + idMH(filter) +
                       R"(], "controls": [{"node": )" + idMH(filter) + R"(, "param": "cutoff"}]})";
    const auto applied = service->applyProjectEdit(planMH("Wobble Bass", R"("title": "large")", quick));
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(host->batches, 1);
    EXPECT_EQ(header().title, MacroFaceHeader::Title::Large);
    ASSERT_TRUE(host->macros.find(id)->face.has_value());
    EXPECT_EQ(host->macros.find(id)->face->layout.sections.size(), 1u);
}

TEST_F(AIIntegrationServiceMacroHeaderTest, ALocalModelIsOfferedTheKeyOnlyWhenAsked) {
    EXPECT_TRUE(projectgenerate::asksForMacroHeader("put a bolt icon on Wobble Bass"));
    EXPECT_FALSE(projectgenerate::asksForMacroHeader("make the bass wobble more"));
    EXPECT_FALSE(juce::JSON::toString(AIStateMapper::getProjectEditSchema()).contains("macroHeader"));
    EXPECT_TRUE(juce::JSON::toString(AIStateMapper::getProjectEditSchema(false, true)).contains("macroHeader"));
    EXPECT_TRUE(projectgenerate::localProjectRules("App", false, false, false, true).contains("\"macroHeader\""));
    EXPECT_FALSE(projectgenerate::localProjectRules("App").contains("macroHeader"));
}

} // namespace synth

// -- the real app host --------------------------------------------------------------------------

TEST_F(ChannelFlowTest, AHeaderFromTheAssistantIsOneUndoStepOnTheRealCard) {
    MainComponent mc{std::make_unique<MockProviderCFT>()};
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    auto& ai = mc.getAiService();
    const auto added = ai.applyProjectEdit(juce::JSON::parse(R"({"mode": "merge",
        "nodes": [{"id": 9901, "type": "Oscillator"}, {"id": 9902, "type": "Filter"}],
        "connections": [{"src": 9901, "srcPort": 0, "dst": 9902, "dstPort": 0}]})"));
    ASSERT_TRUE(added.ok) << added.message;
    juce::String members, filter;
    for (auto* node : mc.getAudioEngine().getGraph().getNodes()) {
        const auto type = synth::AIStateMapper::getFactoryTypeName(node->getProcessor());
        if (type != "Oscillator" && type != "Filter")
            continue;
        members << (members.isEmpty() ? "" : ",") << (int)node->nodeID.uid;
        if (type == "Filter")
            filter = juce::String((int)node->nodeID.uid);
    }
    // The sound becomes a custom module through the knobs plan, then loses its front again.
    const auto knobs = ai.applyProjectEdit(juce::JSON::parse(
        R"({"mode": "merge", "nodes": [], "connections": [], "quickControls": {"sound": "Wobble Bass", "members": [)" +
        members + R"(], "controls": [{"node": )" + filter + R"(, "param": "cutoff"}]}})"));
    ASSERT_TRUE(knobs.ok) << knobs.message;
    auto& controller = mc.getGraphEditor().getMacroController();
    auto& macros = mc.getGraphEditor().getMacros();
    ASSERT_EQ(macros.getAll().size(), 1u);
    const auto id = macros.getAll().front().id;
    controller.setMacroFace(id, std::nullopt, /*recordUndo=*/true);
    ASSERT_FALSE(macros.find(id)->face.has_value());

    const auto before = snapshotCFT(mc);
    const auto applied = ai.applyProjectEdit(planMH("Wobble Bass", R"("title": "large", "icon": "bolt")"));
    ASSERT_TRUE(applied.ok) << applied.message;
    const auto* macro = macros.find(id);
    ASSERT_TRUE(macro->face.has_value()) << "a faceless card takes the suggested face with the header";
    EXPECT_FALSE(macro->face->layout.sections.empty());
    EXPECT_EQ(macro->face->header.title, synth::MacroFaceHeader::Title::Large);
    EXPECT_EQ(macro->face->header.icon, synth::MacroFaceHeader::Icon::Bolt);
    expectOneUndoStepCFT(mc, before);

    // A later knobs edit puts new controls on the same card and keeps the header it already has.
    auto emptied = *macros.find(id)->face;
    emptied.layout.sections.clear(); // so the knobs plan below has something to add
    controller.setMacroFace(id, synth::MacroFaceRef(emptied), /*recordUndo=*/false);
    const auto more = ai.applyProjectEdit(juce::JSON::parse(
        R"({"mode": "merge", "nodes": [], "connections": [], "quickControls": {"sound": "Wobble Bass",
            "members": [)" +
        members + R"(], "controls": [{"node": )" + filter + R"(, "param": "resonance"}]}})"));
    ASSERT_TRUE(more.ok) << more.message;
    ASSERT_FALSE(more.changesNothing);
    macro = macros.find(id);
    ASSERT_TRUE(macro != nullptr && macro->face.has_value());
    EXPECT_EQ(macro->face->header.title, synth::MacroFaceHeader::Title::Large);
    EXPECT_EQ(macro->face->header.icon, synth::MacroFaceHeader::Icon::Bolt);
}
