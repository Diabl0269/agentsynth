// Ten whole-song answers a local model wrote (Tests/AI/Fixtures/local-song-answers.json: scenario + raw answer),
// applied the way the eval harness replays them: on an empty project through the real host. A song a small model
// answers for must keep the filter sweep it wrote and play a lead that does not loop one bar.
#include "../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "../UniqueTempDir.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "MainComponent/MainComponent.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <gtest/gtest.h>
#include <set>
#include <vector>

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

// A lane's track has notes inside the lane's span (a sweep on a silent track is never heard) unless no pitched track
// plays there at all, as in an intro of drums alone; then nothing could have carried it. A lane left on the
// Automation track (no track plays its module) has no clips to check.
void expectLanesAreHeard(const synth::TimelineDoc& doc, const juce::String& scenario) {
    for (const auto& track : doc.getTracks())
        for (const auto& lane : track.lanes) {
            if (lane.points.empty() || track.clips.empty())
                continue;
            const double first = lane.points.front().beat, last = lane.points.back().beat;
            if (trackPlaysIn(track, first, last))
                continue;
            for (const auto& other : doc.getTracks())
                EXPECT_TRUE(other.name.containsIgnoreCase("drum") || !trackPlaysIn(other, first, last))
                    << scenario << ": a sweep over beats " << first << "-" << last << " sits on " << track.name
                    << ", which is silent there, while " << other.name << " plays";
        }
}

} // namespace

class LocalSongAnswersGuard : public ChannelFlowTest {};

TEST_F(LocalSongAnswersGuard, EveryAnswerKeepsItsFilterSweepAndItsLeadVaries) {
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
        const auto result = mc.getAiServiceForTest().applyProjectEdit(plan);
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
        EXPECT_NE(bars, 1) << scenario << ": the lead plays one bar over and over";
    }
    EXPECT_GE(applied, 8);
    std::printf("applied %d answers, lane ops written %d, lanes built %d\n", applied, written, built);
    dir.deleteRecursively();
}
