// An edit plan with a few bad details is repaired, not refused
// (docs/ai/timeline-ops.md#one-bad-detail-does-not-sink-the-plan): a writeLane on a node the response never creates, on
// a setting its module lacks, or on a repeated id is skipped; a value outside the range is clamped; and the plan is
// still refused for too many bad details, for a bad detail that leaves no notes, and with the response's own op index
// in the message.
#include "AI/AIIntegrationService/AIIntegrationServiceInternal.h"
#include "AIIntegrationServiceTestFixture.h"
#include "AppUndoManager.h"
#include "Modules/FilterModule.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineOps.h"

namespace synth {

namespace {

juce::var parse(const juce::String& json) {
    const juce::var value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << "test JSON did not parse: " << json;
    return value;
}

// A Bass track with a Filter insert (7002), one clip of notes, then `extraOps` (comma first, or empty).
juce::var planWith(const juce::String& extraOps, const juce::String& patch = "\"nodes\": [], \"connections\": []",
                   const juce::String& insertId = "7002") {
    return parse("{\"mode\": \"merge\", " + patch + R"(, "timelineOps": [
        {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 7001,
         "inserts": [{"type": "Filter", "id": )" +
                 insertId + R"(}]},
        {"op": "placeClips", "track": "Bass", "clips": [{"startBeat": 0, "lengthBeats": 4, "notes": [
            {"startBeat": 0, "lengthBeats": 1, "pitch": 36, "velocity": 100}]}]})" +
                 extraOps + "]}");
}

juce::String lane(const juce::String& nodeRef, const juce::String& paramId, double value) {
    return R"(, {"op": "writeLane", )" + nodeRef + R"(, "paramId": ")" + paramId +
           R"(", "points": [{"beat": 0, "value": 400}, {"beat": 8, "value": )" + juce::String(value) + "}]}";
}

const AutomationLane* firstLane(const TimelineDoc& doc) {
    for (const auto& track : doc.getTracks())
        if (!track.lanes.empty())
            return &track.lanes.front();
    return nullptr;
}

int laneCount(const TimelineDoc& doc) {
    int count = 0;
    for (const auto& track : doc.getTracks())
        count += static_cast<int>(track.lanes.size());
    return count;
}

} // namespace

class AIIntegrationServiceProjectEditSkipTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
    }

    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
};

