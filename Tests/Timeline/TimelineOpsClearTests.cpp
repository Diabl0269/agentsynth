// TimelineOps `clearRange`: clearing a span before placing new clips replaces the old music instead of stacking on
// it, in one undo step; the field checks and the preview wording.

#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineOps.h"
#include "Timeline/TimelineOpsClear.h"
#include "Timeline/TimelineOpsSections.h"
#include "Transport/TempoMap.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

using synth::TimelineDoc;
using synth::TimelineOps;
using synth::TimelineOpsResult;

namespace {

juce::var envelopeOf(const juce::String& opsArrayJson) {
    const juce::var value = juce::JSON::parse("{\"timelineOps\": " + opsArrayJson + "}");
    EXPECT_FALSE(value.isVoid()) << "test JSON did not parse: " << opsArrayJson;
    return value;
}

// Two MIDI tracks with a four-bar clip in each of bars 1-4 ("A") and 5-8 ("B"), and one long pad over bars 3-6.
const char* const kSong = R"([{"op": "addTrack", "kind": "midi", "name": "Lead"},
    {"op": "addTrack", "kind": "midi", "name": "Bass"},
    {"op": "placeClips", "track": "Lead", "clips": [
      {"startBeat": 0, "lengthBeats": 16, "name": "A", "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 60}]},
      {"startBeat": 16, "lengthBeats": 16, "name": "B", "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 64}]}]},
    {"op": "placeClips", "track": "Bass", "clips": [
      {"startBeat": 8, "lengthBeats": 16, "name": "Pad", "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 36}]}]}])";

const char* const kReplaceBarsFiveToEight = R"([
    {"op": "clearRange", "startBeat": 16, "endBeat": 32},
    {"op": "placeClips", "track": "Lead", "clips": [
      {"startBeat": 16, "lengthBeats": 16, "name": "New", "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 67}]}]}])";

class TimelineOpsClearTest : public ::testing::Test {
protected:
    void SetUp() override { ASSERT_TRUE(apply(kSong).ok); }

    TimelineOpsResult validate(const juce::String& ops) { return TimelineOps::validate(envelopeOf(ops), doc, graph); }
    TimelineOpsResult apply(const juce::String& ops) {
        return TimelineOps::apply(envelopeOf(ops), doc, graph, undoManager);
    }
    const synth::Track* track(const juce::String& name) const {
        for (const auto& t : doc.getTracks())
            if (t.name == name)
                return &t;
        return nullptr;
    }
    // Clip names on a track whose span touches [start, end).
    juce::StringArray namesIn(const juce::String& trackName, double start, double end) const {
        juce::StringArray names;
        if (const auto* t = track(trackName))
            for (const auto& clip : t->clips)
                if (clip.startBeat < end && clip.startBeat + clip.lengthBeats > start)
                    names.add(clip.name);
        return names;
    }

    juce::AudioProcessorGraph graph;
    AppUndoManager undoManager;
    TimelineDoc doc;
};

} // namespace

// Regression test for FRO2509: a "replace this section" answer could only add clips, so the new ones stacked on the
// old ones.
TEST_F(TimelineOpsClearTest, ClearThenPlaceLeavesNoOldClipInTheSpan) {
    const auto result = apply(kReplaceBarsFiveToEight);
    ASSERT_TRUE(result.ok) << result.message;
    const auto inSpan = namesIn("Lead", 16, 32);
    ASSERT_EQ(inSpan.size(), 1) << inSpan.joinIntoString(",").toStdString();
    EXPECT_EQ(inSpan[0], "New");
    EXPECT_EQ(namesIn("Lead", 0, 16).joinIntoString(","), "A") << "clips outside the span stay";
}

TEST_F(TimelineOpsClearTest, ClearThenPlaceUndoesInOneStep) {
    const auto before = juce::JSON::toString(doc.toVar());
    ASSERT_TRUE(apply(kReplaceBarsFiveToEight).ok);
    ASSERT_NE(juce::JSON::toString(doc.toVar()), before);
    undoManager.undo();
    EXPECT_EQ(juce::JSON::toString(doc.toVar()), before) << "one Cmd+Z brings the old clips back";
}

TEST_F(TimelineOpsClearTest, WithoutTracksItClearsEveryMidiTrackAndCutsAClipAtTheEdge) {
    ASSERT_TRUE(apply(R"([{"op": "clearRange", "startBeat": 16, "endBeat": 32}])").ok);
    EXPECT_TRUE(namesIn("Lead", 16, 32).isEmpty());
    EXPECT_TRUE(namesIn("Bass", 16, 32).isEmpty());
    const auto* bass = track("Bass");
    ASSERT_NE(bass, nullptr);
    ASSERT_EQ(bass->clips.size(), 1u) << "the pad's part before the span stays";
    EXPECT_DOUBLE_EQ(bass->clips[0].startBeat, 8.0);
    EXPECT_DOUBLE_EQ(bass->clips[0].lengthBeats, 8.0);
}

TEST_F(TimelineOpsClearTest, NamedTracksOnlyAreCleared) {
    ASSERT_TRUE(apply(R"([{"op": "clearRange", "tracks": ["Lead"], "startBeat": 16, "endBeat": 32}])").ok);
    EXPECT_TRUE(namesIn("Lead", 16, 32).isEmpty());
    EXPECT_EQ(namesIn("Bass", 16, 24).joinIntoString(","), "Pad");
}

TEST_F(TimelineOpsClearTest, TheSpanWithNothingInItIsAccepted) {
    EXPECT_TRUE(validate(R"([{"op": "clearRange", "startBeat": 200, "endBeat": 232}])").ok);
}

TEST_F(TimelineOpsClearTest, PreviewNamesTheBarsTheTracksAndTheClipCount) {
    const auto result = validate(kReplaceBarsFiveToEight);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_TRUE(result.previewText.contains("Clears bars 5-8 on 2 tracks (Lead, Bass), removing 2 clips"))
        << result.previewText;
    EXPECT_TRUE(result.previewText.contains("places 1 clip")) << result.previewText;
    const auto one = validate(R"([{"op": "clearRange", "tracks": ["Lead"], "startBeat": 0, "endBeat": 4}])");
    EXPECT_TRUE(one.previewText.contains("Clears bars 1 on 1 track (Lead), removing 1 clip")) << one.previewText;
}

TEST_F(TimelineOpsClearTest, ValidateNeverTouchesTheLiveDocument) {
    const auto before = juce::JSON::toString(doc.toVar());
    ASSERT_TRUE(validate(kReplaceBarsFiveToEight).ok);
    EXPECT_EQ(juce::JSON::toString(doc.toVar()), before);
}

TEST_F(TimelineOpsClearTest, BadFieldsRejectTheWholeBatchUntouched) {
    const std::vector<juce::String> bad{
        R"({"op": "clearRange", "startBeat": 16})",
        R"({"op": "clearRange", "startBeat": 16, "endBeat": 16})",
        R"({"op": "clearRange", "startBeat": 16, "endBeat": 8})",
        R"({"op": "clearRange", "startBeat": -1, "endBeat": 8})",
        R"({"op": "clearRange", "startBeat": 0, "endBeat": 1e12})",
        R"({"op": "clearRange", "startBeat": 0, "endBeat": 8, "ripple": true})",
        R"({"op": "clearRange", "startBeat": 0, "endBeat": 8, "tracks": []})",
        R"({"op": "clearRange", "startBeat": 0, "endBeat": 8, "tracks": "Lead"})",
        R"({"op": "clearRange", "startBeat": 0, "endBeat": 8, "tracks": ["Nope"]})",
    };
    const auto before = juce::JSON::toString(doc.toVar());
    for (const auto& op : bad) {
        const auto result = apply("[" + op + "]");
        EXPECT_FALSE(result.ok) << op;
        EXPECT_EQ(juce::JSON::toString(doc.toVar()), before) << op;
    }
}

TEST_F(TimelineOpsClearTest, AnAutomationTrackIsNotAClearTarget) {
    ASSERT_TRUE(apply(R"([{"op": "addTrack", "kind": "automation", "name": "Auto"}])").ok);
    EXPECT_FALSE(validate(R"([{"op": "clearRange", "tracks": ["Auto"], "startBeat": 0, "endBeat": 8}])").ok);
}

TEST_F(TimelineOpsClearTest, ThePreviewNamesTheRulersBarsInThreeFour) {
    const synth::TempoMapData threeFour(120.0, 3, 4);
    const auto ops = juce::JSON::parse(R"({"op": "clearRange", "tracks": ["Lead"], "startBeat": 12, "endBeat": 24})");
    juce::String preview;
    ASSERT_TRUE(synth::runClearRangeOp(*ops.getDynamicObject(), doc, preview, &threeFour).isEmpty());
    EXPECT_TRUE(preview.startsWith("clears bars 5-8 on 1 track (Lead)")) << preview;
    EXPECT_EQ(synth::describeMadeSections({{"Chorus", 12.0, 24.0}}, &threeFour), "makes section Chorus (bars 5-8)");
    EXPECT_EQ(synth::describePlacedSections({{"Chorus", 24.0}}, &threeFour), "places Chorus at bar 9");
}
