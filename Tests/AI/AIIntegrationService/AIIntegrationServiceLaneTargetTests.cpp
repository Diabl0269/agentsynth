// A filter sweep a small local model aimed at a module nobody created lands on a Filter that exists
// (docs/ai/timeline-ops.md#default-stages-and-inserts), built through the real host so the default Filter is real.
// It ends with the guard over the whole-song answers a local model wrote (Tests/AI/Fixtures/local-song-answers.json).
#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "../../UniqueTempDir.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <gtest/gtest.h>
#include <set>
#include <utility>
#include <vector>

namespace {

// An orphan cutoff lane (id 7050 names nothing) plus a note on every track in `tracks`.
juce::var plan(const juce::String& tracks, const juce::StringArray& names) {
    juce::StringArray clips;
    for (const auto& name : names)
        clips.add(
            R"({"op": "placeClips", "track": ")" + name +
            R"(", "clips": [{"startBeat": 0, "lengthBeats": 4, "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 60, "velocity": 100}]}]})");
    return juce::JSON::parse(R"({"mode": "merge", "timelineOps": [)" + tracks +
                             R"(, {"op": "writeLane", "nodeId": 7050, "paramId": "cutoff",
        "points": [{"beat": 0, "value": 200, "curve": 1}, {"beat": 16, "value": 2000, "curve": 1}]}, )" +
                             clips.joinIntoString(",") + "]}");
}

// The orphan cutoff lane runs beats 0-`laneEnd`; `playing` names each track and the beat its one 4-beat clip starts on.
juce::var spanPlan(const juce::StringArray& tracks, const std::vector<std::pair<juce::String, int>>& playing,
                   int laneEnd = 32) {
    juce::StringArray adds, clips;
    for (const auto& name : tracks)
        adds.add(R"({"op": "addInstrumentTrack", "name": ")" + name + R"(", "instrument": "Oscillator"})");
    for (const auto& [name, start] : playing)
        clips.add(
            R"({"op": "placeClips", "track": ")" + name + R"(", "clips": [{"startBeat": )" + juce::String(start) +
            R"(, "lengthBeats": 4, "notes": [{"startBeat": 0, "lengthBeats": 4, "pitch": 60, "velocity": 100}]}]})");
    return juce::JSON::parse(R"({"mode": "merge", "timelineOps": [)" + adds.joinIntoString(",") +
                             R"(, {"op": "writeLane", "nodeId": 7050, "paramId": "cutoff",
        "points": [{"beat": 0, "value": 200, "curve": 1}, {"beat": )" +
                             juce::String(laneEnd) + R"(, "value": 2000, "curve": 1}]}, )" + clips.joinIntoString(",") +
                             "]}");
}

juce::String osc(const juce::String& name, const juce::String& extra = {}) {
    return R"({"op": "addInstrumentTrack", "name": ")" + name + R"(", "instrument": "Oscillator")" + extra + "}";
}

// Filters of `track`'s macro that carry a cutoff lane, as "bypassed" / "live".
juce::StringArray laneFilters(MainComponent& mc, const juce::String& track) {
    juce::StringArray found;
    auto& graph = mc.getAudioEngine().getGraph();
    for (const auto& macro : mc.getGraphEditor().getMacros().getAll())
        if (macro.name == track)
            for (auto* node : graph.getNodes())
                if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
                    module != nullptr && module->getModuleType() == ModuleType::Filter &&
                    macro.hasMember(node->properties["uuid"].toString()) &&
                    mc.getTimelineDoc().getLaneForParam(node->properties["uuid"].toString(), "cutoff") != nullptr)
                    found.add(module->isBypassed() ? "bypassed" : "live");
    return found;
}

int totalLanes(MainComponent& mc) {
    int count = 0;
    for (const auto& track : mc.getTimelineDoc().getTracks())
        count += static_cast<int>(track.lanes.size());
    return count;
}

} // namespace

class LaneTargetTest : public ChannelFlowTest {
protected:
    LaneTargetTest()
        : mc(std::make_unique<MockProviderCFT>()) {
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
    }
    synth::ProjectEditResult applyAndExpect(const juce::var& p) {
        const auto preview = mc.getAiService().previewProjectEdit(p);
        EXPECT_TRUE(preview.ok) << preview.message;
        const auto applied = mc.getAiService().applyProjectEdit(p);
        EXPECT_TRUE(applied.ok) << applied.message;
        return applied;
    }
    MainComponent mc;
};

