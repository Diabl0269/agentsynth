// A filter sweep a local model wrote too narrow, or below the notes it filters, is opened up to a range that is heard
// (docs/ai/timeline-ops.md#default-stages-and-inserts), built through the real host. Ends with the guard over the
// whole-song answers a local model wrote (Tests/AI/Fixtures/local-song-answers.json).
#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "../../UniqueTempDir.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

namespace {

// A local model's "song": one Lead on A4 (440 Hz before `octave`) for four bars, and an orphan lane with `points`.
juce::var songWithSweep(const juce::String& points, const juce::String& param = "cutoff", int octave = 0,
                        const juce::String& inserts = {}) {
    return juce::JSON::parse(
        R"({"mode": "merge", "timelineOps": [{"op": "addInstrumentTrack", "name": "Lead", "instrument": "Oscillator",
            "instrumentParams": {"waveform": "Saw", "octave": )" +
        juce::String(octave) + "}" + inserts + R"(}, {"op": "writeLane", "nodeId": 7050, "paramId": ")" + param +
        R"(", "points": )" + points + R"(}], "song": {"bpm": 120, "patterns": [{"id": "a", "track": "Lead", "bars": 4,
            "notes": "0:4:69:100 4:4:69:100 8:4:69:100 12:4:69:100"}],
            "sections": [{"name": "Drop", "bars": 4, "play": [{"pattern": "a"}]}]}})");
}

constexpr const char* kNarrowRise =
    R"([{"beat": 0, "value": 200, "curve": 1}, {"beat": 16, "value": 2000, "curve": 1}])";

const synth::AutomationLane* firstLane(const synth::TimelineDoc& doc) {
    for (const auto& track : doc.getTracks())
        if (!track.lanes.empty())
            return &track.lanes.front();
    return nullptr;
}

} // namespace

class SweepRangeTest : public ChannelFlowTest {
protected:
    SweepRangeTest()
        : mc(std::make_unique<MockProviderCFT>()) {
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
    }
    // The values of the one lane the plan builds; empty when it built none.
    std::vector<double> valuesAfter(const juce::var& plan) {
        const auto applied = mc.getAiService().applyProjectEdit(plan);
        EXPECT_TRUE(applied.ok) << applied.message;
        notes = applied.notes.joinIntoString(" | ");
        std::vector<double> values;
        if (const auto* lane = firstLane(mc.getTimelineDoc()))
            for (const auto& point : lane->points)
                values.push_back(point.value);
        return values;
    }
    MainComponent mc;
    juce::String notes;
};

// Regression test for FRO2979: 200 Hz to 2 kHz on a lead near 1 kHz faded in from silence and never got bright.
TEST_F(SweepRangeTest, ANarrowSweepOpensFromTheNotesPitchToWellAboveIt) {
    const auto values = valuesAfter(songWithSweep(kNarrowRise, "cutoff", 1));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values.front(), 880.0, 1.0); // A4 an octave up
    EXPECT_NEAR(values.back(), 7040.0, 1.0);
    EXPECT_TRUE(notes.contains("made wider so it is clearly heard")) << notes;
}

TEST_F(SweepRangeTest, ItOpensByEvenMusicalStepsNotMostlyInTheFirstBar) {
    ASSERT_EQ(valuesAfter(songWithSweep(kNarrowRise)).size(), 2u);
    const auto& points = firstLane(mc.getTimelineDoc())->points;
    const double from = points.front().value, to = points.back().value;
    const double gamma = std::exp2(2.0 * points.front().tension); // AutomationKernel's formula
    EXPECT_NEAR(from + (to - from) * std::pow(0.5, gamma), std::sqrt(from * to), 2.0);
}

TEST_F(SweepRangeTest, AFallingSweepStaysFallingAndAMiddlePointKeepsItsPlace) {
    const auto values = valuesAfter(songWithSweep(
        R"([{"beat": 0, "value": 1600, "curve": 1}, {"beat": 8, "value": 800, "curve": 1},
            {"beat": 16, "value": 400, "curve": 1}])"));
    ASSERT_EQ(values.size(), 3u);
    EXPECT_NEAR(values[0], 6000.0, 1.0);
    EXPECT_NEAR(values[1], std::sqrt(6000.0 * 440.0), 1.0); // halfway by pitch, as written
    EXPECT_NEAR(values[2], 440.0, 1.0);
}

TEST_F(SweepRangeTest, ASweepThatAlreadyReachesHigherKeepsItsTop) {
    const auto values = valuesAfter(
        songWithSweep(R"([{"beat": 0, "value": 300, "curve": 1}, {"beat": 16, "value": 15000, "curve": 1}])"));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values.back(), 15000.0, 1.0);
}

