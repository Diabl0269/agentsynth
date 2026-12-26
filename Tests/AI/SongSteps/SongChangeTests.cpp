// The answer to "change this song while it builds": what is read from it, and the words the offer says it in; and
// the chain of a song and its changes, whose streams end in any order while one song wins.
#include "AI/SongSteps/SongBuildChain.h"
#include "AI/SongSteps/SongChange.h"
#include <gtest/gtest.h>

using namespace synth::songsteps;

namespace {

const juce::String kPlan =
    R"("plan":{"title":"Dark","bpm":174,"key":"A minor","sections":[{"name":"Drop","bars":32,"energy":5}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Drop"]}]},
    "steps":[{"id":"pattern:Kit","kind":"pattern","label":"Writing the drums"}])";

juce::String answer(const juce::String& body) { return "{\"changeId\":\"c1\"," + body + "," + kPlan + "}"; }

SongChange parsed(const juce::String& json) {
    SongChange change;
    juce::String error;
    EXPECT_TRUE(parseSongChange(json, change, error)) << error;
    return change;
}

juce::String rowText(const SongChange& change, const juce::String& label) {
    for (const auto& row : changeRows(change))
        if (row.label == label)
            return row.value;
    return "(none)";
}

const juce::String kNoKeys = answer(R"("changesNothing":false,"removed":["Keys"],"added":[],
    "redone":{"notes":["Kit","Bass","Lead"],"sounds":[],"automation":false},
    "kept":{"notes":["Pad"],"sounds":["Kit","Bass","Lead","Pad"],"automation":false},
    "sections":{"removed":[],"added":[],"changed":[]},"tempo":null,"key":null,
    "price":{"units":2,"estimatedUsd":0.008},"planCharged":0)");

} // namespace

TEST(SongChangeAnswer, ReadsTheDiffThePriceAndTheChangedPlan) {
    const auto change = parsed(kNoKeys);
    EXPECT_EQ(change.changeId, juce::String("c1"));
    EXPECT_EQ(change.units, 2);
    EXPECT_FALSE(change.planCharged);
    EXPECT_EQ(change.plan.title, juce::String("Dark"));
    ASSERT_EQ(change.steps.size(), 1u);
    const std::vector<ChangeRow> wanted{
        {"Remove", "Keys"}, {"Redo", "The notes of Kit, Bass and Lead"}, {"Keep", "Pad, and every sound"}};
    EXPECT_EQ(changeRows(change), wanted);
}