// Regression test for FRO2804: a cutoff sweep on a made-up id was skipped, so no song kept an automation lane.
TEST_F(LaneTargetTest, TheSweepGoesToTheLeadTracksDefaultFilterAndTurnsItOn) {
    const auto applied = applyAndExpect(plan(osc("Lead") + "," + osc("Bass"), {"Lead", "Bass"}));
    EXPECT_EQ(laneFilters(mc, "Lead"), juce::StringArray{"live"});
    EXPECT_TRUE(laneFilters(mc, "Bass").isEmpty());
    EXPECT_EQ(applied.skippedCount, 0);
    EXPECT_TRUE(applied.notes.joinIntoString(" | ").contains("Lead track's filter"))
        << applied.notes.joinIntoString(" | ");
}

TEST_F(LaneTargetTest, WithNoLeadLikeNameTheLastOscillatorTrackTakesIt) {
    applyAndExpect(plan(osc("Bass") + "," + osc("Pad"), {"Bass", "Pad"}));
    EXPECT_EQ(laneFilters(mc, "Pad"), juce::StringArray{"live"});
    EXPECT_TRUE(laneFilters(mc, "Bass").isEmpty());
}

TEST_F(LaneTargetTest, TheOnlyFilterTheAnswerDeclaresTakesItEvenOnAnotherTrack) {
    applyAndExpect(plan(osc("Lead") + "," + osc("Bass", R"(, "inserts": [{"type": "Filter"}])"), {"Lead", "Bass"}));
    EXPECT_EQ(laneFilters(mc, "Bass").size(), 1);
    EXPECT_TRUE(laneFilters(mc, "Lead").isEmpty());
}

TEST_F(LaneTargetTest, WithNoFilterToTakeItTheLaneIsStillSkipped) {
    const juce::String kit = R"({"op": "addInstrumentTrack", "name": "Drums", "instrument": "Drum Kit"})";
    const auto applied = applyAndExpect(plan(kit, {"Drums"}));
    EXPECT_EQ(applied.skippedCount, 1);
    EXPECT_EQ(totalLanes(mc), 0);
}

// Regression test for FRO2804: the sweep went on a Lead that first plays at beat 64, so nobody heard it.
TEST_F(LaneTargetTest, TheSweepGoesToTheTrackThatPlaysUnderIt) {
    applyAndExpect(spanPlan({"Lead", "Chords"}, {{"Lead", 64}, {"Chords", 0}}));
    EXPECT_EQ(laneFilters(mc, "Chords"), juce::StringArray{"live"});
    EXPECT_TRUE(laneFilters(mc, "Lead").isEmpty());
}

TEST_F(LaneTargetTest, WhenTheLeadPlaysUnderTheSweepToo) {
    applyAndExpect(spanPlan({"Lead", "Chords"}, {{"Lead", 0}, {"Chords", 0}}));
    EXPECT_EQ(laneFilters(mc, "Lead"), juce::StringArray{"live"});
    EXPECT_TRUE(laneFilters(mc, "Chords").isEmpty());
}

TEST_F(LaneTargetTest, WhenNobodyPlaysUnderTheSweepTheLeadNamedTrackTakesIt) {
    applyAndExpect(spanPlan({"Lead", "Chords"}, {{"Lead", 64}, {"Chords", 64}}));
    EXPECT_EQ(laneFilters(mc, "Lead"), juce::StringArray{"live"});
    EXPECT_TRUE(laneFilters(mc, "Chords").isEmpty());
}

// Regression test for FRO2804: a sweep over beats 0-16 sat on a Lead that first plays at beat 32.
TEST_F(LaneTargetTest, ASweepOverASilentStretchMovesToWhereItsTrackComesIn) {
    const auto p = spanPlan({"Lead", "Chords"}, {{"Lead", 32}, {"Chords", 60}}, 16);
    // The move is written into the plan the caller holds, so the preview (which runs first) is the one that says it.
    const auto preview = mc.getAiService().previewProjectEdit(p);
    ASSERT_TRUE(preview.ok) << preview.message;
    EXPECT_TRUE(preview.notes.joinIntoString(" | ").contains("starting where the Lead comes in (bar 9)"))
        << preview.notes.joinIntoString(" | ");
    EXPECT_TRUE(mc.getAiService().applyProjectEdit(p).ok);
    EXPECT_EQ(laneFilters(mc, "Lead"), juce::StringArray{"live"});
    for (const auto& track : mc.getTimelineDoc().getTracks())
        for (const auto& lane : track.lanes) {
            ASSERT_EQ(lane.points.size(), 2u);
            EXPECT_DOUBLE_EQ(lane.points.front().beat, 32.0);
            EXPECT_DOUBLE_EQ(lane.points.back().beat, 48.0);
        }
}