TEST_F(AIIntegrationServiceProjectEditSkipTest, APlanWithNothingToRepairCarriesNoNotes) {
    const auto plan = planWith(lane("\"nodeId\": 7002", "cutoff", 3000));
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.notes.isEmpty());
    EXPECT_EQ(preview.skippedCount + preview.adjustedCount, 0);
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ALaneOnANodeTheResponseNeverCreatesIsSkipped) {
    const auto plan = planWith(lane("\"nodeId\": 42", "gain", 3000) + lane("\"nodeId\": 7002", "cutoff", 3000));
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_EQ(preview.skippedCount, 1);
    ASSERT_EQ(preview.notes.size(), 1);
    EXPECT_TRUE(preview.notes[0].contains("never created")) << preview.notes[0];

    const auto applied = service->applyProjectEdit(plan);
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(applied.skippedCount, 1);
    EXPECT_EQ(laneCount(doc), 1) << "the good lane landed; the bad one did not";
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ALaneOnASettingTheModuleLacksIsSkipped) {
    const auto plan = planWith(lane("\"nodeId\": 7002", "wobble", 3) + lane("\"nodeId\": 7002", "cutoff", 3000));
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_EQ(preview.skippedCount, 1);
    ASSERT_EQ(preview.notes.size(), 1);
    EXPECT_TRUE(preview.notes[0].contains("setting the Filter doesn't have")) << preview.notes[0];

    ASSERT_TRUE(service->applyProjectEdit(plan).ok);
    ASSERT_EQ(laneCount(doc), 1);
    EXPECT_EQ(firstLane(doc)->paramId, "cutoff");
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ALaneValueOutsideTheRangeIsClampedNotSkipped) {
    const auto plan = planWith(lane("\"nodeId\": 7002", "cutoff", 1.0e9));
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_EQ(preview.skippedCount, 0);
    EXPECT_EQ(preview.adjustedCount, 1);
    ASSERT_EQ(preview.notes.size(), 1);
    EXPECT_TRUE(preview.notes[0].contains("brought back into its")) << preview.notes[0];

    ASSERT_TRUE(service->applyProjectEdit(plan).ok);
    const auto* written = firstLane(doc);
    ASSERT_NE(written, nullptr);
    ASSERT_EQ(written->points.size(), 2u);
    EXPECT_DOUBLE_EQ(written->points.back().value, static_cast<double>(written->range.maxValue));
    EXPECT_LT(written->points.back().value, 1.0e9);
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ARepeatedInsertIdIsLeftOutAndLanesNamingItAreSkipped) {
    // Insert id 5 repeats a patch node id: the track is still built, the id binds nothing, and a lane naming 5
    // could mean either module, so it is skipped too.
    const auto plan = planWith(lane("\"nodeId\": 5", "cutoff", 3000),
                               "\"nodes\": [{\"id\": 5, \"type\": \"LFO\"}], \"connections\": []", "5");
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_EQ(preview.skippedCount, 1);
    EXPECT_EQ(preview.adjustedCount, 1);
    ASSERT_EQ(preview.notes.size(), 2);
    EXPECT_TRUE(preview.notes[0].contains("left out")) << preview.notes[0];
    EXPECT_TRUE(preview.notes[1].contains("used twice")) << preview.notes[1];
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ThreeBadDetailsAreRepairedAndFourRefuseThePlan) {
    juce::String three;
    for (int i = 0; i < 3; ++i)
        three += lane("\"nodeId\": 42", "gain", 3000);
    const auto four = three + lane("\"nodeId\": 43", "gain", 3000);
    const auto ok = service->previewProjectEdit(planWith(three));
    ASSERT_TRUE(ok.ok) << ok.message;
    EXPECT_EQ(ok.skippedCount, 3);

    const auto refused = service->previewProjectEdit(planWith(four));
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.message.contains("is not a node this response creates")) << refused.message;
    EXPECT_TRUE(refused.message.startsWith("timelineOps[2] (writeLane)")) << refused.message;
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, AnUnknownSettingCountsTowardTheLimitToo) {
    const auto plan = planWith(lane("\"nodeId\": 7002", "a", 1) + lane("\"nodeId\": 7002", "b", 1) +
                               lane("\"nodeId\": 7002", "c", 1) + lane("\"nodeId\": 7002", "d", 1));
    const auto refused = service->previewProjectEdit(plan);
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.message.contains("which module \"Filter\" does not have")) << refused.message;
    EXPECT_EQ(laneCount(doc), 0);
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ABadDetailThatLeavesNoNotesRefusesThePlan) {
    const auto plan = parse(R"({"mode": "merge", "nodes": [], "connections": [], "timelineOps": [
        {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator",
         "inserts": [{"type": "Filter", "id": 7002}]},
        {"op": "writeLane", "nodeId": 42, "paramId": "gain", "points": [{"beat": 0, "value": 400}]}]})");
    const auto refused = service->previewProjectEdit(plan);
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.message.contains("is not a node this response creates")) << refused.message;
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ABadDetailOnAPlanWithOnlyThatOpRefusesIt) {
    const auto refused = service->previewProjectEdit(parse(R"({"timelineOps": [
        {"op": "writeLane", "nodeId": 42, "paramId": "gain", "points": [{"beat": 0, "value": 400}]}]})"));
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.message.contains("is not a node this response creates")) << refused.message;
}

