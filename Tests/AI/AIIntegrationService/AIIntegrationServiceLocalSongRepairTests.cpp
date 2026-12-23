// The repairs a small local model's whole-song answer needs before it can be built with every part heard
// (docs/ai/ollama-provider.md "Repairs on the way in"). Each runs through readPlan, as preview and apply do.
#include "AIIntegrationServiceTestFixture.h"
#include "PlanFakeHost.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace synth {

namespace {

juce::var parse(const juce::String& json) {
    const juce::var value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << "test JSON did not parse: " << json;
    return value;
}

juce::String track(const juce::String& name, const juce::String& instrument, const juce::String& extra = {}) {
    return R"({"op": "addInstrumentTrack", "name": ")" + name + R"(", "instrument": ")" + instrument + "\"" + extra +
           "}";
}

// A one-bar pattern per name in `patterns`, each on its own track; one section playing `played`.
juce::var song(const juce::String& ops, const juce::StringArray& patterns, const juce::StringArray& played) {
    juce::StringArray defs, plays;
    for (const auto& name : patterns)
        defs.add(R"({"id": ")" + name + R"(", "track": ")" + name + R"(", "bars": 1, "notes": "0:1:36 2:1:36"})");
    for (const auto& name : played)
        plays.add(R"({"pattern": ")" + name + R"("})");
    return parse(R"({"timelineOps": [)" + ops + R"(], "song": {"bpm": 120, "patterns": [)" + defs.joinIntoString(",") +
                 R"(], "sections": [{"name": "A", "bars": 4, "play": [)" + plays.joinIntoString(",") + "]}]}}");
}

int notesOn(const TimelineDoc& doc, const juce::String& name) {
    int count = 0;
    for (const auto& t : doc.getTracks())
        if (t.name == name)
            for (const auto& clip : t.clips)
                count += static_cast<int>(clip.notes.size());
    return count;
}

juce::StringArray trackNames(const TimelineDoc& doc) {
    juce::StringArray names;
    for (const auto& t : doc.getTracks())
        names.add(t.name);
    return names;
}

} // namespace

class AIIntegrationServiceLocalSongRepairTest : public AIIntegrationServiceTest {
protected:
    void SetUp() override {
        AIIntegrationServiceTest::SetUp();
        host = std::make_unique<PlanFakeHost>(doc, *graph);
        service->setTimelineContext(&doc, nullptr);
        service->setTimelineOpsHost(host.get());
    }

    // Applies `plan`, which must build, and returns its plan-card notes as one string.
    juce::String apply(const juce::var& plan) {
        const auto applied = service->applyProjectEdit(plan);
        EXPECT_TRUE(applied.ok) << applied.message;
        return applied.notes.joinIntoString(" | ");
    }

    TimelineDoc doc;
    std::unique_ptr<PlanFakeHost> host;
};

// Regression test for a song whose "Bass" pattern no section played: the track was built and never sounded.
TEST_F(AIIntegrationServiceLocalSongRepairTest, APatternOfATrackNoSectionPlaysIsPlaced) {
    const auto notes =
        apply(song(track("Lead", "Oscillator") + "," + track("Bass", "Oscillator"), {"Lead", "Bass"}, {"Lead"}));
    EXPECT_GT(notesOn(doc, "Bass"), 0);
    EXPECT_TRUE(notes.contains("no section played \"Bass\"")) << notes;
}

// Regression test for "2 tracks have that name": plain MIDI tracks restating the instrument tracks sank the song.
TEST_F(AIIntegrationServiceLocalSongRepairTest, APlainTrackRestatingAnInstrumentTrackIsLeftOut) {
    const auto notes = apply(song(
        track("Bass", "Oscillator") + R"(,{"op": "addTrack", "kind": "midi", "name": "Bass"})", {"Bass"}, {"Bass"}));
    EXPECT_EQ(trackNames(doc), juce::StringArray{"Bass"});
    EXPECT_TRUE(notes.contains("plain track \"Bass\"")) << notes;
}

// Regression test for 'addTrack has an unknown field "instrument"': the op only gave a built track a short name.
TEST_F(AIIntegrationServiceLocalSongRepairTest, AnAddTrackSharingAnInstrumentIdNamesThatTrack) {
    const auto notes =
        apply(song(track("Dreamy Pad", "Oscillator", R"(, "instrumentId": 1)") +
                       R"(,{"op": "addTrack", "name": "Pad", "instrument": "Oscillator", "instrumentId": 1})",
                   {"Pad"}, {"Pad"}));
    EXPECT_EQ(trackNames(doc), juce::StringArray{"Pad"});
    EXPECT_GT(notesOn(doc, "Pad"), 0);
    EXPECT_TRUE(notes.contains("\"Dreamy Pad\" was called \"Pad\"")) << notes;
}

TEST_F(AIIntegrationServiceLocalSongRepairTest, AnEmptyPlainTrackNamedForPartOfAnInstrumentTrackIsLeftOut) {
    apply(song(track("Dark Bass", "Oscillator") + R"(,{"op": "addTrack", "kind": "midi", "name": "Bass"})",
               {"Dark Bass"}, {"Dark Bass"}));
    EXPECT_EQ(trackNames(doc), juce::StringArray{"Dark Bass"});
}

TEST_F(AIIntegrationServiceLocalSongRepairTest, ARestatedTrackTheAnswerWiresToIsKeptUnderANumber) {
    auto plan = song(track("Bass", "Oscillator") + "," +
                         track("Bass", "Oscillator", R"(, "inserts": [{"type": "Filter", "id": 40}])"),
                     {"Bass"}, {"Bass"});
    plan.getDynamicObject()->setProperty("nodes", parse(R"([{"id": 3, "type": "LFO", "params": {}}])"));
    plan.getDynamicObject()->setProperty("modulations", parse(R"([{"source": 3, "dest": 40, "destParam": "cutoff"}])"));
    plan.getDynamicObject()->setProperty("mode", "merge");
    apply(plan);
    EXPECT_EQ(trackNames(doc), (juce::StringArray{"Bass", "Bass 2"}));
}

TEST_F(AIIntegrationServiceLocalSongRepairTest, ARestatedTrackThatWouldGetNoNotesIsLeftOut) {
    const auto notes = apply(song(track("Bass", "Oscillator") + "," + track("Bass", "Oscillator"), {"Bass"}, {"Bass"}));
    EXPECT_EQ(trackNames(doc), juce::StringArray{"Bass"});
    EXPECT_TRUE(notes.contains("restated")) << notes;
}

// Regression test for 'asks for instrument "Filter"': an effect written as a track sank the whole song.
TEST_F(AIIntegrationServiceLocalSongRepairTest, AnEffectWrittenAsATrackWithNoNotesIsLeftOut) {
    const auto notes =
        apply(song(track("Bass", "Oscillator") + "," + track("BassFilter", "Filter"), {"Bass"}, {"Bass"}));
    EXPECT_EQ(trackNames(doc), juce::StringArray{"Bass"});
    EXPECT_TRUE(notes.contains("\"BassFilter\"")) << notes;
}

// Regression test for a writeLane with only a node id refusing the whole song.
TEST_F(AIIntegrationServiceLocalSongRepairTest, AnAutomationLaneWithNoPointsIsLeftOut) {
    const auto notes = apply(song(track("Bass", "Oscillator", R"(, "inserts": [{"type": "Filter", "id": 40}])") +
                                      R"(,{"op": "writeLane", "nodeId": 40})",
                                  {"Bass"}, {"Bass"}));
    EXPECT_TRUE(notes.contains("no points")) << notes;
}

} // namespace synth
