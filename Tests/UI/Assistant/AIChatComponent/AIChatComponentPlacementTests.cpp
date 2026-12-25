// The Place row in the chat: a plan whose new part meets music that is there asks New track, Replace or Merge, on the
// edit plan card and on the song plan card, and a plan with nothing in its way may apply by itself.
#include "../../../TestWait.h"
#include "AI/Mcp/McpAgentAsk.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/PlaceRow.h"
#include "UserSettings.h"

using namespace plan_rig;
using synth::PlaceRow;
using synth::planplace::Choice;

namespace {

juce::String drumPlan(int startBeat, int beats, int pitch, bool newTrack = true, const juce::String& name = "Drums") {
    juce::String ops;
    if (newTrack)
        ops << R"({"op":"addInstrumentTrack","name":")" << name << R"(","instrument":"Drum Kit"},)";
    ops << R"({"op":"placeClips","track":")" << name << R"(","clips":[{"startBeat":)" << startBeat
        << R"(,"lengthBeats":)" << beats << R"(,"notes":[{"startBeat":0,"lengthBeats":1,"pitch":)" << pitch
        << R"(,"velocity":100}]}]})";
    return R"({"timelineOps":[)" + ops + "]}";
}

// "start:pitch" of each clip, in order of start.
juce::String musicOf(const synth::TimelineDoc& doc, const juce::String& name) {
    for (const auto& track : doc.getTracks()) {
        if (track.name != name)
            continue;
        std::vector<std::pair<double, int>> clips;
        for (const auto& c : track.clips)
            clips.emplace_back(c.startBeat, c.notes.empty() ? -1 : c.notes.front().pitch);
        std::sort(clips.begin(), clips.end());
        juce::StringArray parts;
        for (const auto& [start, pitch] : clips)
            parts.add(juce::String((int)start) + ":" + juce::String(pitch));
        return parts.joinIntoString(" ");
    }
    return "no track";
}

template <typename T>
std::vector<T*> allOf(juce::Component& root) {
    std::vector<T*> found;
    std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
        for (auto* child : c.getChildren()) {
            if (auto* hit = dynamic_cast<T*>(child))
                found.push_back(hit);
            walk(*child);
        }
    };
    walk(root);
    return found;
}

PlaceRow* lastRow(synth::AIChatComponent& chat) {
    const auto rows = allOf<PlaceRow>(chat);
    return rows.empty() ? nullptr : rows.back();
}

bool asks(synth::AIChatComponent& chat) {
    auto* row = lastRow(chat);
    return row != nullptr && row->isShown() && row->getWantsKeyboardFocus();
}

void pickByKeys(PlaceRow& row, int rights) {
    for (int i = 0; i < std::abs(rights); ++i)
        row.keyPressed(juce::KeyPress(rights > 0 ? juce::KeyPress::rightKey : juce::KeyPress::leftKey));
}

void setAutoApply(juce::ApplicationProperties& props, bool on) {
    if (on)
        props.getUserSettings()->setValue(synth::kApplyPlansByThemselvesSettingKey, true);
    else
        props.getUserSettings()->removeValue(synth::kApplyPlansByThemselvesSettingKey);
}

// Drums play bars 1-16 as four clips; then the next answer is asked for.
struct DrumsRig {
    explicit DrumsRig(bool hosted = true)
        : rig(hosted) {
        setAutoApply(rig.props, false);
        rig.service.setUndoManager(&rig.host.undo);
        auto plan =
            juce::String(R"({"timelineOps":[{"op":"addInstrumentTrack","name":"Drums","instrument":"Drum Kit"},)"
                         R"({"op":"placeClips","track":"Drums","clips":[)");
        for (int i = 0; i < 4; ++i)
            plan << (i > 0 ? "," : "") << R"({"startBeat":)" << i * 16
                 << R"(,"lengthBeats":16,"notes":[{"startBeat":0,"lengthBeats":1,"pitch":)" << 36 + i
                 << R"(,"velocity":100}]})";
        const auto first = rig.service.applyProjectEdit(juce::JSON::parse(plan + "]}]}"));
        EXPECT_TRUE(first.ok) << first.message;
    }
    ~DrumsRig() { setAutoApply(rig.props, false); }
    void send(const juce::String& words, const juce::String& answer) {
        rig.provider->answer = answer;
        rig.send(words);
    }
    void click(const juce::String& title) {
        auto* b = findButtonTitled(rig, title);
        ASSERT_NE(b, nullptr) << title;
        clickLikeAUser(*b);
    }
    PlaceRow& row() { return *lastRow(*rig.chat); }
    juce::String drums() { return musicOf(rig.doc, "Drums"); }
    PlanRig rig;
};