TEST(SongChangeAnswer, AFreeRemovalKeepsEverythingElse) {
    const auto change = parsed(answer(R"("removed":["Keys"],"redone":{"notes":[],"sounds":[],"automation":false},
        "kept":{"notes":["Pad"],"sounds":["Pad"],"automation":true},"price":{"units":0,"estimatedUsd":0},"planCharged":1)"));
    EXPECT_EQ(rowText(change, "Keep"), juce::String("Everything else"));
    EXPECT_EQ(rowText(change, "Redo"), juce::String("(none)"));
    EXPECT_TRUE(change.planCharged);
    EXPECT_EQ(changeButtonText(change.units), juce::String::fromUTF8("Change it \xC2\xB7 Free"));
}

TEST(SongChangeAnswer, AddedTracksSectionsTempoAndKeyEachSaySo) {
    const auto change = parsed(answer(R"("removed":[],"added":["Choir"],
        "redone":{"notes":["Bass","Choir"],"sounds":["Lead","Choir"],"automation":true},
        "kept":{"notes":["Lead"],"sounds":["Bass"],"automation":false},
        "sections":{"removed":["Break"],"added":["Outro"],"changed":["Drop"]},
        "tempo":{"from":174,"to":160},"key":{"from":"A minor","to":"C major"},
        "price":{"units":3,"estimatedUsd":0.01},"planCharged":true)"));
    EXPECT_EQ(rowText(change, "Remove"), juce::String("The Break section"));
    EXPECT_EQ(rowText(change, "Add"), juce::String("Choir and the Outro section"));
    EXPECT_EQ(rowText(change, "Change"),
              juce::String("Tempo 174 to 160 BPM, key A minor to C major and the Drop section"));
    // An added track is not also listed as made again.
    EXPECT_EQ(rowText(change, "Redo"), juce::String("The notes of Bass, the sound of Lead and the automation"));
    EXPECT_EQ(rowText(change, "Keep"), juce::String("The notes of Lead, and the sound of Bass"));
    EXPECT_TRUE(change.planCharged);
}

TEST(SongChangeAnswer, AnAnswerThatChangesNothingNeedsNoPlan) {
    const auto change = parsed(R"({"changesNothing":true,"planCharged":0})");
    EXPECT_TRUE(change.changesNothing);
    SongPlan plan;
    plan.bpm = 174;
    plan.key = "A minor";
    EXPECT_EQ(changesNothingText("make it 174", plan), juce::String("The song is already at 174 BPM."));
    EXPECT_EQ(changesNothingText("in A minor please", plan), juce::String("The song is already in A minor."));
    EXPECT_EQ(changesNothingText("keep the pad", plan), juce::String("The song already is what you asked for."));
}

TEST(SongChangeAnswer, AnUnreadablePriceIsRefusedAndNeverShownAsFree) {
    SongChange change;
    juce::String error;
    EXPECT_FALSE(parseSongChange(answer(R"("price":{})"), change, error));
    EXPECT_FALSE(parseSongChange(answer(R"("removed":[])"), change, error));
    EXPECT_FALSE(parseSongChange(R"({"changesNothing":false,"price":{"units":1}})", change, error));
    EXPECT_FALSE(parseSongChange("not json", change, error));
}

TEST(SongChangeAnswer, ButtonAndShortageWordsCountUses) {
    EXPECT_EQ(changeButtonText(1), juce::String::fromUTF8("Change it \xC2\xB7 1 more use"));
    EXPECT_EQ(changeButtonText(2), juce::String::fromUTF8("Change it \xC2\xB7 2 more uses"));
    EXPECT_EQ(usesShortText(2, 1), juce::String("This needs 2 and you have 1 left."));
}

TEST(SongChangeAnswer, AStepMadeAgainSaysSoAndAnAddedOneKeepsTheServersWords) {
    auto change = parsed(kNoKeys);
    EXPECT_EQ(changeStepLabel({"pattern:Bass", StepKind::pattern, "Writing the bass line"}, change),
              juce::String("Rewriting Bass"));
    change.added.add("Bass");
    EXPECT_EQ(changeStepLabel({"pattern:Bass", StepKind::pattern, "Writing the bass line"}, change),
              juce::String("Writing the bass line"));
    EXPECT_EQ(changeStepLabel({"sections", StepKind::sections, "Laying out"}, change), juce::String("Laying out"));
}

TEST(SongChangeRefusals, OnlyARefusalTheServerForgivesKeepsTheOffer) {
    for (int status : {429, 402, 503})
        EXPECT_TRUE(changeRefusal(status, {}, true).offerStays) << status;
    EXPECT_TRUE(changeRefusal(409, "CHANGE_IN_PROGRESS", true).offerStays);
    EXPECT_FALSE(changeRefusal(404, "CHANGE_NOT_FOUND", true).offerStays);
    EXPECT_FALSE(changeRefusal(409, "CHANGE_ALREADY_CONFIRMED", true).offerStays);
    EXPECT_FALSE(changeRefusal(500, {}, true).offerStays);
}

TEST(SongChangeRefusals, EveryRefusalOfAMessageHasWordsAndNoneKeepsAnOffer) {
    struct Case {
        int status;
        const char* code;
        bool again;
    };
    for (const auto& c :
         {Case{404, "BUILD_NOT_FOUND", false}, Case{409, "CHANGE_IN_PROGRESS", true},
          Case{409, "BUILD_SUPERSEDED", true}, Case{429, "QUOTA_EXCEEDED", true}, Case{429, "", true},
          Case{503, "SERVICE_CAPACITY_EXCEEDED", true}, Case{502, "GENERATION_FAILED", true}, Case{0, "", true}}) {
        const auto refusal = changeRefusal(c.status, c.code, false);
        EXPECT_TRUE(refusal.text.isNotEmpty()) << c.code;
        EXPECT_FALSE(refusal.offerStays) << c.code;
        EXPECT_EQ(refusal.canAskAgain, c.again) << c.code << c.status;
    }
    EXPECT_TRUE(changeRefusal(429, "QUOTA_EXCEEDED", true).outOfUses);
}

// -- the chain ------------------------------------------------------------------------------------------------------

namespace {

StreamEvent line(const char* json) {
    const auto event = parseStreamLine(json);
    EXPECT_TRUE(event.has_value()) << json;
    return event.value_or(StreamEvent{});
}

const char* const kSteps1 =
    R"({"type":"steps","buildId":"b1","steps":[{"id":"a","kind":"track","label":"A"},{"id":"b","kind":"pattern","label":"B"}]})";
const char* const kSteps2 =
    R"({"type":"steps","buildId":"b2","steps":[{"id":"a","kind":"track","label":"A"},{"id":"c","kind":"pattern","label":"C"}]})";
const char* const kDone = R"({"type":"done","envelope":{"mode":"merge"},"summary":{}})";
const char* const kSuperseded = R"({"type":"superseded"})";

struct TwoBuilds {
    TwoBuilds() {
        first = chain.begin();
        chain.apply(first, line(kSteps1));
        chain.apply(first, line(R"({"type":"step","id":"a","status":"done"})"));
        change = chain.begin();
    }
    SongBuildChain chain;
    int first = -1, change = -1;
};

} // namespace

TEST(SongStepsEvents, TheFirstLineCarriesTheBuildIdAndAnOldServerSendsNone) {
    EXPECT_EQ(line(kSteps1).buildId, juce::String("b1"));
    EXPECT_TRUE(line(R"({"type":"steps","steps":[]})").buildId.isEmpty());
    EXPECT_EQ(line(kSuperseded).type, EventType::superseded);
    const auto reused = line(R"({"type":"step","id":"a","status":"done","reused":true,"ms":0})");
    EXPECT_TRUE(reused.reused);
    EXPECT_EQ(reused.ms, 0);
}

TEST(SongBuildChainTest, TheCardMovesToTheChangeWhenItsStepsArriveNotBefore) {
    TwoBuilds b;
    EXPECT_EQ(b.chain.shown(), b.first);
    EXPECT_TRUE(b.chain.changeableBuildId().isEmpty()); // the change has no id yet: nothing can be asked of it
    b.chain.apply(b.change, line(kSteps2));
    EXPECT_EQ(b.chain.shown(), b.change);
    EXPECT_EQ(b.chain.changeableBuildId(), juce::String("b2"));
    EXPECT_TRUE(b.chain.isChanging());
}

TEST(SongBuildChainTest, SupersededMayArriveBeforeOrAfterTheChangedSong) {
    {
        TwoBuilds b;
        b.chain.apply(b.change, line(kSteps2));
        b.chain.apply(b.first, line(kSuperseded));
        EXPECT_TRUE(b.chain.isAlive()); // the changed song is still on its way
        EXPECT_TRUE(b.chain.wantsSong(b.change));
        b.chain.delivered(b.change, line(kDone));
        EXPECT_FALSE(b.chain.isAlive());
        EXPECT_EQ(b.chain.deliveredBuild(), b.change);
    }
    {
        TwoBuilds b;
        b.chain.apply(b.change, line(kSteps2));
        b.chain.delivered(b.change, line(kDone));
        EXPECT_FALSE(b.chain.isAlive());
        EXPECT_FALSE(b.chain.wantsSong(b.first)); // its song at the same moment is dropped
    }
}

TEST(SongBuildChainTest, AFailedChangeGivesTheFirstSongBackAndItsStepsRunAgain) {
    TwoBuilds b;
    b.chain.apply(b.change, line(kSteps2));
    // The first stream may say "running" again before the change's own stream has said it failed.
    EXPECT_TRUE(b.chain.apply(b.first, line(R"({"type":"step","id":"a","status":"running"})")));
    b.chain.failed(b.change, "no", true);
    EXPECT_EQ(b.chain.shown(), b.first);
    EXPECT_TRUE(b.chain.isAlive());
    EXPECT_FALSE(b.chain.isChanging());
    EXPECT_EQ(b.chain.build(b.first).model.finishedCount(), 0);
    EXPECT_EQ(b.chain.changeableBuildId(), juce::String("b1"));
    EXPECT_TRUE(b.chain.wantsSong(b.first));
}

TEST(SongBuildChainTest, WithoutAChangeAFinishedStepStillNeverGoesBack) {
    SongBuildChain chain;
    const int only = chain.begin();
    chain.apply(only, line(kSteps1));
    chain.apply(only, line(R"({"type":"step","id":"a","status":"done"})"));
    EXPECT_FALSE(chain.apply(only, line(R"({"type":"step","id":"a","status":"running"})")));
    EXPECT_EQ(chain.build(only).model.finishedCount(), 1);
}

TEST(SongBuildChainTest, TheLateFirstSongGoesInAndTheChangedOneFollows) {
    TwoBuilds b;
    b.chain.apply(b.change, line(kSteps2));
    ASSERT_TRUE(b.chain.wantsSong(b.first));
    b.chain.delivered(b.first, line(kDone));
    EXPECT_TRUE(b.chain.isAlive());
    EXPECT_EQ(b.chain.shown(), b.change);
    ASSERT_TRUE(b.chain.wantsSong(b.change));
    b.chain.delivered(b.change, line(kDone));
    EXPECT_FALSE(b.chain.isAlive());
}

TEST(SongBuildChainTest, BothFailedEndsTheWork) {
    TwoBuilds b;
    b.chain.apply(b.first, line(kSuperseded));
    b.chain.failed(b.change, "The connection dropped.", false);
    EXPECT_FALSE(b.chain.isAlive());
    EXPECT_EQ(b.chain.deliveredBuild(), -1);
}

TEST(SongBuildChainTest, AChangeOfAChangeWins) {
    TwoBuilds b;
    b.chain.apply(b.change, line(kSteps2));
    const int third = b.chain.begin();
    b.chain.delivered(third, line(kDone));
    EXPECT_FALSE(b.chain.wantsSong(b.first));
    EXPECT_FALSE(b.chain.wantsSong(b.change));
    EXPECT_FALSE(b.chain.isAlive());
}