TEST_F(AIIntegrationServiceProjectEditSkipTest,
       AnInstrumentIdThatRepeatsAPatchNodeIdIsLeftOutAndAMalformedOneStillRefuses) {
    const auto refused = service->previewProjectEdit(
        parse(R"({"mode": "merge", "nodes": [{"id": 7001, "type": "LFO"}], "connections": [], "timelineOps": [
        {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 7001},
        {"op": "placeClips", "track": "Bass", "clips": [{"startBeat": 0, "lengthBeats": 4, "notes": [
            {"startBeat": 0, "lengthBeats": 1, "pitch": 36, "velocity": 100}]}]}]})"));
    ASSERT_TRUE(refused.ok) << refused.message;
    EXPECT_TRUE(refused.notes.joinIntoString("\n").contains("left out")) << refused.notes.joinIntoString("\n");

    const auto malformed =
        service->previewProjectEdit(parse(R"({"mode": "merge", "nodes": [], "connections": [], "timelineOps": [
        {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": "one"}]})"));
    EXPECT_FALSE(malformed.ok);
}

// Messages keep the response's own index even after an earlier op left the list.
TEST_F(AIIntegrationServiceProjectEditSkipTest, RenumberingFollowsTheOpsThatStay) {
    const auto plan =
        planWith(lane("\"nodeId\": 42", "gain", 3000) +
                 R"(, {"op": "placeClips", "track": "Nowhere", "clips": [{"startBeat": 0, "lengthBeats": 4}]})");
    const auto refused = service->previewProjectEdit(plan);
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.message.startsWith("timelineOps[3] (placeClips)")) << refused.message;
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, ARepairedPlanStillUndoesAsOneStep) {
    const auto plan = planWith(lane("\"nodeId\": 42", "gain", 3000) + lane("\"nodeId\": 7002", "cutoff", 1.0e9));
    const auto applied = service->applyProjectEdit(plan);
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(host->batches, 1);
    ASSERT_TRUE(host->undo.undo());
    EXPECT_FALSE(host->undo.canUndo());
    EXPECT_EQ(laneCount(doc), 0);
}

// A small model adds "nodeId" (which only writeLane reads) to addInstrumentTrack; the plan drops it with a note
// instead of TimelineOps refusing the whole plan over an unknown field.
TEST_F(AIIntegrationServiceProjectEditSkipTest, AStrayNodeIdOnAnInstrumentTrackIsLeftOut) {
    const auto plan = parse(R"({"mode": "merge", "nodes": [], "connections": [], "timelineOps": [
        {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 7001, "nodeId": 2},
        {"op": "placeClips", "track": "Bass", "clips": [{"startBeat": 0, "lengthBeats": 4, "notes": [
            {"startBeat": 0, "lengthBeats": 1, "pitch": 36, "velocity": 100}]}]}]})");
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.notes.joinIntoString("\n").contains("stray module id")) << preview.notes.joinIntoString("\n");

    const auto applied = service->applyProjectEdit(plan);
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(doc.getTracks().size(), 1u);
}

// a local model adds an "envelope" to a Drum Kit or Sampler track, which shapes its own sound; the plan drops
// it with a note instead of TimelineOps refusing the whole plan. An Oscillator track keeps its envelope.
TEST_F(AIIntegrationServiceProjectEditSkipTest, AnEnvelopeOnADrumKitOrSamplerTrackIsLeftOut) {
    for (const juce::String instrument : {"Drum Kit", "Sampler"}) {
        const auto plan = parse(R"({"mode": "merge", "nodes": [], "connections": [], "timelineOps": [
            {"op": "addInstrumentTrack", "name": "Kick", "instrument": ")" +
                                instrument + R"(", "instrumentId": 7001,
             "envelope": {"id": 7002, "params": {"attack": 0.01, "decay": 0.3, "sustain": 0.8, "release": 0.2}}}]})");
        const auto preview = service->previewProjectEdit(plan);
        ASSERT_TRUE(preview.ok) << instrument << ": " << preview.message;
        EXPECT_TRUE(preview.notes.joinIntoString("\n").contains("an envelope on a " + instrument +
                                                                " track was left out: it shapes its own sound"))
            << preview.notes.joinIntoString("\n");
        EXPECT_FALSE(plan["timelineOps"][0].getDynamicObject()->hasProperty("envelope")) << instrument;
    }
}