// The saved chat of `r`, opened in a chat of its own.
struct Reopened {
    explicit Reopened(DrumsRig& r)
        : chat(r.rig.service, r.rig.props) {
        chat.setLocalHistoryDirectoryForTesting(r.rig.historyDir);
        chat.setSize(400, 700);
        chat.simulateNewChatForTesting();
        const auto saved = synth::LocalHistoryStore::list(r.rig.historyDir);
        EXPECT_EQ(saved.size(), 1u);
        if (!saved.empty())
            chat.simulateRestoreConversationForTesting(saved[0].id, false);
        synth::test::waitUntil([this] { return chat.getMessageCountForTesting() >= 2; });
    }
    synth::AIChatComponent chat;
};

juce::String savedAnswer(DrumsRig& r) {
    const auto saved = synth::LocalHistoryStore::list(r.rig.historyDir);
    synth::LocalConversation c;
    if (saved.empty() || !synth::LocalHistoryStore::get(r.rig.historyDir, saved[0].id, c) || c.messages.size() < 2)
        return {};
    return c.messages[1].content;
}

const juce::String kFour = "0:36 16:37 32:38 48:39";

} // namespace

TEST_F(AIChatComponentTest, ANewPartOverMusicAsksAndStartsOnANewTrack) {
    DrumsRig r;
    r.send("write a drum part", drumPlan(0, 16, 50));
    ASSERT_TRUE(asks(*r.rig.chat));
    EXPECT_EQ(r.row().lineText(), "A second track Drums 2 will be added");
    EXPECT_EQ(r.rig.provider->capabilityCalls, 1) << "a taken name is no refused plan: nothing is asked again";
    r.click("Apply edit plan");
    EXPECT_EQ(r.drums(), kFour);
    EXPECT_EQ(musicOf(r.rig.doc, "Drums 2"), "0:50");
    EXPECT_FALSE(asks(*r.rig.chat));
    EXPECT_TRUE(r.row().isShown()) << "the row rests as the line saying what was done";
    EXPECT_TRUE(r.row().lineText().contains("Drums 2")) << r.row().lineText();
}

TEST_F(AIChatComponentTest, ReplaceChangesOnlyTheCoveredBarsAndOneUndoRestoresThem) {
    DrumsRig r;
    r.send("write a drum part", drumPlan(16, 16, 50));
    const auto before = r.rig.chat->getLastPlanPreviewForTesting();
    const auto original = r.rig.chat->getLastPlanJsonForTesting();
    pickByKeys(r.row(), 1);
    EXPECT_NE(r.rig.chat->getLastPlanPreviewForTesting(), before) << "the card's rows describe the choice";
    EXPECT_EQ(r.rig.chat->getLastPlanJsonForTesting(), original) << "the model's plan is kept as it came";
    r.click("Apply edit plan");
    EXPECT_EQ(r.drums(), "0:36 16:50 32:38 48:39");
    EXPECT_EQ(musicOf(r.rig.doc, "Drums 2"), "no track");
    r.click("Undo edit plan");
    EXPECT_EQ(r.drums(), kFour);
    EXPECT_FALSE(r.row().isShown()) << "undone: there is nothing to say";
    r.click("Apply edit plan again");
    EXPECT_EQ(r.drums(), "0:36 16:50 32:38 48:39") << "Apply again goes the same way";
    EXPECT_TRUE(r.row().isShown());
    EXPECT_EQ(r.rig.provider->capabilityCalls, 1) << "no choice sends a request";
}

TEST_F(AIChatComponentTest, TheCardSaysBarsAndTheChatKeepsTheSentenceInBeats) {
    DrumsRig r;
    r.send("add drums in bars 5 to 8", drumPlan(16, 16, 60));
    const auto cards = allOf<juce::Component>(*r.rig.chat);
    const auto preview =
        std::find_if(cards.begin(), cards.end(), [](auto* c) { return c->getComponentID() == "planPreviewText"; });
    ASSERT_NE(preview, cards.end());
    EXPECT_TRUE((*preview)->getDescription().contains("(1 note) in bars 5-8 on")) << (*preview)->getDescription();
    EXPECT_FALSE((*preview)->getDescription().contains("at 16-32"));
    EXPECT_TRUE(r.rig.chat->getLastPlanPreviewForTesting().contains("(1 note) at 16-32 on"));
}