TEST_F(LaneTargetTest, ASweepThatWouldPassTheSongEndStopsAtIt) {
    applyAndExpect(spanPlan({"Lead", "Chords"}, {{"Lead", 64}}, 32));
    for (const auto& track : mc.getTimelineDoc().getTracks())
        for (const auto& lane : track.lanes) {
            ASSERT_EQ(lane.points.size(), 2u);
            EXPECT_DOUBLE_EQ(lane.points.back().beat, 68.0);
            EXPECT_DOUBLE_EQ(lane.points.back().beat - lane.points.front().beat, 32.0);
        }
}

// Ten whole-song answers a local model wrote (Tests/AI/Fixtures/local-song-answers.json: scenario + raw answer),
// applied the way the eval harness replays them: on an empty project through the real host. A song a small model
// answers for must keep the filter sweep it wrote and play a lead that does not loop one bar.
namespace {

// The starting project of a scenario that has no seed: a bare Audio Output under a large id.
constexpr const char* kEmptyProject = R"({"nodes": [{"id": 900000, "type": "Audio Output"}], "connections": []})";

int lanesWritten(const juce::var& plan) {
    int count = 0;
    if (const auto* ops = plan["timelineOps"].getArray())
        for (const auto& op : *ops)
            count += op["op"].toString() == "writeLane" ? 1 : 0;
    return count;
}

int lanesBuilt(const synth::TimelineDoc& doc) {
    int count = 0;
    for (const auto& track : doc.getTracks())
        count += static_cast<int>(track.lanes.size());
    return count;
}

bool isLeadLike(const juce::String& name) {
    for (const char* word : {"lead", "melody", "arp", "acid"})
        if (name.containsIgnoreCase(word))
            return true;
    return false;
}

// Distinct bars (as pitch lists) among the bars of the longest lead-like clip; 0 when no such clip is 2+ bars.
int distinctLeadBars(const synth::TimelineDoc& doc) {
    int distinct = 0;
    for (const auto& track : doc.getTracks())
        if (isLeadLike(track.name))
            for (const auto& clip : track.clips) {
                const int bars = static_cast<int>(clip.lengthBeats / 4.0);
                if (bars < 2)
                    continue;
                std::vector<juce::String> signature(static_cast<size_t>(bars));
                for (const auto& note : clip.notes) {
                    const auto bar = static_cast<size_t>(note.startBeat / 4.0);
                    if (bar < signature.size())
                        signature[bar] +=
                            juce::String(note.pitch) + "@" + juce::String(std::fmod(note.startBeat, 4.0)) + " ";
                }
                std::set<int> pitches;
                for (const auto& note : clip.notes)
                    pitches.insert(note.pitch);
                if (pitches.size() < 2)
                    continue; // a line of one pitch has nothing to vary
                const std::set<juce::String> unique(signature.begin(), signature.end());
                distinct = std::max(distinct, static_cast<int>(unique.size()));
                if (unique.size() == 1)
                    return 1;
            }
    return distinct;
}

// True when a note of `track` sounds somewhere in [first, last]: the sweep the track carries is then heard.
bool trackPlaysIn(const synth::Track& track, double first, double last) {
    for (const auto& clip : track.clips)
        for (const auto& note : clip.notes) {
            const double start = clip.startBeat + note.startBeat;
            if (start < last && start + note.lengthBeats > first)
                return true;
        }
    return false;
}

// Every lane sits on a track with notes inside the lane's span (a sweep on a silent track is never heard). A lane
// left on the Automation track (no track plays its module) has no clips to check.
void expectLanesAreHeard(const synth::TimelineDoc& doc, const juce::String& scenario) {
    for (const auto& track : doc.getTracks())
        for (const auto& lane : track.lanes)
            if (!lane.points.empty() && !track.clips.empty()) {
                const double first = lane.points.front().beat, last = lane.points.back().beat;
                EXPECT_TRUE(trackPlaysIn(track, first, last))
                    << scenario << ": a sweep over beats " << first << "-" << last << " sits on " << track.name
                    << ", which is silent there";
            }
}

// The bass of a built song is heard: every bass Oscillator the plan runs sounds its lowest note at or above E1 (MIDI
// 28, about 41 Hz) and sits at a level the render measured as no more than 6 dB under the kit (the scorer's bar).
// This reads the instrument settings of the plan as it runs, not an offline render.
void expectBassIsAudible(const juce::var& playedPlan, const juce::String& scenario) {
    const auto* ops = playedPlan["timelineOps"].getArray();
    if (ops == nullptr)
        return;
    for (const auto& op : *ops) {
        const juce::String name = op["name"].toString();
        if (op["op"].toString() != "addInstrumentTrack" || op["instrument"].toString() != "Oscillator" ||
            !name.containsIgnoreCase("bass"))
            continue;
        const juce::var params = op["instrumentParams"];
        const int octave = static_cast<int>(params["octave"]);
        int lowest = 128;
        for (const auto& other : *ops)
            if (other["op"].toString() == "placeClips" && other["track"].toString() == name)
                for (const auto& clip : *other["clips"].getArray())
                    for (const auto& note : *clip["notes"].getArray())
                        lowest = std::min(lowest, static_cast<int>(note["pitch"]));
        if (lowest < 128)
            EXPECT_GE(lowest + 12 * octave, 28) << scenario << ": " << name << " sounds below 41 Hz";
        if (params.hasProperty("level"))
            EXPECT_GE(static_cast<double>(params["level"]), params["waveform"].toString() == "Square" ? 0.4 : 0.8)
                << scenario << ": " << name << " is far under the kit";
    }
}

} // namespace

