// The three-way revert behind a card's Undo and Apply again: what comes back, what stays, what is asked.
#include "AI/PlanRevert/PlanRevert.h"
#include <gtest/gtest.h>

namespace synth::planrevert {

namespace {

juce::var parse(const juce::String& json) {
    const auto value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << json;
    return value;
}

// A graph snapshot: Filter 1 (cutoff, res), Osc 2; one cable.
juce::String graph(const juce::String& cutoff, const juce::String& res, const juce::String& extraNodes = {},
                   const juce::String& cables = R"({"src":2,"dst":1,"srcPort":0,"dstPort":0})") {
    return R"({"nodes":[{"id":1,"uuid":"f1","type":"Filter","params":{"cutoff":)" + cutoff + R"(,"res":)" + res +
           R"(}},{"id":2,"uuid":"o2","type":"Oscillator","params":{"freq":440}})" + extraNodes +
           R"(],"connections":[)" + cables + "]}";
}

bool same(const juce::var& a, const juce::String& json) { return sameVar(a, parse(json)); }

} // namespace

TEST(PlanRevertTests, CleanRevertGivesTheOldValuesBack) {
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.5"));
    std::vector<Conflict> conflicts;
    EXPECT_TRUE(sameVar(revert(before, after, after, false, &conflicts), before));
    EXPECT_TRUE(conflicts.empty());
}

TEST(PlanRevertTests, AHandEditOnAnotherSettingIsKept) {
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.2"));
    const auto current = parse(graph("800", "0.9"));
    std::vector<Conflict> conflicts;
    EXPECT_TRUE(same(revert(before, after, current, false, &conflicts), graph("2000", "0.9")));
    EXPECT_TRUE(conflicts.empty());
}

TEST(PlanRevertTests, AnOverlapIsReportedAndKeepMineKeepsTheUsersValue) {
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.5"));
    const auto current = parse(graph("1234", "0.5"));
    std::vector<Conflict> conflicts;
    EXPECT_TRUE(same(revert(before, after, current, true, &conflicts), graph("1234", "0.2")));
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_EQ(conflicts[0].part, "Filter");
    EXPECT_EQ(conflicts[0].setting, "cutoff");
}

TEST(PlanRevertTests, UndoAllPutsEverythingBackOverTheUsersValue) {
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.5"));
    const auto current = parse(graph("1234", "0.5"));
    EXPECT_TRUE(same(revert(before, after, current, false), graph("2000", "0.2")));
}

TEST(PlanRevertTests, ANodeThePlanAddedGoesAndOneTheUserAlreadyDeletedStaysDeleted) {
    const juce::String added = R"(,{"id":3,"uuid":"r3","type":"Reverb","params":{"mix":0.3}})";
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("2000", "0.2", added));
    EXPECT_TRUE(sameVar(revert(before, after, after, false), before));
    EXPECT_TRUE(sameVar(revert(before, after, before, false), before));
}

TEST(PlanRevertTests, ANodeThePlanAddedAndTheUserChangedAsksAndKeepMineKeepsIt) {
    const juce::String added = R"(,{"id":3,"uuid":"r3","type":"Reverb","params":{"mix":0.3}})";
    const juce::String edited = R"(,{"id":3,"uuid":"r3","type":"Reverb","params":{"mix":0.9}})";
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("2000", "0.2", added));
    const auto current = parse(graph("2000", "0.2", edited));
    std::vector<Conflict> conflicts;
    EXPECT_TRUE(same(revert(before, after, current, true, &conflicts), graph("2000", "0.2", edited)));
    ASSERT_EQ(conflicts.size(), 1u);
    EXPECT_EQ(conflicts[0].part, "Reverb");
    EXPECT_TRUE(sameVar(revert(before, after, current, false), before));
}

TEST(PlanRevertTests, ANodeThePlanRemovedComesBackWithItsCables) {
    const juce::String removed = R"(,{"id":3,"uuid":"r3","type":"Reverb","params":{"mix":0.3}})";
    const juce::String cableOut = R"(,{"src":1,"dst":3,"srcPort":0,"dstPort":0})";
    const auto before = parse(graph("2000", "0.2", removed, R"({"src":2,"dst":1,"srcPort":0,"dstPort":0})" + cableOut));
    const auto after = parse(graph("2000", "0.2"));
    const auto restored = revert(before, after, after, false);
    EXPECT_TRUE(sameVar(restored, before));
    // Apply again: the same call with the two swapped takes it out once more.
    EXPECT_TRUE(sameVar(revert(after, before, restored, false), after));
}