TEST_F(AIChatComponentTest, MergePlaysTogetherAndGoingBackAndForthNeverStacksVariants) {
    DrumsRig r;
    r.send("write a drum part", drumPlan(16, 16, 50));
    pickByKeys(r.row(), 2);
    pickByKeys(r.row(), -2);
    EXPECT_EQ(r.row().lineText(), "A second track Drums 2 will be added");
    pickByKeys(r.row(), 2);
    EXPECT_EQ(r.row().lineText(), "New notes play together with yours on Drums, with your sound");
    r.click("Apply edit plan");
    EXPECT_EQ(r.drums(), "0:36 16:37 16:50 32:38 48:39");
    EXPECT_EQ(musicOf(r.rig.doc, "Drums 2"), "no track");
}

TEST_F(AIChatComponentTest, TheRequestsWordsPickTheStartingChoice) {
    DrumsRig r;
    r.send("replace my drums", drumPlan(0, 16, 50));
    EXPECT_EQ(r.row().lineText(), "Clears bars 1-4 on Drums, then puts the new part there");
    r.send("layer something on top of my drums", drumPlan(0, 16, 50));
    EXPECT_EQ(r.row().lineText(), "New notes play together with yours on Drums, with your sound");
}

TEST_F(AIChatComponentTest, AnInstrumentYouDoNotHaveAsksNothing) {
    DrumsRig r;
    r.send("add a bass line", R"({"timelineOps":[{"op":"addInstrumentTrack","name":"Bass","instrument":"Oscillator"},)"
                              R"({"op":"placeClips","track":"Bass","clips":[{"startBeat":0,"lengthBeats":16,"notes":[)"
                              R"({"startBeat":0,"lengthBeats":1,"pitch":40,"velocity":100}]}]}]})");
    ASSERT_NE(findButtonTitled(r.rig, "Apply edit plan"), nullptr);
    EXPECT_FALSE(r.row().isShown());
}

TEST_F(AIChatComponentTest, TheChoiceIsWorkedOutAgainAtApply) {
    DrumsRig r;
    r.send("write a drum part", drumPlan(0, 16, 50));
    for (const auto& t : r.rig.doc.getTracks())
        if (t.name == "Drums") {
            r.rig.doc.setTrackName(t.id, "Drums 2"); // the name the card promised is taken by now
            break;
        }
    r.click("Apply edit plan");
    EXPECT_EQ(musicOf(r.rig.doc, "Drums 2"), kFour);
    EXPECT_EQ(r.rig.doc.getTracks().size(), 2u);
}

TEST_F(AIChatComponentTest, AReopenedChatKeepsTheChoiceWaitingAndApplied) {
    for (const bool applied : {false, true}) {
        DrumsRig r;
        r.send("write a drum part", drumPlan(16, 16, 50));
        const auto started = savedAnswer(r);
        pickByKeys(r.row(), 2);
        if (applied)
            r.click("Apply edit plan");
        else
            EXPECT_TRUE(synth::test::waitUntil([&] { return savedAnswer(r) != started; })) << "saved once keys rest";
        Reopened opened(r);
        auto& reopened = opened.chat;
        ASSERT_GE(reopened.getMessageCountForTesting(), 2u);
        EXPECT_FALSE(reopened.getMessageTextForTesting(1).contains("place:"));
        auto* row = lastRow(reopened);
        ASSERT_NE(row, nullptr);
        EXPECT_TRUE(row->isShown());
        EXPECT_EQ(row->getWantsKeyboardFocus(), !applied);
        EXPECT_TRUE(row->lineText().contains(applied ? "Merged into Drums" : "together with yours on Drums"))
            << row->lineText();
    }
}

TEST_F(AIChatComponentTest, TheExportSaysWhichWayThePlanWent) {
    DrumsRig r;
    r.send("write a drum part", drumPlan(16, 16, 50));
    pickByKeys(r.row(), 2);
    r.click("Apply edit plan");
    const auto text = juce::JSON::toString(r.rig.chat->buildChatExportForTesting());
    EXPECT_TRUE(text.contains("Merged into Drums")) << text;
    EXPECT_FALSE(text.contains("<!-- place:"));
}

