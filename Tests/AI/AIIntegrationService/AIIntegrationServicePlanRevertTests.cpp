// A card's Undo and Apply again through the service: one new step on the shared undo stack, computed as a three-way
// revert, so a hand edit made after the apply survives and Cmd+Z / Shift+Cmd+Z round-trip.
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/PlanRevert/PlanTrackRename.h"
#include "AIIntegrationServiceTestFixture.h"
#include "AppUndoManager.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineOps.h"

namespace synth {

namespace {

double param(juce::AudioProcessor* processor, const juce::String& id) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            return ranged->convertFrom0to1(ranged->getValue());
    return -1.0;
}

void setParam(juce::AudioProcessor* processor, const juce::String& id, double value) {
    for (auto* p : processor->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged != nullptr && ranged->paramID == id)
            ranged->setValueNotifyingHost(ranged->convertTo0to1((float)value));
}

} // namespace

class AIIntegrationServicePlanRevertTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
        service->setUndoManager(&host->undo);
        filter = graph->addNode(std::make_unique<FilterModule>());
        filterUid = (int)filter->nodeID.uid;
        filterProcessor = filter->getProcessor();
        setParam(filterProcessor, "cutoff", 2000.0);
        setParam(filterProcessor, "resonance", 0.2);
    }
    // A merge plan that sets the existing Filter's cutoff and resonance.
    juce::var plan() const {
        return juce::JSON::parse(R"({"mode":"merge","nodes":[{"id":)" + juce::String(filterUid) +
                                 R"(,"type":"Filter","params":{"cutoff":800,"resonance":0.6}}],"connections":[]})");
    }
    ProjectEditResult applyPlan() {
        const auto result = service->applyProjectEdit(plan());
        EXPECT_TRUE(result.ok) << result.message;
        return result;
    }
    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
    juce::AudioProcessorGraph::Node::Ptr filter;
    juce::AudioProcessor* filterProcessor = nullptr;
    int filterUid = 0;
};

TEST_F(AIIntegrationServicePlanRevertTest, AnApplyReturnsTheLiveProjectAroundIt) {
    const auto result = applyPlan();
    ASSERT_TRUE(result.liveBefore != nullptr && result.liveAfter != nullptr);
    EXPECT_FALSE(planrevert::sameVar(result.liveBefore->graph, result.liveAfter->graph));
    EXPECT_EQ(result.changeRows.size(), 2u);
    EXPECT_EQ(result.patchLineCount, 1);
}

TEST_F(AIIntegrationServicePlanRevertTest, RowsNameThePartTheSettingAndBothValues) {
    const auto result = service->previewProjectEdit(plan());
    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_EQ(result.changeRows.size(), 2u);
    EXPECT_EQ(result.changeRows[0].part, "Filter");
    EXPECT_EQ(result.changeRows[0].setting, "Cutoff");
    EXPECT_TRUE(result.changeRows[0].before.isNotEmpty());
    EXPECT_NE(result.changeRows[0].before, result.changeRows[0].after);
}

// A row names the card it changes: with a second filter in the project the one the plan turns is "Filter 1", as its
// card reads, even though only it changed.
TEST_F(AIIntegrationServicePlanRevertTest, ARowNumbersThePartWhenTheProjectHasTwoOfItsType) {
    graph->addNode(std::make_unique<FilterModule>());
    const auto result = service->previewProjectEdit(plan());
    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_FALSE(result.changeRows.empty());
    EXPECT_EQ(result.changeRows[0].part, "Filter 1");
}

TEST_F(AIIntegrationServicePlanRevertTest, UndoRevertsOnlyThePlansValuesAndKeepsAHandChange) {
    const auto applied = applyPlan();
    ASSERT_TRUE(applied.liveBefore != nullptr);
    EXPECT_NEAR(param(filterProcessor, "cutoff"), 800.0, 1.0);
    // The user turns something else by hand after the apply.
    setParam(filterProcessor, "drive", 5.0);
    const auto handDrive = param(filterProcessor, "drive");
    const auto current = service->capturePlanSnapshot();
    ASSERT_TRUE(current.has_value());
    std::vector<planrevert::Conflict> conflicts;
    const auto target = planrevert::revert(applied.liveBefore->asVar(), applied.liveAfter->asVar(), current->asVar(),
                                           false, &conflicts);
    EXPECT_TRUE(conflicts.empty());
    const auto steps = host->batches;
    const auto result = service->restorePlanSnapshot(planrevert::PlanSnapshot::fromVar(target));
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(host->batches, steps + 1) << "one batch, so one undo step";
    auto* restored = graph->getNodeForId(filter->nodeID)->getProcessor();
    EXPECT_NEAR(param(restored, "cutoff"), 2000.0, 1.0);
    EXPECT_NEAR(param(restored, "resonance"), 0.2, 0.01);
    EXPECT_NEAR(param(restored, "drive"), handDrive, 0.01);
}