TEST_F(SweepRangeTest, ALaneThatHoldsOneValueKeepsIt) {
    const auto values = valuesAfter(
        songWithSweep(R"([{"beat": 0, "value": 300, "curve": 1}, {"beat": 16, "value": 300, "curve": 1}])"));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values.front(), 300.0, 1e-3);
    EXPECT_NEAR(values.back(), 300.0, 1e-3);
    EXPECT_FALSE(notes.contains("made wider")) << notes;
}

TEST_F(SweepRangeTest, AResonanceLaneKeepsItsValues) {
    const auto values = valuesAfter(songWithSweep(
        R"([{"beat": 0, "value": 0.1, "curve": 1}, {"beat": 16, "value": 0.5, "curve": 1}])", "resonance"));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values.back(), 0.5, 1e-3);
}

TEST_F(SweepRangeTest, ASweepOnAFilterTheAnswerDescribedKeepsItsValues) {
    const auto values = valuesAfter(
        songWithSweep(kNarrowRise, "cutoff", 0, R"(, "inserts": [{"type": "Filter", "params": {"cutoff": 200}}])"));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values.back(), 2000.0, 1e-3);
}

// A hosted answer reaches the app without a "song": the range it wrote may be exactly what was asked for.
TEST_F(SweepRangeTest, AnAnswerThatIsNotALocalSongKeepsItsValues) {
    const auto values = valuesAfter(juce::JSON::parse(
        R"({"mode": "merge", "timelineOps": [{"op": "addInstrumentTrack", "name": "Lead", "instrument": "Oscillator"},
            {"op": "writeLane", "nodeId": 7050, "paramId": "cutoff", "points": )" +
        juce::String(kNarrowRise) +
        R"(}, {"op": "placeClips", "track": "Lead", "clips": [{"startBeat": 0, "lengthBeats": 16,
            "notes": [{"startBeat": 0, "lengthBeats": 16, "pitch": 69, "velocity": 100}]}]}]})"));
    ASSERT_EQ(values.size(), 2u);
    EXPECT_NEAR(values.front(), 200.0, 1e-3);
    EXPECT_NEAR(values.back(), 2000.0, 1e-3);
}

// Guard over the saved answers: every cutoff sweep a built song carries starts where its track's notes are still heard
// and spans about 3 octaves. It reads the lane and the notes, not a render.
class LocalSongSweepGuard : public ChannelFlowTest {};

TEST_F(LocalSongSweepGuard, EverySavedSongSweepsWideEnoughToBeHeard) {
    const auto file = juce::File(TESTS_ROOT_DIR).getChildFile("AI/Fixtures/local-song-answers.json");
    const juce::var records = juce::JSON::parse(file);
    ASSERT_TRUE(records.isArray()) << file.getFullPathName();
    const auto dir = synth::test::makeUniqueTempDir("local-song-sweeps");
    const auto seed = dir.getChildFile("seed.json");
    seed.replaceWithText(R"({"nodes": [{"id": 900000, "type": "Audio Output"}], "connections": []})");
    int sweeps = 0;
    for (const auto& record : *records.getArray()) {
        const juce::String scenario = record["scenario"].toString();
        const juce::var plan =
            juce::JSON::parse(synth::AIIntegrationService::extractJsonFromResponse(record["response"].toString()));
        if (!plan.isObject() || !record["response"].toString().contains("writeLane"))
            continue;
        MainComponent mc(std::make_unique<MockProviderCFT>());
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        ASSERT_TRUE(mc.openPatchForTest(seed, /*append=*/false));
        if (!mc.getAiService().applyProjectEdit(plan).ok)
            continue;
        for (const auto& track : mc.getTimelineDoc().getTracks()) {
            int lowestNote = 127;
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes)
                    lowestNote = std::min(lowestNote, note.pitch);
            for (const auto& lane : track.lanes) {
                const auto [low, high] =
                    std::minmax_element(lane.points.begin(), lane.points.end(),
                                        [](const auto& a, const auto& b) { return a.value < b.value; });
                if (lane.paramId != "cutoff" || track.clips.empty() || low->value == high->value)
                    continue;
                ++sweeps;
                EXPECT_GE(low->value, 0.9 * juce::MidiMessage::getMidiNoteInHertz(lowestNote))
                    << scenario << ": the sweep on " << track.name << " starts under its notes, a fade-in";
                EXPECT_GE(high->value, 6000.0) << scenario << ": the sweep on " << track.name << " stays dull";
                EXPECT_GE(std::log2(high->value / low->value), 2.99) << scenario << ": " << track.name;
            }
        }
    }
    EXPECT_GE(sweeps, 4); // dark-techno, lofi, prog-house, synthwave
    dir.deleteRecursively();
}
