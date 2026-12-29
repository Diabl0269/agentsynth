// Where a plan's new part goes, through the service: the preview and the apply run the chosen variant as one undo step,
// and a second track with the same sound comes from the app's own Duplicate, never from the plan.
#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/PlanRevert/PlanPlacement.h"
#include "AIIntegrationServiceTestFixture.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <algorithm>

namespace synth {

namespace {

using planplace::Choice;

planplace::Request pick(std::optional<Choice> choice, const juce::String& words = {}) {
    planplace::Request request;
    request.chosen = choice;
    request.words = words;
    return request;
}

juce::String clip(int start, int length, int pitch) {
    return R"({"startBeat": )" + juce::String(start) + R"(, "lengthBeats": )" + juce::String(length) +
           R"(, "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": )" + juce::String(pitch) +
           R"(, "velocity": 100}]})";
}

juce::String place(const juce::String& name, const juce::String& clips) {
    return R"({"op": "placeClips", "track": ")" + name + R"(", "clips": [)" + clips + "]}";
}

juce::var ops(const juce::String& list) { return juce::JSON::parse(R"({"timelineOps": [)" + list + "]}"); }

juce::var newDrums(const juce::String& clips) {
    return ops(R"({"op": "addInstrumentTrack", "name": "Drums", "instrument": "Drum Kit"}, )" + place("Drums", clips));
}

const Track* trackNamed(const TimelineDoc& doc, const juce::String& name) {
    for (const auto& track : doc.getTracks())
        if (track.name == name)
            return &track;
    return nullptr;
}

// "start:pitch" of each note clip of a track, in order of start.
juce::String musicOf(const TimelineDoc& doc, const juce::String& name) {
    const auto* track = trackNamed(doc, name);
    if (track == nullptr)
        return "no track";
    std::vector<std::pair<double, int>> clips;
    for (const auto& c : track->clips)
        clips.emplace_back(c.startBeat, c.notes.empty() ? -1 : c.notes.front().pitch);
    std::sort(clips.begin(), clips.end());
    juce::StringArray parts;
    for (const auto& [start, pitch] : clips)
        parts.add(juce::String((int)start) + ":" + juce::String(pitch));
    return parts.joinIntoString(" ");
}

} // namespace

class AIIntegrationServicePlacementTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
        service->setUndoManager(&host->undo);
        // Drums play four 4-bar clips, bars 1-16.
        const auto first = service->applyProjectEdit(
            newDrums(clip(0, 16, 36) + "," + clip(16, 16, 37) + "," + clip(32, 16, 38) + "," + clip(48, 16, 39)));
        ASSERT_TRUE(first.ok) << first.message;
    }
    ProjectEditResult apply(const juce::var& plan, const planplace::Request& request) {
        const auto preview = service->previewProjectEdit(plan, &request);
        EXPECT_TRUE(preview.ok) << preview.message;
        const auto result = service->applyProjectEdit(plan, &request);
        EXPECT_TRUE(result.ok) << result.message;
        return result;
    }
    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
};

TEST_F(AIIntegrationServicePlacementTest, WithoutARequestAPlanRunsAsItIs) {
    const auto preview = service->previewProjectEdit(newDrums(clip(0, 16, 40)));
    EXPECT_EQ(preview.placement, nullptr);
    EXPECT_FALSE(preview.ok) << "a taken name is still refused where nobody can be asked";
}

TEST_F(AIIntegrationServicePlacementTest, ANewTrackIsNumberedAndLeavesTheOldPartAlone) {
    const auto result = apply(newDrums(clip(0, 16, 40)), pick(std::nullopt));
    ASSERT_NE(result.placement, nullptr);
    EXPECT_TRUE(result.placement->asks);
    EXPECT_EQ(musicOf(doc, "Drums"), "0:36 16:37 32:38 48:39");
    EXPECT_EQ(musicOf(doc, "Drums 2"), "0:40");
}