TEST_F(AIIntegrationServicePlanRevertTest, CmdZBringsThePlanBackAndRedoUndoesItAgain) {
    const auto applied = applyPlan();
    ASSERT_TRUE(applied.liveBefore != nullptr);
    const auto before = *applied.liveBefore;
    ASSERT_TRUE(service->restorePlanSnapshot(before).ok);
    EXPECT_NEAR(param(graph->getNodeForId(filter->nodeID)->getProcessor(), "cutoff"), 2000.0, 1.0);

    ASSERT_TRUE(host->undo.undo()) << "Cmd+Z after the card's Undo";
    EXPECT_NEAR(param(graph->getNodeForId(filter->nodeID)->getProcessor(), "cutoff"), 800.0, 1.0);
    ASSERT_TRUE(host->undo.redo()) << "Shift+Cmd+Z";
    EXPECT_NEAR(param(graph->getNodeForId(filter->nodeID)->getProcessor(), "cutoff"), 2000.0, 1.0);
}

// The chat follows Cmd+Z through this hook. During its own step it is still moving its cards, so it must not hear it.
TEST_F(AIIntegrationServicePlanRevertTest, TheChatsSettledHookRunsAfterCmdZButNotAfterItsOwnSteps) {
    int calls = 0;
    const auto handle = service->addUndoSettledHook([&calls] { ++calls; });
    const auto applied = applyPlan();
    ASSERT_TRUE(applied.liveBefore != nullptr);
    ASSERT_TRUE(service->restorePlanSnapshot(*applied.liveBefore).ok);
    EXPECT_EQ(calls, 0);
    ASSERT_TRUE(host->undo.undo());
    EXPECT_EQ(calls, 1);
}

// A step that only turns knobs frees no module, so the editor may keep every card.
TEST_F(AIIntegrationServicePlanRevertTest, ARestoreThatOnlyWritesValuesAsksNobodyToLetGo) {
    struct Spy : AIIntegrationService::Listener {
        void aiPatchAboutToApply() override { order += "A"; }
        void aiRestoreAboutToStart() override { order += "S"; }
        void aiPatchApplied() override { order += "B"; }
        juce::String order;
    } spy;
    const auto applied = applyPlan();
    ASSERT_TRUE(applied.liveBefore != nullptr);
    service->addListener(&spy);
    ASSERT_TRUE(service->restorePlanSnapshot(*applied.liveBefore).ok);
    EXPECT_EQ(spy.order, "SB");
    service->removeListener(&spy);
}

TEST_F(AIIntegrationServicePlanRevertTest, ApplyAgainOverridesAHandEditOfTheSameSetting) {
    const auto applied = applyPlan();
    ASSERT_TRUE(applied.liveBefore != nullptr);
    ASSERT_TRUE(service->restorePlanSnapshot(*applied.liveBefore).ok);
    setParam(graph->getNodeForId(filter->nodeID)->getProcessor(), "cutoff", 5000.0);
    const auto current = service->capturePlanSnapshot();
    const auto target =
        planrevert::revert(applied.liveAfter->asVar(), applied.liveBefore->asVar(), current->asVar(), false);
    ASSERT_TRUE(service->restorePlanSnapshot(planrevert::PlanSnapshot::fromVar(target)).ok);
    EXPECT_NEAR(param(graph->getNodeForId(filter->nodeID)->getProcessor(), "cutoff"), 800.0, 1.0);
}