TEST_F(AIIntegrationServiceProjectEditSkipTest, AnEnvelopeOnAnOscillatorTrackIsKept) {
    const auto plan = parse(R"({"mode": "merge", "nodes": [], "connections": [], "timelineOps": [
        {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 7001,
         "envelope": {"id": 7002, "params": {"attack": 0.01, "decay": 0.3, "sustain": 0.8, "release": 0.2}}}]})");
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_FALSE(preview.notes.joinIntoString("\n").contains("envelope on a"));
    EXPECT_TRUE(plan["timelineOps"][0].getDynamicObject()->hasProperty("envelope"));
}

// Regression test for FRO2098: three refusals a local model's real answers hit (eval run levers123-project-e4b).
// A filter envelope aimed at an id nothing defines (the id the model also wrote as the track's "nodeId") is pointed at
// the new track's Filter.
TEST_F(AIIntegrationServiceProjectEditSkipTest, AFilterModulationAtAnUndefinedIdUsesTheNewTracksFilter) {
    const auto plan = parse(R"({"nodes": [{"id": 3, "type": "ADSR", "params": {}}], "connections": [],
        "modulations": [{"source": 3, "dest": 2, "destParam": "cutoff"}],
        "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 1,
          "instrumentParams": {"waveform": "Saw", "level": 0.4},
          "envelope": {"id": 4, "params": {"attack": 0.01, "decay": 0.3, "sustain": 0.8, "release": 0.2}},
          "nodeId": 2}]})");
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.notes.joinIntoString("\n").contains("new track's Filter"))
        << preview.notes.joinIntoString("\n");
    ASSERT_TRUE(service->applyProjectEdit(plan).ok);
    EXPECT_EQ(doc.getTracks().size(), 1u);
}

// With a Filter insert already on the track, the modulation takes that insert's id instead of adding a second one.
TEST_F(AIIntegrationServiceProjectEditSkipTest, AFilterModulationAtAnUndefinedIdReusesTheTracksFilterInsert) {
    const auto plan = parse(R"({"nodes": [{"id": 3, "type": "ADSR", "params": {}}], "connections": [],
        "modulations": [{"source": 3, "dest": 99, "destParam": "cutoff"}],
        "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator",
          "inserts": [{"type": "Filter", "id": 7002}]}]})");
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    ASSERT_TRUE(service->applyProjectEdit(plan).ok);
}

// A cutoff aimed at the track's own instrument (the model swapped the instrument and Filter ids) goes to its Filter.
TEST_F(AIIntegrationServiceProjectEditSkipTest, ACutoffModulationAtTheInstrumentIdGoesToTheTracksFilter) {
    const auto plan = parse(R"({"nodes": [], "connections": [], "mode": "merge",
        "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 2,
          "inserts": [{"type": "Filter", "id": 1, "params": {"cutoff": 400}}],
          "envelope": {"id": 3, "params": {"attack": 0.01}}}],
        "modulations": [{"source": 3, "dest": 2, "destParam": "cutoff"}]})");
    const auto preview = service->previewProjectEdit(plan);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.notes.joinIntoString("\n").contains("new track's Filter"));
    ASSERT_TRUE(service->applyProjectEdit(plan).ok);
}