TEST(PlanRevertTests, CablesAreASetAndACableToAGoneNodeIsDropped) {
    const juce::String added = R"(,{"id":3,"uuid":"r3","type":"Reverb","params":{"mix":0.3}})";
    const juce::String cable = R"(,{"src":1,"dst":3,"srcPort":0,"dstPort":0})";
    const juce::String mine = R"(,{"src":3,"dst":2,"srcPort":0,"dstPort":0})";
    const auto before = parse(graph("2000", "0.2"));
    const auto after = parse(graph("2000", "0.2", added, R"({"src":2,"dst":1,"srcPort":0,"dstPort":0})" + cable));
    // The user wired the new node onward too; undoing the node leaves no cable pointing at it.
    const auto current =
        parse(graph("2000", "0.2", added, R"({"src":2,"dst":1,"srcPort":0,"dstPort":0})" + cable + mine));
    EXPECT_TRUE(sameVar(revert(before, after, current, false), before));
}

TEST(PlanRevertTests, AModulationToAGoneNodeIsDropped) {
    const auto withMods = [](const juce::String& extraNodes, const juce::String& mods) {
        auto value = parse(graph("2000", "0.2", extraNodes));
        value.getDynamicObject()->setProperty("modulations", parse("[" + mods + "]"));
        return value;
    };
    const juce::String added = R"(,{"id":3,"uuid":"l3","type":"LFO","params":{"rate":2}})";
    const juce::String kept = R"({"source":2,"dest":1,"destPort":1,"amount":0.5})";
    const juce::String mine = R"(,{"source":3,"dest":1,"destPort":2,"amount":0.3})";
    const juce::String nudged = R"(,{"source":3,"dest":1,"destPort":2,"amount":0.30000001})";
    const auto before = withMods({}, kept);

    // The user modulated from the module the plan added; undoing the plan takes that modulation with it.
    EXPECT_TRUE(sameVar(revert(before, withMods(added, kept), withMods(added, kept + mine), false), before));

    // The carry a reopened chat does: a load nudged the amount, and the state is from before the module was there.
    EXPECT_TRUE(sameVar(revert(withMods(added, kept + nudged), withMods(added, kept + mine), before, false), before));
}

TEST(PlanRevertTests, TimelineTracksAreKeyedAndALaterClipStays) {
    const auto before = parse(R"({"nextTrackId":2,"tracks":[{"id":1,"name":"Drums","clips":[]}]})");
    const auto after =
        parse(R"({"nextTrackId":3,"tracks":[{"id":1,"name":"Drums","clips":[]},{"id":2,"name":"Bass","clips":[]}]})");
    const auto current = parse(R"({"nextTrackId":4,"tracks":[{"id":1,"name":"Drums","clips":[{"id":9,"name":"mine"}]},
                                  {"id":2,"name":"Bass","clips":[]}]})");
    const auto result = revert(before, after, current, false);
    EXPECT_TRUE(
        same(result, R"({"nextTrackId":4,"tracks":[{"id":1,"name":"Drums","clips":[{"id":9,"name":"mine"}]}]})"));
}

TEST(PlanRevertTests, StateFollowsWhereThePlansValuesAre) {
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.5"));
    EXPECT_EQ(stateOf(before, after, after), PlanState::applied);
    EXPECT_EQ(stateOf(before, after, before), PlanState::undone);
    EXPECT_EQ(stateOf(before, after, parse(graph("800", "0.2"))), PlanState::changed);
    // Undo, keep mine: the user's value stays, the plan's is nowhere and the rest is back, so the card reads undone.
    EXPECT_EQ(stateOf(before, after, parse(graph("1234", "0.2"))), PlanState::undone);
}

TEST(PlanRevertTests, ApplyAgainOverridesAHandEditOfTheSameSetting) {
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.5"));
    const auto current = parse(graph("1234", "0.2"));
    EXPECT_TRUE(same(revert(after, before, current, false), graph("800", "0.5")));
}

TEST(PlanRevertTests, TheSnapshotRoundTripsThroughOneVar) {
    PlanSnapshot snapshot;
    snapshot.graph = parse(graph("1", "2"));
    snapshot.tempo = 93.5;
    snapshot.songKey = 7;
    const auto back = PlanSnapshot::fromVar(snapshot.asVar());
    EXPECT_TRUE(sameVar(back.graph, snapshot.graph));
    EXPECT_EQ(back.tempo, 93.5);
    EXPECT_TRUE(sameVar(back.songKey, juce::var(7)));
    EXPECT_TRUE(back.macros.isVoid());
}

TEST(PlanRevertTests, ACardALaterCardOverwroteIsNotReadAsUndone) {
    // Card 1 set the cutoff 2000 -> 800; card 2 then set it 800 -> 300. Card 1 was never undone.
    const auto before = parse(graph("2000", "0.2")), after = parse(graph("800", "0.2"));
    EXPECT_EQ(stateOf(before, after, parse(graph("300", "0.2"))), PlanState::elsewhere);
    EXPECT_EQ(stateOf(before, after, parse(graph("2000", "0.2"))), PlanState::undone);
    EXPECT_EQ(stateOf(before, after, after), PlanState::applied);
}

} // namespace synth::planrevert