TEST_F(AIChatComponentTest, WithTheSettingOnAPlanWithNothingInItsWayAppliesItself) {
    DrumsRig r;
    setAutoApply(r.rig.props, true);
    r.send("write a pad", drumPlan(0, 16, 50, true, "Pad"));
    EXPECT_EQ(musicOf(r.rig.doc, "Pad"), "0:50");
    ASSERT_NE(findButtonTitled(r.rig, "Undo edit plan"), nullptr) << "the card offers Undo";
    r.click("Undo edit plan");
    EXPECT_EQ(musicOf(r.rig.doc, "Pad"), "no track");
    EXPECT_EQ(r.drums(), kFour);
}

TEST_F(AIChatComponentTest, WithTheSettingOffNothingAppliesItself) {
    DrumsRig r;
    r.send("write a pad", drumPlan(0, 16, 50, true, "Pad"));
    EXPECT_EQ(musicOf(r.rig.doc, "Pad"), "no track");
}

TEST_F(AIChatComponentTest, WithTheSettingOnAClashStillWaits) {
    DrumsRig r;
    setAutoApply(r.rig.props, true);
    r.send("write a drum part", drumPlan(0, 16, 50));
    EXPECT_TRUE(asks(*r.rig.chat));
    EXPECT_EQ(r.rig.doc.getTracks().size(), 1u);
    EXPECT_NE(findButtonTitled(r.rig, "Apply edit plan"), nullptr);
}

TEST_F(AIChatComponentTest, WithTheSettingOnARefusedPlanChangesNothing) {
    DrumsRig r;
    setAutoApply(r.rig.props, true);
    const auto batches = r.rig.host.batches;
    r.send("write on the strings", drumPlan(0, 16, 50, false, "Strings"));
    EXPECT_EQ(r.rig.host.batches, batches);
    EXPECT_EQ(r.rig.doc.getTracks().size(), 1u);
}

TEST_F(AIChatComponentTest, WithTheSettingOnAReopenedChatChangesNothing) {
    DrumsRig r;
    r.send("write a pad", drumPlan(0, 16, 50, true, "Pad"));
    setAutoApply(r.rig.props, true);
    const auto batches = r.rig.host.batches;
    Reopened opened(r);
    synth::test::flushMessageQueue();
    ASSERT_GE(opened.chat.getMessageCountForTesting(), 2u);
    EXPECT_EQ(r.rig.host.batches, batches);
}

TEST_F(AIChatComponentTest, WithTheSettingOnAnAgentsPlanIsAppliedOnce) {
    DrumsRig r;
    setAutoApply(r.rig.props, true);
    r.rig.provider->answer = drumPlan(0, 16, 50, true, "Pad");
    const auto batches = r.rig.host.batches;
    juce::String refusal;
    const int job = r.rig.chat->agentAskTarget().startAgentAsk("write a pad", refusal);
    ASSERT_GT(job, 0) << refusal;
    using State = synth::mcp::AgentAskResult::State;
    synth::test::waitUntil([&] { return r.rig.chat->agentAskTarget().agentAskResult(job)->state != State::working; });
    EXPECT_EQ(r.rig.chat->agentAskTarget().agentAskResult(job)->state, State::done);
    EXPECT_EQ(r.rig.host.batches, batches + 1);
    EXPECT_EQ(musicOf(r.rig.doc, "Pad"), "0:50");
}

TEST_F(AIChatComponentTest, AnAgentsClashingPlanGoesOnASecondTrackWithoutWaiting) {
    DrumsRig r;
    r.rig.provider->answer = drumPlan(0, 16, 50);
    juce::String refusal;
    const int job = r.rig.chat->agentAskTarget().startAgentAsk("write a drum part", refusal);
    ASSERT_GT(job, 0) << refusal;
    using State = synth::mcp::AgentAskResult::State;
    synth::test::waitUntil([&] { return r.rig.chat->agentAskTarget().agentAskResult(job)->state != State::working; });
    EXPECT_EQ(r.drums(), kFour);
    EXPECT_EQ(musicOf(r.rig.doc, "Drums 2"), "0:50");
}

// -- songs --------------------------------------------------------------------------------------------------------