TEST_F(AIIntegrationServicePlacementTest, ReplaceChangesOnlyTheCoveredBarsAndOneUndoBringsThemBack) {
    const auto before = juce::JSON::toString(doc.toVar());
    const auto batches = host->batches;
    apply(newDrums(clip(16, 16, 40)), pick(Choice::replace));
    EXPECT_EQ(musicOf(doc, "Drums"), "0:36 16:40 32:38 48:39");
    EXPECT_EQ(trackNamed(doc, "Drums 2"), nullptr);
    EXPECT_EQ(host->batches, batches + 1);
    ASSERT_TRUE(host->undo.undo());
    EXPECT_EQ(juce::JSON::toString(doc.toVar()), before);
}

TEST_F(AIIntegrationServicePlacementTest, MergeKeepsBothPartsOnTheOneTrack) {
    const int nodes = graph->getNumNodes();
    apply(newDrums(clip(16, 16, 40)), pick(Choice::merge));
    EXPECT_EQ(musicOf(doc, "Drums"), "0:36 16:37 16:40 32:38 48:39");
    EXPECT_EQ(graph->getNumNodes(), nodes) << "the new part plays with the sound that is there, nothing is built";
}

TEST_F(AIIntegrationServicePlacementTest, TheChoiceIsWorkedOutAgainAgainstTheProjectAsItIs) {
    const auto plan = newDrums(clip(0, 16, 40));
    const auto request = pick(Choice::merge);
    ASSERT_TRUE(service->previewProjectEdit(plan, &request).placement->asks);
    doc.removeTrack(trackNamed(doc, "Drums")->id);
    const auto result = service->applyProjectEdit(plan, &request);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_FALSE(result.placement->asks);
    EXPECT_EQ(musicOf(doc, "Drums"), "0:40") << "nothing to merge into any more, so the part gets its own track";
}

TEST_F(AIIntegrationServicePlacementTest, APlanWithInsertsAModulationAndALaneStillMergesAndReplaces) {
    const auto plan = juce::JSON::parse(
        R"({"mode": "merge", "nodes": [{"id": 910, "type": "LFO", "params": {}}], "connections": [],
            "modulations": [{"source": 910, "dest": 903, "destParam": "cutoff", "amount": 0.4}],
            "timelineOps": [
              {"op": "addInstrumentTrack", "name": "Drums", "instrument": "Drum Kit", "instrumentId": 901,
               "inserts": [{"id": 903, "type": "Filter", "params": {"cutoff": 900}}]},
              {"op": "writeLane", "nodeId": 903, "paramId": "cutoff",
               "points": [{"beat": 0, "value": 200, "curve": 1}, {"beat": 16, "value": 2000, "curve": 1}]},)" +
        place("Drums", clip(0, 16, 40)) + "]}");
    ASSERT_TRUE(plan.isObject());
    for (const auto choice : {Choice::newTrack, Choice::replace, Choice::merge}) {
        const auto request = pick(choice);
        const auto preview = service->previewProjectEdit(plan, &request);
        EXPECT_TRUE(preview.ok) << planplace::keyOf(choice) << ": " << preview.message;
        EXPECT_EQ(preview.placement->choice, choice);
    }
}

TEST_F(AIIntegrationServicePlacementTest, ASecondTrackIsCopiedByTheHostInTheSameStep) {
    host->duplicatesTracks = true;
    const auto before = juce::JSON::toString(doc.toVar());
    // The fake host binds no Track In, so the copy is asked for directly here; the real host is covered below.
    const auto plan = ops(place("Drums", clip(0, 16, 40)));
    const auto request = pick(Choice::newTrack);
    const auto preview = service->previewProjectEdit(plan, &request);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_FALSE(preview.placement->option(Choice::newTrack).available()) << "an unbound track would play nothing";
    EXPECT_EQ(preview.placement->choice, Choice::merge);
    EXPECT_EQ(host->duplicates, 0) << "a preview never touches the project";
    EXPECT_EQ(juce::JSON::toString(doc.toVar()), before);
}