// Two new tracks: which Filter is meant is unclear, so the refusal stands.
TEST_F(AIIntegrationServiceProjectEditSkipTest, AFilterModulationAtAnUndefinedIdWithTwoNewTracksIsStillRefused) {
    const auto refused = service->previewProjectEdit(parse(R"({"nodes": [{"id": 3, "type": "ADSR", "params": {}}],
        "connections": [], "modulations": [{"source": 3, "dest": 2, "destParam": "cutoff"}],
        "timelineOps": [
          {"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator"},
          {"op": "addInstrumentTrack", "name": "Lead", "instrument": "Oscillator"}]})"));
    EXPECT_FALSE(refused.ok);
    EXPECT_TRUE(refused.message.contains("unknown destination node id")) << refused.message;
}

// An id repeated on the track's envelope and a patch node: the patch node keeps it, the plan runs.
TEST_F(AIIntegrationServiceProjectEditSkipTest, AnEnvelopeIdThatRepeatsAPatchNodeIdDoesNotRefuseATrackOnlyPlan) {
    const auto preview = service->previewProjectEdit(parse(R"({"nodes": [
          {"id": 1, "type": "ADSR", "params": {"attack": 0.5}}, {"id": 2, "type": "Filter", "params": {"cutoff": 600}}],
        "connections": [], "modulations": [{"source": 1, "dest": 2, "destParam": "cutoff"}],
        "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 100,
          "envelope": {"id": 1, "params": {"attack": 0.01}}}]})"));
    ASSERT_TRUE(preview.ok) << preview.message;
}

} // namespace synth

namespace synth {

// The rows an edit plan's card lists: the kind of each change (patch and timeline), where a note lands (its row, or
// the "Not done" line), what goes with a removed module, and a plan too long to list.

namespace {

using Effect = planplace::Effect;

int countOf(const std::vector<PlanChangeRow>& rows, Effect effect) {
    int count = 0;
    for (const auto& row : rows)
        count += row.effect == effect ? 1 : 0;
    return count;
}

juce::var chorusPatch(bool withChorus) {
    return juce::JSON::parse(
        juce::String(R"({"nodes":[{"id":1,"uuid":"a","type":"Oscillator"},{"id":3,"uuid":"c","type":"Audio Output"})") +
        (withChorus ? R"(,{"id":2,"uuid":"b","type":"Chorus"}],"connections":[)"
                      R"({"src":1,"srcPort":0,"dst":2,"dstPort":0},{"src":2,"srcPort":0,"dst":3,"dstPort":0}]})"
                    : R"(],"connections":[]})"));
}

} // namespace

class AIIntegrationServicePlanRowsTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
    }
    ProjectEditResult preview(const char* json) {
        const auto result = service->previewProjectEdit(juce::JSON::parse(json));
        EXPECT_TRUE(result.ok) << result.message;
        return result;
    }
    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
};

TEST_F(AIIntegrationServicePlanRowsTest, TimelineChangesAreRowsAndADroppedCurveIsNotDone) {
    const auto result = preview(R"({"mode":"merge","nodes":[],"connections":[],"timelineOps":[
        {"op":"addInstrumentTrack","name":"Bass","instrument":"Oscillator","inserts":[{"type":"Filter","id":7002}]},
        {"op":"placeClips","track":"Bass","clips":[{"startBeat":0,"lengthBeats":4,"notes":[
            {"startBeat":0,"lengthBeats":1,"pitch":36,"velocity":100}]}]},
        {"op":"setTempo","bpm":100},
        {"op":"writeLane","nodeId":7002,"paramId":"wobble","points":[{"beat":0,"value":1}]}]})");

    ASSERT_EQ(result.changeRows.size(), 3u);
    EXPECT_EQ(result.changeRows[0].effect, Effect::added);
    EXPECT_EQ(result.changeRows[0].kind, songsteps::StepKind::track);
    EXPECT_EQ(result.changeRows[1].effect, Effect::added);
    EXPECT_TRUE(result.changeRows[1].setting.contains("bar 1")) << result.changeRows[1].setting;
    EXPECT_FALSE(result.changeRows[1].setting.contains("beat")) << result.changeRows[1].setting;
    EXPECT_EQ(result.changeRows[2].effect, Effect::changed);
    EXPECT_EQ(result.patchLineCount, result.previewLines.size()) << "the rows stand in for every sentence";
    EXPECT_TRUE(result.notDone.startsWith("Not done: ")) << result.notDone;
}