namespace {

struct SongOverDrums {
    SongOverDrums() {
        setAutoApply(rig.props, true); // a song waits for Build whatever the setting says
        const auto first = rig.service.applyProjectEdit(juce::JSON::parse(drumPlan(0, 64, 36, true, "Kit")));
        EXPECT_TRUE(first.ok) << first.message;
    }
    ~SongOverDrums() { setAutoApply(rig.props, false); }
    void planSong() { rig.send("write me a full song, dark drum and bass"); }
    PlaceRow& row() { return rig.planCard()->placeRowForTesting(); }
    void build() {
        rig.planCard()->pressBuildForTesting();
        synth::test::waitUntil([&] { return rig.provider->onLine != nullptr; });
        rig.provider->line(R"({"type":"steps","steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}]})");
        rig.provider->line(R"({"type":"step","id":"track:Kit","status":"done"})");
        rig.provider->line(R"({"type":"done","envelope":)" + drumPlan(0, 192, 50, true, "Kit") +
                           R"(,"notes":[],"summary":{"tracks":1,"sections":2,"bars":48,"seconds":66}})");
        rig.provider->end();
        synth::test::waitUntil([this] { return rig.buildCard() != nullptr; });
        synth::test::flushMessageQueue();
    }
    song_chat_rig::SongRig rig;
};

} // namespace

TEST_F(AIChatComponentTest, ASongOverMusicAsksAndTheChoiceSurvivesANewLength) {
    SongOverDrums s;
    s.planSong();
    ASSERT_NE(s.rig.planCard(), nullptr);
    ASSERT_TRUE(s.row().isShown());
    EXPECT_EQ(musicOf(s.rig.doc, "Kit"), "0:36") << "a plan never builds itself";
    pickByKeys(s.row(), 1);
    synth::test::flushMessageQueue();
    EXPECT_EQ(s.row().lineText(), "Clears bars 1-48 on your MIDI tracks, then puts the song there");
    s.rig.provider->planAnswers = {song_chat_rig::kRePlanData};
    s.rig.planCard()->chooseForTesting(2, s.rig.chat->getLastSongSessionForTesting()->detailIndex);
    synth::test::waitUntil([&] { return s.rig.provider->planBodies.size() >= 2; });
    synth::test::flushMessageQueue();
    ASSERT_NE(s.rig.planCard(), nullptr);
    EXPECT_EQ(s.rig.chat->getLastSongSessionForTesting()->place->choice, Choice::replace);
    EXPECT_EQ(s.row().lineText(), "Clears bars 1-80 on your MIDI tracks, then puts the song there");
}

TEST_F(AIChatComponentTest, TheSongsChoiceIsAppliedWhenTheBuildLands) {
    const std::pair<int, const char*> cases[] = {{0, "0:36"}, {2, "0:36 0:50"}};
    for (const auto& [rights, kit] : cases) {
        SongOverDrums s;
        s.planSong();
        ASSERT_NE(s.rig.planCard(), nullptr);
        pickByKeys(s.row(), rights);
        synth::test::flushMessageQueue();
        s.build();
        EXPECT_EQ(musicOf(s.rig.doc, "Kit"), kit) << rights;
        EXPECT_EQ(musicOf(s.rig.doc, "Kit 2"), rights == 0 ? "0:50" : "no track") << rights;
    }
}

// Two quick presses are two steps: a pick that waited for the next turn left the second press on Replace.
TEST_F(AIChatComponentTest, TwoQuickArrowPressesOnTheSongCardReachMerge) {
    SongOverDrums s;
    s.planSong();
    ASSERT_NE(s.rig.planCard(), nullptr);
    pickByKeys(s.row(), 2);
    EXPECT_EQ(s.rig.chat->getLastSongSessionForTesting()->place->choice, Choice::merge);
    EXPECT_EQ(s.row().lineText(), "New notes play together with yours on Kit, with your sound");
}

TEST_F(AIChatComponentTest, ReplacingClearsTheSongsBarsBeforeItLands) {
    SongOverDrums s;
    s.planSong();
    pickByKeys(s.row(), 1);
    synth::test::flushMessageQueue();
    s.build();
    int clipsAtStart = 0;
    for (const auto& t : s.rig.doc.getTracks())
        for (const auto& c : t.clips) {
            clipsAtStart += c.startBeat < 192.0 ? 1 : 0;
            EXPECT_EQ(c.notes.front().pitch, 50) << "only the song's notes are left in its bars";
        }
    EXPECT_EQ(clipsAtStart, 1);
}

TEST_F(AIChatComponentTest, ASongIntoAnEmptyProjectAsksNothing) {
    song_chat_rig::SongRig rig;
    rig.send("write me a full song, dark drum and bass");
    ASSERT_NE(rig.planCard(), nullptr);
    EXPECT_FALSE(rig.planCard()->placeRowForTesting().isShown());
}