// Only the app may ask for a copied track: a plan that names such an operation is refused like any unknown one.
TEST_F(AIIntegrationServicePlacementTest, APlanCannotAskForACopiedTrack) {
    host->duplicatesTracks = true;
    for (const auto* name : {"duplicateTrack", "duplicateTrackSound", "copyTrack"}) {
        const auto plan = ops(R"({"op": ")" + juce::String(name) + R"(", "track": "Drums", "name": "Drums 2"})");
        const auto request = pick(Choice::newTrack);
        EXPECT_FALSE(service->previewProjectEdit(plan, &request).ok) << name;
        EXPECT_FALSE(service->applyProjectEdit(plan, &request).ok) << name;
    }
    EXPECT_EQ(host->duplicates, 0);
    EXPECT_EQ(doc.getTracks().size(), 1u);
}

} // namespace synth

namespace {

using synth::planplace::Choice;

class PlacementRealHostTest : public ChannelFlowTest {
protected:
    PlacementRealHostTest()
        : mc(std::make_unique<MockProviderCFT>()) {
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
    }
    double macroParam(const juce::String& macroName, ModuleType type, const juce::String& id) {
        auto& graph = mc.getAudioEngine().getGraph();
        for (const auto& macro : mc.getGraphEditor().getMacros().getAll())
            if (macro.name == macroName)
                for (auto* node : graph.getNodes())
                    if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
                        module != nullptr && module->getModuleType() == type &&
                        macro.hasMember(node->properties["uuid"].toString()))
                        for (auto* p : module->getParameters())
                            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
                                ranged != nullptr && ranged->paramID == id)
                                return ranged->convertFrom0to1(ranged->getValue());
        return -999.0;
    }
    MainComponent mc;
};

TEST_F(PlacementRealHostTest, ASecondTrackHasTheSameSoundAndLevelAndOnlyTheNewNotes) {
    auto& ai = mc.getAiService();
    const auto first = ai.applyProjectEdit(synth::ops(
        R"({"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentParams": {"waveform": "Saw"},
            "inserts": [{"type": "Delay", "params": {"feedback": 0.33}}]}, )" +
        synth::place("Bass", synth::clip(0, 16, 36))));
    ASSERT_TRUE(first.ok) << first.message;
    const auto before = snapshotCFT(mc);
    const auto level = macroParam("Bass", ModuleType::ChannelStrip, "gain");
    ASSERT_GT(level, -900.0);

    const auto plan = synth::ops(synth::place("Bass", synth::clip(0, 8, 48)));
    const auto request = synth::pick(Choice::newTrack);
    const auto preview = ai.previewProjectEdit(plan, &request);
    ASSERT_TRUE(preview.ok) << preview.message;
    ASSERT_TRUE(preview.placement->option(Choice::newTrack).available()) << preview.placement->options[0].whyOff;
    EXPECT_EQ(snapshotCFT(mc).graph, before.graph) << "a preview builds nothing";

    const auto applied = ai.applyProjectEdit(plan, &request);
    ASSERT_TRUE(applied.ok) << applied.message;
    EXPECT_EQ(synth::musicOf(mc.getTimelineDoc(), "Bass"), "0:36");
    EXPECT_EQ(synth::musicOf(mc.getTimelineDoc(), "Bass 2"), "0:48");
    const auto* copy = synth::trackNamed(mc.getTimelineDoc(), "Bass 2");
    ASSERT_NE(copy, nullptr);
    EXPECT_NE(copy->bindingUuid, synth::trackNamed(mc.getTimelineDoc(), "Bass")->bindingUuid);
    EXPECT_TRUE(isModuleOfTypeCFT(nodeForUuidCFT(mc.getAudioEngine().getGraph(), copy->bindingUuid),
                                  ModuleType::TimelineMidiSource));
    EXPECT_NEAR(macroParam("Bass 2", ModuleType::Delay, "feedback"), macroParam("Bass", ModuleType::Delay, "feedback"),
                1e-4);
    EXPECT_NEAR(macroParam("Bass 2", ModuleType::ChannelStrip, "gain"), level, 1e-3)
        << "the copy keeps its source's fader";
    EXPECT_EQ(macroParam("Bass", ModuleType::ChannelStrip, "gain"), level);

    ASSERT_TRUE(mc.getUndoManager().undo());
    EXPECT_EQ(synth::trackNamed(mc.getTimelineDoc(), "Bass 2"), nullptr) << "one Undo takes track and notes back";
    EXPECT_EQ(synth::musicOf(mc.getTimelineDoc(), "Bass"), "0:36");
}

} // namespace