TEST_F(AIIntegrationServicePlanRevertTest, UndoOfAPlanThatAddedAModuleRemovesItAndTheEditorIsToldFirst) {
    struct Spy : AIIntegrationService::Listener {
        void aiPatchAboutToApply() override { order += "A"; }
        void aiPatchApplied() override { order += "B"; }
        juce::String order;
    } spy;
    service->addListener(&spy);
    const auto added = service->applyProjectEdit(
        juce::JSON::parse(R"({"mode":"merge","nodes":[{"id":9001,"type":"Reverb"}],"connections":[]})"));
    ASSERT_TRUE(added.ok) << added.message;
    ASSERT_TRUE(added.liveBefore != nullptr);
    const int count = graph->getNumNodes();
    spy.order = {};
    ASSERT_TRUE(service->restorePlanSnapshot(*added.liveBefore).ok);
    EXPECT_EQ(graph->getNumNodes(), count - 1);
    EXPECT_EQ(spy.order, "AB");
    service->removeListener(&spy);
}

} // namespace synth

// Adding a plan on top of tracks of the same names: the renamed plan must pass the real timeline grammar and land its
// clips on the NEW tracks, not the old ones.
namespace synth::planrevert {

namespace {

constexpr const char* kSong = R"({"timelineOps": [
    {"op": "addTrack", "kind": "midi", "name": "Bass"},
    {"op": "addTrack", "kind": "midi", "name": "Lead"},
    {"op": "placeClips", "track": "Bass", "clips": [
      {"startBeat": 0, "lengthBeats": 4, "name": "A", "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 36}]}]},
    {"op": "placeClips", "track": "Lead", "clips": [
      {"startBeat": 0, "lengthBeats": 4, "name": "B", "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 72}]}]},
    {"op": "clearRange", "startBeat": 16, "endBeat": 32, "tracks": ["Bass"]}]})";

class PlanTrackRenameTest : public ::testing::Test {
protected:
    std::vector<juce::String> names() const {
        std::vector<juce::String> result;
        for (const auto& track : doc.getTracks())
            result.push_back(track.name);
        return result;
    }
    const Track* track(const juce::String& name) const {
        for (const auto& t : doc.getTracks())
            if (t.name == name)
                return &t;
        return nullptr;
    }
    TimelineDoc doc;
    juce::AudioProcessorGraph graph;
    AppUndoManager undo;
};

} // namespace

TEST_F(PlanTrackRenameTest, ThePlanAppliedTwiceFailsWithoutARenameAndAddsOnTopWithOne) {
    const auto plan = juce::JSON::parse(kSong);
    ASSERT_TRUE(TimelineOps::apply(plan, doc, graph, undo).ok);
    EXPECT_FALSE(TimelineOps::validate(plan, doc, graph).ok) << "the engine keeps refusing a second \"Bass\"";

    const auto renamed = renameClashingTracks(plan, names());
    ASSERT_EQ(renamed.renames.size(), 2u);
    EXPECT_EQ(renamed.renames[0].second, "Bass 2");
    EXPECT_EQ(renamed.renames[1].second, "Lead 2");
    const auto result = TimelineOps::apply(renamed.plan, doc, graph, undo);
    ASSERT_TRUE(result.ok) << result.message;

    ASSERT_NE(track("Bass 2"), nullptr);
    ASSERT_NE(track("Lead 2"), nullptr);
    ASSERT_EQ(track("Bass 2")->clips.size(), 1u) << "the clips land on the new track";
    EXPECT_EQ(track("Bass")->clips.size(), 1u) << "and the old one keeps just its own";
    EXPECT_EQ(doc.getTracks().size(), 4u);
}

TEST_F(PlanTrackRenameTest, ThePlanItselfIsLeftAsItWasAndNoClashChangesNothing) {
    const auto plan = juce::JSON::parse(kSong);
    const auto before = juce::JSON::toString(plan);
    EXPECT_TRUE(renameClashingTracks(plan, {"Bass"}).renames.size() == 1u);
    EXPECT_EQ(juce::JSON::toString(plan), before);
    EXPECT_TRUE(renameClashingTracks(plan, {"Drums"}).renames.empty());
    EXPECT_TRUE(addedOnTopNotice(renameClashingTracks(plan, {"Drums"})).isEmpty());
}

TEST_F(PlanTrackRenameTest, NumbersSkipNamesAlreadyTakenAndTheNoticeNamesTheNewTracks) {
    const auto renamed = renameClashingTracks(juce::JSON::parse(kSong), {"Bass", "Bass 2", "Lead"});
    ASSERT_EQ(renamed.renames.size(), 2u);
    EXPECT_EQ(renamed.renames[0].second, "Bass 3");
    EXPECT_EQ(addedOnTopNotice(renamed),
              "Added on top: this song's tracks were still there, so the new ones are named Bass 3, Lead 2. One Undo "
              "takes it back.");
}

} // namespace synth::planrevert
