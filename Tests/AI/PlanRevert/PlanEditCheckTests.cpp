// Which of the user's edits an edit plan depends on (AI/PlanRevert/PlanEditCheck.h), over plain JSON snapshots.
#include "AI/PlanRevert/PlanEditCheck.h"
#include <gtest/gtest.h>

namespace synth::planedits {

namespace {

using planrevert::PlanSnapshot;

juce::var parse(const juce::String& json) {
    const auto value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << json;
    return value;
}

struct Project {
    juce::String cutoff = "2000", x = "0", level = "0.5";
    bool filter = true, reverb = false, cable = true;
    juce::String tracks =
        R"([{"id":1,"kind":0,"name":"Bass","bindingUuid":"o2","clips":[{"id":5,"startBeat":0}],"lanes":[]}])";
    juce::String sections = "[]";
    double tempo = 120.0;

    PlanSnapshot snapshot() const {
        PlanSnapshot result;
        juce::StringArray nodes{R"({"id":2,"uuid":"o2","type":"Oscillator","params":{"level":)" + level + "}}"};
        if (filter)
            nodes.add(R"({"id":1,"uuid":"f1","type":"Filter","position":{"x":)" + x + R"(,"y":0},"params":{"cutoff":)" +
                      cutoff + "}}");
        if (reverb)
            nodes.add(R"({"id":3,"uuid":"r3","type":"Reverb","params":{"mix":0.3}})");
        result.graph = parse(R"({"nodes":[)" + nodes.joinIntoString(",") + R"(],"connections":[)" +
                             (filter && cable ? R"({"src":2,"srcPort":0,"dst":1,"dstPort":0})" : "") + "]}");
        result.timeline = parse(R"({"tracks":)" + tracks + R"(,"sections":)" + sections + "}");
        result.tempo = tempo;
        return result;
    }
};

const char* const kFilterPlan =
    R"({"mode":"merge","nodes":[{"id":1,"type":"Filter","params":{"cutoff":800}}],"connections":[]})";
const char* const kNotesPlan = R"({"mode":"merge","nodes":[],"timelineOps":[{"op":"placeClips","track":"Bass"}]})";

std::vector<Edit> matter(const Project& was, const Project& is, const juce::String& plan, bool merge = true) {
    return editsThatMatter(was.snapshot(), is.snapshot(), parse(plan), merge);
}

} // namespace

TEST(PlanEditCheckTests, OnlyWhatThePlanNamesMatters) {
    Project was, is;
    is.cutoff = "5000";
    const auto edits = matter(was, is, kFilterPlan);
    ASSERT_EQ(edits.size(), 1u);
    EXPECT_EQ(edits[0].name, "Filter");
    EXPECT_EQ(edits[0].how, Edit::How::changed);
    EXPECT_FALSE(edits[0].lost);
    EXPECT_TRUE(matter(was, is, kNotesPlan).empty()) << "the notes do not use the Filter";

    Project other;
    other.level = "0.1";
    EXPECT_TRUE(matter(was, other, kFilterPlan).empty());
    EXPECT_EQ(editsBetween(was.snapshot(), other.snapshot()).size(), 1u) << "still an edit of the project";
}

TEST(PlanEditCheckTests, AMovedCardAndAChangePutBackAreNoEdits) {
    Project was, moved;
    moved.x = "640";
    EXPECT_TRUE(editsBetween(was.snapshot(), moved.snapshot()).empty());
    EXPECT_TRUE(editsBetween(was.snapshot(), Project().snapshot()).empty());
}

TEST(PlanEditCheckTests, ADeletedModuleThePlanChangesIsLost) {
    Project was, is;
    is.filter = false;
    const auto edits = matter(was, is, kFilterPlan);
    ASSERT_EQ(edits.size(), 1u) << "its cable went with it and is not a second change";
    EXPECT_EQ(edits[0].how, Edit::How::deleted);
    EXPECT_TRUE(edits[0].lost);
    EXPECT_TRUE(onlyDeleted(edits));
    EXPECT_FALSE(matter(was, is, kFilterPlan, /*merge=*/false)[0].lost) << "a plan that replaces the patch still fits";
}

TEST(PlanEditCheckTests, ACableCountsOnlyWhereThePlanWires) {
    Project was, is;
    is.cable = false;
    EXPECT_TRUE(matter(was, is, kFilterPlan).empty()) << "the plan only turns a knob";
    EXPECT_EQ(matter(was, is, R"({"mode":"merge","nodes":[],"connections":[{"src":2,"dst":1}]})").size(), 1u);
}

TEST(PlanEditCheckTests, AnAddedModuleCountsWhenItTookTheIdThePlanPicked) {
    Project was, is;
    is.reverb = true;
    EXPECT_TRUE(matter(was, is, kFilterPlan).empty());
    const auto edits = matter(was, is, R"({"mode":"merge","nodes":[{"id":3,"type":"Delay"}],"connections":[]})");
    ASSERT_EQ(edits.size(), 1u);
    EXPECT_EQ(edits[0].how, Edit::How::added);
    EXPECT_EQ(edits[0].name, "Reverb");
}

TEST(PlanEditCheckTests, TracksCountByTheNameThePlanUses) {
    Project was, renamed, gone, notes;
    renamed.tracks = was.tracks.replace("Bass", "Low");
    gone.tracks = "[]";
    notes.tracks = was.tracks.replace(R"("startBeat":0)", R"("startBeat":8)");
    for (const auto* is : {&renamed, &gone, &notes}) {
        const auto edits = matter(was, *is, kNotesPlan);
        ASSERT_EQ(edits.size(), 1u);
        EXPECT_EQ(edits[0].name, "Bass");
        EXPECT_TRUE(matter(was, *is, kFilterPlan).empty());
    }
    EXPECT_EQ(matter(was, gone, kNotesPlan)[0].how, Edit::How::deleted);
}

// The engine reports no merge for a plan without a patch: that is not a plan that wipes the patch.
TEST(PlanEditCheckTests, NotesAloneDoNotMakeEveryModuleCount) {
    Project was, is;
    is.cutoff = "5000";
    const juce::String notes = R"({"timelineOps":[{"op":"placeClips","track":"Bass"}]})";
    EXPECT_TRUE(matter(was, is, notes, /*merge=*/false).empty());
    EXPECT_EQ(matter(was, is, R"({"nodes":[{"id":2,"type":"Oscillator"}],"connections":[]})", false).size(), 1u)
        << "a plan that replaces the patch would wipe the change";
}

// The plan that runs is the placed one: with a copy of Bass made first, the model's "track 1" is written as 2.
TEST(PlanEditCheckTests, ThePlacedPlanSaysWhichTracksCount) {
    const juce::String bass = R"({"id":1,"name":"Bass","clips":[]})", lead = R"({"id":2,"name":"Lead","clips":[]})",
                       leadEdited = R"({"id":2,"name":"Lead","clips":[{"id":9}]})",
                       top = R"({"id":3,"name":"Top","clips":[]})", twin = R"({"id":4,"name":"Bass","clips":[]})";
    const auto with = [](const juce::StringArray& tracks) {
        Project project;
        project.tracks = "[" + tracks.joinIntoString(",") + "]";
        return project.snapshot();
    };
    const auto ops = [](const juce::String& track) {
        return parse(R"({"mode":"merge","nodes":[],"timelineOps":[{"op":"placeClips","track":)" + track + "}]}");
    };
    planplace::Placement placed;
    placed.copies = {{0, "Bass 2"}};
    placed.plan = ops(R"({"index":2})");
    const auto byIndex = ops(R"({"index":1})");
    const auto edits = editsThatMatter(with({bass, lead}), with({bass, leadEdited}), byIndex, true, &placed);
    ASSERT_EQ(edits.size(), 1u);
    EXPECT_EQ(edits[0].name, "Lead");
    const auto moved = editsThatMatter(with({bass, lead}), with({top, bass, lead}), byIndex, true, &placed);
    ASSERT_EQ(moved.size(), 1u) << "track 1 is another track now";

    // A second track with the sound of Bass leaves Bass alone, and an old "Bass 2" that went has no part in it.
    placed.plan = ops(R"("Bass 2")");
    const juce::String old = bass.replace("Bass", "Bass 2").replace(R"("id":1)", R"("id":7)");
    const auto byName = ops(R"("Bass")");
    EXPECT_TRUE(
        editsThatMatter(with({bass, old}), with({bass.replace("[]", R"([{"id":9}])")}), byName, true, &placed).empty());

    // The placement writes an index of its own for two tracks of one name, counted in the project as it is now.
    placed.copies.clear();
    placed.plan = ops(R"({"index":1})");
    EXPECT_TRUE(editsThatMatter(with({bass, twin}), with({top, bass, twin}), byName, true, &placed).empty());
}

TEST(PlanEditCheckTests, AValueALaneDrivesIsNotTheUsersEdit) {
    const juce::String lane = R"("lanes":[{"nodeUuid":"f1","paramId":"cutoff","recordMode":1,"points":[]}])";
    Project was, is;
    was.tracks = is.tracks = was.tracks.replace(R"("lanes":[])", lane);
    is.cutoff = "731"; // playback left it here
    EXPECT_TRUE(matter(was, is, kFilterPlan).empty());
    was.tracks = is.tracks = was.tracks.replace(R"("recordMode":1)", R"("recordMode":0)");
    EXPECT_EQ(matter(was, is, kFilterPlan).size(), 1u) << "a lane that is off drives nothing";
}

TEST(PlanEditCheckTests, TempoCountsForAPlanThatSetsIt) {
    Project was, is;
    is.tempo = 140.0;
    EXPECT_TRUE(matter(was, is, kFilterPlan).empty());
    const auto edits = matter(was, is, R"({"nodes":[],"timelineOps":[{"op":"setTempo","bpm":90}]})");
    ASSERT_EQ(edits.size(), 1u);
    EXPECT_EQ(edits[0].name, "the tempo");
}

TEST(PlanEditCheckTests, NamesAreCountedAndDeletionsComeFirst) {
    Project was, is;
    is.level = "0.1";
    is.filter = false;
    const auto edits = editsBetween(was.snapshot(), is.snapshot());
    ASSERT_EQ(edits.size(), 2u);
    EXPECT_EQ(nameList(edits), "Filter and 1 more");
    EXPECT_FALSE(onlyDeleted(edits));
    EXPECT_EQ(nameList({{"Filter"}}), "Filter");
    EXPECT_EQ(nameList({{"A"}, {"B"}, {"C"}}), "A and 2 more");
}

} // namespace synth::planedits
