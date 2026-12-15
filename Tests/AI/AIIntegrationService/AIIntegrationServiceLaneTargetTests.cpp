// A filter sweep a small local model aimed at a module nobody created lands on a Filter that exists
// (docs/ai/timeline-ops.md#default-stages-and-inserts), built through the real host so the default Filter is real.
#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include <gtest/gtest.h>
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

// The orphan cutoff lane runs beats 0-32; `playing` names each track and the beat its one 4-beat clip starts on.
juce::var spanPlan(const juce::StringArray& tracks, const std::vector<std::pair<juce::String, int>>& playing) {
    juce::StringArray adds, clips;
    for (const auto& name : tracks)
        adds.add(R"({"op": "addInstrumentTrack", "name": ")" + name + R"(", "instrument": "Oscillator"})");
    for (const auto& [name, start] : playing)
        clips.add(
            R"({"op": "placeClips", "track": ")" + name + R"(", "clips": [{"startBeat": )" + juce::String(start) +
            R"(, "lengthBeats": 4, "notes": [{"startBeat": 0, "lengthBeats": 4, "pitch": 60, "velocity": 100}]}]})");
    return juce::JSON::parse(R"({"mode": "merge", "timelineOps": [)" + adds.joinIntoString(",") +
                             R"(, {"op": "writeLane", "nodeId": 7050, "paramId": "cutoff",
        "points": [{"beat": 0, "value": 200, "curve": 1}, {"beat": 32, "value": 2000, "curve": 1}]}, )" +
                             clips.joinIntoString(",") + "]}");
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
        const auto preview = mc.getAiServiceForTest().previewProjectEdit(p);
        EXPECT_TRUE(preview.ok) << preview.message;
        const auto applied = mc.getAiServiceForTest().applyProjectEdit(p);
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