TEST_F(AIIntegrationServicePlanRowsTest, AReplacingPatchSaysWhatItRemovesAboveWhatItAdds) {
    graph->addNode(std::make_unique<FilterModule>());
    const auto result = preview(R"({"mode":"replace","nodes":[{"id":1,"type":"Oscillator"},
        {"id":2,"type":"Audio Output"}],"connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})");

    ASSERT_FALSE(result.changeRows.empty());
    EXPECT_EQ(result.changeRows[0].effect, Effect::removed);
    EXPECT_EQ(result.changeRows[0].part, "Current patch");
    EXPECT_GE(countOf(result.changeRows, Effect::added), 2);
}

TEST_F(AIIntegrationServicePlanRowsTest, CablesLostWithAModuleFoldIntoItsRow) {
    projectedit::RunResult run;
    run.merge = true;
    run.patchBefore = chorusPatch(true);
    run.patchAfter = chorusPatch(false);
    const auto rows = projectedit::buildChangeRows(run, *graph);

    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].effect, Effect::removed);
    EXPECT_EQ(rows[0].setting, "and its 2 cables");
}

TEST_F(AIIntegrationServicePlanRowsTest, ANoteLandsOnTheRowOfItsOp) {
    projectedit::RunResult run;
    run.effects.push_back({Effect::added, songsteps::StepKind::automation, "Filter cutoff", "bars 1-4", 2});
    run.notes.push_back({projectedit::PlanNote::Kind::Clamped, {}, "a value was moved into range", 2});
    const auto rows = projectedit::buildChangeRows(run, *graph);

    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].reason, "a value was moved into range");
}

TEST_F(AIIntegrationServicePlanRowsTest, AModuleTheAppSwitchedOnIsAnUpdatedRow) {
    auto node = graph->addNode(std::make_unique<FilterModule>());
    projectedit::RunResult run;
    run.notes.push_back({projectedit::PlanNote::Kind::Repaired,
                         {},
                         projectedit::kChangedWasOff,
                         -1,
                         AIStateMapper::ensureNodeUuid(node.get()),
                         true});
    const auto rows = projectedit::buildChangeRows(run, *graph);

    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].effect, Effect::changed);
    EXPECT_EQ(rows[0].before, "Off");
    EXPECT_EQ(rows[0].after, "On");
    EXPECT_EQ(rows[0].reason, projectedit::kChangedWasOff);
}

TEST_F(AIIntegrationServicePlanRowsTest, PastTheLimitEachKindIsOneRowWithItsCount) {
    projectedit::RunResult run;
    for (int i = 0; i < 30; ++i)
        run.effects.push_back({Effect::added, songsteps::StepKind::module, "Module", {}, i});
    const auto rows = projectedit::buildChangeRows(run, *graph);

    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].part, "30 modules");
}

TEST_F(AIIntegrationServicePlanRowsTest, AReplacingPlanPastTheLimitStillSaysWhatItRemoves) {
    projectedit::RunResult run;
    run.patchBefore = chorusPatch(true);
    run.patchAfter = chorusPatch(false);
    for (int i = 0; i < 30; ++i)
        run.effects.push_back({Effect::added, songsteps::StepKind::track, "Track", {}, i});
    const auto rows = projectedit::buildChangeRows(run, *graph);

    ASSERT_FALSE(rows.empty());
    EXPECT_EQ(rows[0].effect, Effect::removed);
    EXPECT_EQ(rows[0].part, "Current patch");
    EXPECT_TRUE(rows[0].setting.contains("module")) << rows[0].setting;
}

} // namespace synth