class LocalSongAnswersGuard : public ChannelFlowTest {};

TEST_F(LocalSongAnswersGuard, EveryAnswerKeepsItsFilterSweepItsLeadVariesAndItsBassIsHeard) {
    const auto file = juce::File(TESTS_ROOT_DIR).getChildFile("AI/Fixtures/local-song-answers.json");
    const juce::var records = juce::JSON::parse(file);
    ASSERT_TRUE(records.isArray()) << file.getFullPathName();
    const auto dir = synth::test::makeUniqueTempDir("local-song-answers");
    int applied = 0, written = 0, built = 0;
    for (const auto& record : *records.getArray()) {
        const juce::String scenario = record["scenario"].toString();
        const juce::var plan =
            juce::JSON::parse(synth::AIIntegrationService::extractJsonFromResponse(record["response"].toString()));
        if (!plan.isObject())
            continue; // an answer that is not a plan is refused before anything is built
        MainComponent mc(std::make_unique<MockProviderCFT>());
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        const auto seed = dir.getChildFile("seed.json");
        seed.replaceWithText(kEmptyProject);
        ASSERT_TRUE(mc.openPatchForTest(seed, /*append=*/false));
        const auto result = mc.getAiService().applyProjectEdit(plan);
        if (!result.ok)
            continue; // a refused plan builds nothing (the replay skips it as well)
        ++applied;
        if (result.skippedCount > 0)
            std::printf("%s: %s\n", scenario.toRawUTF8(), result.notes.joinIntoString(" | ").toRawUTF8());
        const int lanes = lanesBuilt(mc.getTimelineDoc());
        const int bars = distinctLeadBars(mc.getTimelineDoc());
        std::printf("%-12s lane ops written %d, lanes built %d, distinct lead bars %d\n", scenario.toRawUTF8(),
                    lanesWritten(plan), lanes, bars);
        written += lanesWritten(plan);
        built += lanes;
        // A lane on an id the answer used for two modules is skipped on purpose (it could mean either).
        if (lanesWritten(plan) - result.skippedCount > 0)
            EXPECT_GT(lanes, 0) << scenario << " wrote an automation lane and the song has none";
        expectLanesAreHeard(mc.getTimelineDoc(), scenario);
        expectBassIsAudible(result.playedPlan, scenario);
        EXPECT_NE(bars, 1) << scenario << ": the lead plays one bar over and over";
    }
    EXPECT_GE(applied, 8);
    std::printf("applied %d answers, lane ops written %d, lanes built %d\n", applied, written, built);
    dir.deleteRecursively();
}
