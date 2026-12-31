// The song path through the chat: a song request becomes a plan card with nothing built, Length and Detail re-plan,
// Build streams the steps card and applies the envelope, Cancel gives the build up, and a service without the routes
// falls back to the single project request without a word about it.
#include "../../../SoundPacks/SoundPackTestKit.h"
#include "../../../TestWait.h"
#include "../../Settings/AccountTestFixture.h"
#include "AIChatComponentSignInRig.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/BuildStepsCard.h"
#include "UI/Assistant/AIChatComponent/SongPlanCard.h"
#include "UI/Layout/FocusStepWithin.h"

#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/FollowUpRow.h"
#include "UI/Assistant/AIChatComponent/SongFollowUps.h"
#include "UI/Settings/PreferencesSettingsTab/PreferencesSettingsTab.h"
#include "UserSettings.h"

using namespace song_chat_rig;

TEST(SongRouting, WholeSongRequestsAreSongsAndEditsAreNot) {
    const juce::StringArray modules{"Filter", "Reverb", "Delay"};
    using synth::AIChatComponent;
    for (const char* text :
         {"dark drum and bass", "make a song about rain", "write me a lofi tune", "acid techno",
          "create an instrumental from scratch", "give me a 174 bpm dnb track", "make me a chill track",
          "write a 2 minute house tune with drums, bass and chords", "compose a lofi banger", "schreib mir ein Lied",
          "make a 3-minute disco jam", "I want a slow experimental track", "a dark cinematic piece",
          "slow experimental track",
          // Near misses: a request worded like a question is still a request.
          "could you make a song about rain?", "why don't you write me a lofi tune?", "how about a dark techno tune?",
          "what about a lofi song", "what if it was a techno song", "is it possible to write a song about rain?",
          "what key is this song in? write me a new song in that key"})
        EXPECT_TRUE(AIChatComponent::shouldPlanSong(juce::String::fromUTF8(text), modules)) << text;
    EXPECT_TRUE(AIChatComponent::shouldPlanSong(juce::String::fromUTF8("genera una canci\xC3\xB3n triste"), modules));
    for (const char* text :
         {"add a filter to the lead", "make the bass darker", "add a bass line to the song", "change the reverb decay",
          "remove the delay", "what does the filter cutoff do", "hello",
          "add a house kick between the snare and the hat", "add a track", "new track with a bass",
          "make a bassline in A minor", "add a slow track", "make the dark track louder",
          "change this to F dominant Phrygian", "replace the drop with something calmer", "replace the chorus",
          "replace the intro pads", "redo the second verse with a softer lead",
          // Questions: the words "song" and "drum and bass" name what is asked about, not a thing to make.
          "tell me about the fx in our song", "tell me about my effects", "what key is this song in?",
          "why does the drop sound thin?", "how does the sidechain work here", "explain what this patch does",
          "what is drum and bass?", "is this song too long?", "can you explain what this track does",
          "hey synthy, which chords are in the song?",
          "create a complex melody with the osc's i added, you can edit them and add fx on them"})
        EXPECT_FALSE(AIChatComponent::shouldPlanSong(text, modules)) << text;
}

TEST_F(AIChatComponentTest, ASongRequestShowsAPlanCardAndBuildsNothing) {
    SongRig rig;
    rig.send("dark drum and bass");
    EXPECT_EQ(rig.provider->routes, std::vector<juce::String>{"/v1/song/plan"});
    EXPECT_TRUE(rig.provider->capabilityCalls.empty());
    auto* card = rig.planCard();
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->buildButtonText(), juce::String::fromUTF8("Build song \xC2\xB7 5 uses"));
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 0) << "planning changes nothing";
}

TEST_F(AIChatComponentTest, ChangingLengthReplansWithThePreviousPlanAndUpdatesThePrice) {
    SongRig rig;
    rig.provider->planAnswers = {kPlanData, kRePlanData};
    rig.send("dark drum and bass");
    rig.planCard()->chooseForTesting(2, rig.chat->getLastSongSessionForTesting()->detailIndex);
    synth::test::waitUntil([&] { return (rig.provider->planBodies.size()) == (2u); });

    ASSERT_EQ(rig.provider->planBodies.size(), 2u);
    EXPECT_TRUE(rig.provider->planBodies[1]["previousPlan"].isObject());
    EXPECT_EQ(rig.provider->planBodies[1]["length"].toString(), juce::String("long"));
    ASSERT_NE(rig.planCard(), nullptr);
    EXPECT_EQ(rig.planCard()->buildButtonText(), juce::String::fromUTF8("Build song \xC2\xB7 8 uses"));
    EXPECT_EQ(rig.chat->getLastSongSessionForTesting()->lengthIndex, 2) << "a re-plan keeps what the user picked";
    EXPECT_EQ(rig.provider->routes.size(), 2u) << "re-planning is free and builds nothing";
}

TEST_F(AIChatComponentTest, AReplanThatGetsNoAnswerSaysSoRatherThanBlamingTheConnection) {
    SongRig rig;
    rig.send("dark drum and bass");
    rig.provider->failure = {synth::AIProvider::AIErrorKind::Timeout, "Error: Request timed out."};
    rig.planCard()->chooseForTesting(2, rig.chat->getLastSongSessionForTesting()->detailIndex);
    synth::test::waitUntil([&] { return rig.chat->getLastSongSessionForTesting()->noticeIsError; });
    EXPECT_EQ(rig.chat->getLastSongSessionForTesting()->notice,
              juce::String("No answer, so the plan is unchanged. Try again."));
}

TEST_F(AIChatComponentTest, BuildStreamsTheStepsCardThenAppliesTheEnvelopeAsTheSong) {
    SongRig rig;
    rig.send("dark drum and bass");
    rig.planCard()->pressBuildForTesting();
    synth::test::waitUntil([&] { return (rig.provider->routes.back()) == (juce::String("/v1/song/build")); });

    EXPECT_EQ(rig.provider->routes.back(), juce::String("/v1/song/build"));
    EXPECT_EQ(rig.provider->buildBody["token"].toString(), juce::String("tok"));
    auto* steps = rig.buildCard();
    ASSERT_NE(steps, nullptr) << "Build swaps the plan card for the live steps card";

    rig.provider->line(
        R"({"type":"steps","steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"},{"id":"sections","kind":"sections","label":"Laying out"}]})");
    rig.provider->line(R"({"type":"step","id":"track:Kit","status":"running"})");
    synth::test::waitUntil([&] {
        return rig.buildCard() != nullptr && rig.buildCard()->nowText() == "Kit sound" &&
               rig.buildCard()->progressText() == "step 1 of 2";
    });
    steps = rig.buildCard();
    ASSERT_NE(steps, nullptr);
    EXPECT_EQ(steps->nowText(), juce::String("Kit sound"));
    EXPECT_EQ(steps->progressText(), juce::String("step 1 of 2"));
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 0) << "nothing lands before the final line";

    rig.provider->line(R"({"type":"step","id":"track:Kit","status":"done","ms":900})");
    rig.provider->line(R"({"type":"step","id":"sections","status":"done"})");
    rig.provider->line(juce::String(R"({"type":"done","envelope":)") + kEnvelope +
                       R"(,"notes":[],"summary":{"tracks":1,"sections":2,"bars":48,"seconds":66}})");
    rig.provider->end();
    synth::test::waitUntil([&] { return (rig.engine.getGraph().getNumNodes()) == (2); });

    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 2) << "the envelope was applied";
    EXPECT_EQ(rig.chat->getLastSongSessionForTesting()->phase, synth::SongSession::Phase::built);
    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Your song is ready"));
    EXPECT_FALSE(rig.chat->hasEditPlanCardForTesting(rig.chat->getMessageCountForTesting() - 1))
        << "the steps card is the only card of a song message";
    EXPECT_TRUE(rig.buildCard()->detailsButtonShownForTesting());
    EXPECT_TRUE(rig.chat->getMessageTextForTesting(rig.chat->getMessageCountForTesting() - 1).startsWith("Built \""))
        << "the bubble text moved on from the plan line to the built line";
    EXPECT_NE(rig.chat->getLastSongSessionForTesting()->detailsText, juce::String());
    EXPECT_TRUE(rig.chat->getLastSongSessionForTesting()->detailsText.startsWith("Your request: "))
        << "the built song's details open with the words it was asked with";
}

// Two presses before the card is redrawn are one paid request.
TEST_F(AIChatComponentTest, PressingBuildTwiceSendsOneBuildRequest) {
    SongRig rig;
    rig.send("dark drum and bass");
    auto* card = rig.planCard();
    card->pressBuildForTesting();
    card->pressBuildForTesting();
    // Both presses are queued on the message loop, and it runs in order: once this has run, so have they.
    bool both = false;
    juce::MessageManager::callAsync([&both] { both = true; });
    synth::test::waitUntil([&] { return both; });

    EXPECT_EQ(std::count(rig.provider->routes.begin(), rig.provider->routes.end(), juce::String("/v1/song/build")), 1);
}

TEST_F(AIChatComponentTest, AnErrorLineEndsTheBuildInTheCardNotInABubble) {
    SongRig rig;
    rig.send("dark drum and bass");
    rig.planCard()->pressBuildForTesting();
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    const auto messagesBefore = rig.chat->getMessageCountForTesting();
    rig.provider->line(R"({"type":"error","message":"The build failed","refunded":true})");
    rig.provider->end();
    synth::test::waitUntil([&] {
        return rig.buildCard() != nullptr && rig.buildCard()->headerText() == "Build stopped" &&
               rig.buildCard()->nowText() == "The build failed";
    });
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), messagesBefore);
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Build stopped"));
    EXPECT_EQ(rig.buildCard()->nowText(), juce::String("The build failed"));
}

namespace {
juce::String lastTurnKind(SongRig& rig) {
    const auto turns = rig.chat->buildChatExportForTesting()["turns"];
    return turns[turns.size() - 1]["kind"].toString();
}
} // namespace

// Regression test for FRO2062: a song asked of a service without the song routes was recorded as an edit or patch.
TEST_F(AIChatComponentTest, ASongRequestStaysASongWhenTheServiceHasNoSongRoutes) {
    SongRig hosted404;
    hosted404.provider->planStatus = 404;
    hosted404.send("dark drum and bass");
    EXPECT_EQ(lastTurnKind(hosted404), "song");

    SongRig local;
    local.provider->hosted = false;
    local.send("write a 2 minute house tune with drums, bass and chords");
    EXPECT_EQ(lastTurnKind(local), "song");
    EXPECT_TRUE(local.provider->routes.empty());
    bool noted = false;
    for (size_t i = 0; i < local.chat->getMessageCountForTesting(); ++i)
        noted = noted || local.chat->getMessageTextForTesting(i).startsWith("Song steps aren't available");
    EXPECT_TRUE(noted);
}

TEST(SongRouting, APlanThatBuildsTwoTracksIsSongShaped) {
    using synth::AIChatComponent;
    const auto plan = [](const char* json) { return juce::JSON::parse(json); };
    EXPECT_TRUE(AIChatComponent::isSongShapedPlan(
        plan(R"({"timelineOps":[{"op":"addInstrumentTrack"},{"op":"addInstrumentTrack"},{"op":"placeClips"}]})")));
    EXPECT_FALSE(AIChatComponent::isSongShapedPlan(plan(R"({"timelineOps":[{"op":"addInstrumentTrack"}]})")));
    EXPECT_FALSE(AIChatComponent::isSongShapedPlan(plan(R"({"nodes":[]})")));
}

TEST_F(AIChatComponentTest, AServiceWithoutTheSongRoutesFallsBackToProjectGenerateWithOneNoteSayingWhy) {
    SongRig rig;
    rig.provider->planStatus = 404;
    rig.send("dark drum and bass");
    EXPECT_EQ(rig.provider->capabilityCalls, std::vector<juce::String>{"project.generate"});
    EXPECT_EQ(rig.planCard(), nullptr);
    bool noted = false;
    for (size_t i = 0; i < rig.chat->getMessageCountForTesting(); ++i)
        noted = noted || rig.chat->getMessageTextForTesting(i) ==
                             "Song steps aren't available on this server, so I'm building it in one go.";
    EXPECT_TRUE(noted);
    EXPECT_FALSE(rig.service.canPlanSongs());
    for (const auto& line : juce::StringArray::fromLines(rig.chat->getLastPlanPreviewForTesting()))
        EXPECT_FALSE(line.contains("Error")) << line;

    rig.send("another song please");
    EXPECT_EQ(rig.provider->routes.size(), 1u) << "no second plan request once the service said 404";
    EXPECT_EQ(rig.provider->capabilityCalls.size(), 2u);
}

TEST_F(AIChatComponentTest, AnEditStaysOnProjectGenerateEvenWithTheSongRoutesAvailable) {
    SongRig rig;
    rig.send("add a filter to the lead");
    EXPECT_TRUE(rig.provider->routes.empty());
    EXPECT_EQ(rig.provider->capabilityCalls, std::vector<juce::String>{"project.generate"});
}

TEST_F(AIChatComponentTest, ATypedChangeWhileAPlanWaitsPlansAgainFromThatPlan) {
    SongRig rig;
    rig.provider->planAnswers = {kPlanData, kRePlanData};
    rig.send("dark drum and bass");
    rig.send("no lead, add a piano");
    ASSERT_EQ(rig.provider->planBodies.size(), 2u);
    EXPECT_TRUE(rig.provider->planBodies[1]["previousPlan"].isObject());
    EXPECT_EQ(rig.provider->planBodies[1]["userPrompt"].toString(), juce::String("no lead, add a piano"));
    EXPECT_TRUE(rig.provider->capabilityCalls.empty());
}

// A finished song is named once, on its card: the Built "<name>". line stays in the history but is not drawn, at any
// panel width.
TEST_F(AIChatComponentTest, ABuiltSongIsNamedOnItsCardAloneAtEveryPanelWidth) {
    SongRig rig;
    rig.provider->planAnswers.push_back(
        juce::String(kPlanData).replace("Dark drum and bass", "Neon Night Drive in C Minor"));
    rig.send("dark drum and bass");
    rig.planCard()->pressBuildForTesting();
    synth::test::waitUntil([&] { return (rig.provider->routes.back()) == (juce::String("/v1/song/build")); });
    rig.provider->line(juce::String(R"({"type":"done","envelope":)") + kEnvelope +
                       R"(,"notes":[],"summary":{"tracks":1,"sections":2,"bars":48,"seconds":66}})");
    rig.provider->end();
    synth::test::waitUntil(
        [&] { return rig.chat->getLastSongSessionForTesting()->phase == synth::SongSession::Phase::built; });

    const auto expected = juce::String("Built \"Neon Night Drive in C Minor\".");
    synth::test::waitUntil([&] {
        return findDescendantWithText<synth::SelectableChatText>(findMessageList(*rig.chat), expected) != nullptr;
    });
    ASSERT_EQ(rig.chat->getMessageTextForTesting(rig.chat->getMessageCountForTesting() - 1), expected);
    // A finished song's bubble is the card alone: the closing line is kept in the history but not drawn.
    for (int width = 200; width <= 420; width += 3) {
        rig.chat->setSize(width, 700); // lays the list out synchronously
        auto* view = findDescendantWithText<synth::SelectableChatText>(findMessageList(*rig.chat), expected);
        ASSERT_NE(view, nullptr);
        EXPECT_FALSE(view->isVisible() && view->getParentComponent()->isVisible())
            << "panel width " << width << ": no second line naming the song";
    }
}

// Regression test for FRO1051: a Length/Detail click read every installed pack's pack.json once per question the card
// asked (about a dozen scans), freezing the app for tens of milliseconds on a long chat with many packs.
TEST_F(AIChatComponentTest, AChoiceClickScansTheInstalledPacksOnce) {
    using namespace sound_pack_test;
    juce::SharedResourcePointer<synth::soundpacks::SoundPackInstaller> installer;
    TempDir dir;
    synth::sampler::SoundPackLibrary::setRootsForTests(std::vector<juce::File>{dir.path()});
    installer->setInstallRootForTesting(dir.path());
    for (int p = 0; p < 3; ++p) {
        juce::String instruments;
        for (int i = 0; i < 20; ++i)
            instruments << (i ? "," : "") << R"({"id":"i)" << i << R"(","name":"Instrument )" << i
                        << R"(","sfz":"a/b.sfz","category":"Keys"})";
        const auto pack = dir.path().getChildFile("pack" + juce::String(p));
        pack.createDirectory();
        pack.getChildFile("pack.json")
            .replaceWithText(R"({"id":"pack)" + juce::String(p) + R"(","name":"P","version":"1","instruments":[)" +
                             instruments + "]}");
    }
    SongRig rig;
    const juce::String longText = juce::String::repeatedString("lorem ipsum dolor sit amet ", 40);
    for (int i = 0; i < 4; ++i)
        rig.send(longText);
    rig.provider->planAnswers = {
        juce::String(kPlanData).replace("\"sound\":\"x\"", "\"sound\":\"x\",\"coreSound\":\"core/upright-piano\"")};
    rig.send("dark drum and bass");
    auto* card = rig.planCard();
    ASSERT_NE(card, nullptr);
    rig.provider->holdPlans = true;

    const int before = installer->scanCountForTesting();
    card->chooseForTesting(2, rig.chat->getLastSongSessionForTesting()->detailIndex);
    synth::test::waitUntil([&] { return static_cast<bool>(rig.provider->heldPlan); });
    // The stall was the number of folder scans per click, so that count is the guard; a wall-clock bound failed on the
    // slow instrumented Linux runner (1.7 s for a 0.1 s click on a Mac).
    EXPECT_LE(installer->scanCountForTesting() - before, 2) << "one scan per refresh, not one per question";
    synth::sampler::SoundPackLibrary::setRootsForTests(std::nullopt);
}

TEST_F(AIChatComponentTest, TheTestModeSeamShowsABuildCardWithThirtySteps) {
    SongRig rig;
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kPlanData, "building", 30, 12));
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    auto session = rig.chat->getLastSongSessionForTesting();
    ASSERT_NE(session, nullptr);
    EXPECT_EQ(session->model.total(), 30);
    EXPECT_EQ(session->model.finishedCount(), 12);
    EXPECT_NE(rig.buildCard(), nullptr);
    EXPECT_TRUE(rig.provider->routes.empty()) << "the seam never reaches the network";
}

TEST_F(AIChatComponentTest, TheTestModeSeamShowsAPlanCardAndABuiltCard) {
    SongRig rig;
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kPlanData, "plan", 30, 0));
    synth::test::waitUntil([&] { return rig.planCard() != nullptr; });
    EXPECT_NE(rig.planCard(), nullptr);
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kPlanData, "built", 30, 0));
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    EXPECT_NE(rig.buildCard(), nullptr);
    EXPECT_TRUE(rig.chat->getLastSongSessionForTesting()->model.isDone());
    EXPECT_FALSE(rig.chat->showSongCardForTesting("not json", "plan", 30, 0));
}

namespace {
// A signed-out account service with a stored token that a silent sign-in can use.
std::unique_ptr<synth::AccountService> signedOutService(account_test::FakeAccountServer& server) {
    auto store = std::make_unique<synth::InMemoryTokenStore>();
    return std::make_unique<synth::AccountService>("http://mock-host:8787", server.performer(), std::move(store));
}
} // namespace

// Regression test for FRO2504: a signed-out song request called the backend and showed a raw auth error.
TEST_F(AIChatComponentTest, ASignedOutSongRequestAsksToSignInWithoutCallingTheBackend) {
    account_test::FakeAccountServer server;
    auto account = signedOutService(server);
    SongRig rig;
    rig.chat->setAccountService(account.get());
    rig.send("make me a dark drum and bass song");
    EXPECT_TRUE(rig.provider->routes.empty()) << "no backend call while signed out";
    EXPECT_TRUE(rig.chat->getMessageTextForTesting(rig.chat->getMessageCountForTesting() - 1).startsWith("Sign in"));
    EXPECT_EQ(rig.planCard(), nullptr);
}

TEST_F(AIChatComponentTest, SigningInLetsTheSameSongRequestGoOn) {
    account_test::FakeAccountServer server;
    auto account = signedOutService(server);
    SongRig rig;
    rig.chat->setAccountService(account.get());
    rig.send("make me a dark drum and bass song");
    ASSERT_TRUE(rig.provider->routes.empty());

    auto store = std::make_unique<synth::InMemoryTokenStore>();
    store->save("stored-refresh-token");
    auto signedIn =
        std::make_unique<synth::AccountService>("http://mock-host:8787", server.performer(), std::move(store));
    rig.chat->setAccountService(signedIn.get());
    signedIn->attemptSilentSignIn();
    synth::test::waitUntil([&] { return rig.planCard() != nullptr; });
    EXPECT_NE(rig.planCard(), nullptr) << "the card proceeds after sign-in";
    EXPECT_FALSE(rig.provider->routes.empty());
    rig.chat->setAccountService(nullptr);
}

// ---- The follow-up suggestions under the latest reply (docs/ai/chat-component.md, Follow-ups): which replies carry a
// row, a press sending its text, hiding it for one chat or for good, its keys, and its place under the reply.

namespace {

using song_chat_rig::kPlanData;
using song_chat_rig::SongRig;
using synth::FollowUpRow;

const char* const kReply =
    R"({"mode":"merge","nodes":[],"connections":[],"suggestions":["Brighten the lead","Add a second voice"]})";
const char* const kPlainReply = R"({"mode":"merge","nodes":[],"connections":[]})";

// A rig with a settings file of its own: hiding for good writes the preference.
struct FollowUpRig {
    FollowUpRig()
        : rig("FollowUpTest-" + juce::Uuid().toString()) {
        rig.provider->capabilityContent = kReply;
    }
    ~FollowUpRig() {
        const auto file = rig.props.getUserSettings()->getFile();
        rig.chat.reset();
        rig.props.closeFiles();
        file.deleteFile();
    }
    FollowUpRow& row() { return rig.chat->followUpRowForTesting(); }
    void send(const juce::String& text) { rig.send(text); }
    juce::String message(size_t fromEnd) {
        return rig.chat->getMessageTextForTesting(rig.chat->getMessageCountForTesting() - 1 - fromEnd);
    }
    SongRig rig;
};

} // namespace

TEST(FollowUpSuggestions, AReplysListIsCleanedAndNeverStaysInThePlan) {
    auto envelope = juce::JSON::parse(
        R"({"nodes":[],"suggestions":["  Brighten the lead ","brighten the lead","Write me a new song",
           "This one is far too long to fit on a chip, by quite a way","",7,"Why this filter?","Add a pad","Fourth"]})");
    const auto kept = synth::AIChatComponent::takeFollowUps(envelope);
    ASSERT_EQ(kept.size(), 3u);
    EXPECT_EQ(kept[0], juce::String("Brighten the lead"));
    EXPECT_EQ(kept[1], juce::String("Why this filter?"));
    EXPECT_EQ(kept[2], juce::String("Add a pad"));
    EXPECT_FALSE(envelope.hasProperty("suggestions"));
}

TEST_F(AIChatComponentTest, AReplyWithSuggestionsShowsARowSixteenPixelsUnderItAndOneWithoutShowsNone) {
    FollowUpRig f;
    f.rig.provider->capabilityContent = kPlainReply;
    f.send("add a filter");
    EXPECT_FALSE(f.row().isShownRow()) << "never made up for a reply that carries none";

    f.rig.provider->capabilityContent = kReply;
    f.send("add a reverb");
    ASSERT_TRUE(f.row().isShownRow());
    EXPECT_EQ(f.row().anchor(), (int)f.rig.chat->getMessageCountForTesting() - 1);
    ASSERT_EQ(f.row().chipCount(), 2);
    EXPECT_EQ(f.row().chip(0).getButtonText(), juce::String("Brighten the lead"));
    auto* list = f.row().getParentComponent();
    const auto* bubble = list->getChildComponent(f.row().anchor());
    EXPECT_EQ(f.row().getY() - (bubble->getBottom() - 2), FollowUpRow::kGapAboveReply);
    EXPECT_FALSE(f.rig.chat->getLastPlanJsonForTesting().contains("suggestions"));
    for (int i = 0; i < f.row().chipCount(); ++i) {
        EXPECT_TRUE(f.row().chip(i).getTitle().isNotEmpty());
        EXPECT_TRUE(f.row().chip(i).getTooltip().isNotEmpty());
        EXPECT_TRUE(f.row().chip(i).getWantsKeyboardFocus());
    }
    EXPECT_TRUE(f.row().hideButton().getTooltip().isNotEmpty());
}

TEST_F(AIChatComponentTest, PressingAChipSendsItsTextAsTheUsersMessage) {
    FollowUpRig f;
    f.send("add a filter");
    ASSERT_TRUE(f.row().isShownRow());
    const auto before = f.rig.chat->getMessageCountForTesting();
    const auto calls = f.rig.provider->capabilityCalls.size();
    f.row().chip(1).onClick();
    // The send and its reply arrive over more than one message-queue hop; one flush can run before
    // the reply on a slow runner, so wait for the state itself.
    synth::test::waitUntil([&] { return f.rig.chat->getMessageCountForTesting() >= before + 2; });
    EXPECT_EQ(f.rig.chat->getMessageCountForTesting(), before + 2) << "the user's message and the reply";
    EXPECT_EQ(f.message(1), juce::String("Add a second voice"));
    EXPECT_EQ(f.rig.provider->capabilityCalls.size(), calls + 1);
    EXPECT_TRUE(f.row().isShownRow()) << "the new reply brings its own";
    EXPECT_EQ(f.row().anchor(), (int)f.rig.chat->getMessageCountForTesting() - 1);
    EXPECT_FALSE(f.row().chip(1).getToggleState()) << "not left lit";
}

TEST_F(AIChatComponentTest, AHiddenRowStaysHiddenForThatChatAndNotForANewOne) {
    FollowUpRig f;
    f.send("add a filter");
    f.row().hideButton().onClick();
    ASSERT_TRUE(f.row().isNoteShown());
    EXPECT_EQ(f.row().noteText(), juce::String("Suggestions hidden for this chat."));
    EXPECT_EQ(f.row().neverLink().getButtonText(), juce::String("Never show them"));
    EXPECT_TRUE(f.row().neverLink().isVisible());
    EXPECT_FALSE(f.row().chip(0).isVisible());

    f.send("add a reverb");
    EXPECT_FALSE(f.row().isShownRow()) << "hidden for the rest of this chat";

    f.rig.chat->startNewChat();
    f.send("add a delay");
    EXPECT_TRUE(f.row().isShownRow());
    EXPECT_FALSE(f.row().isNoteShown());
}

TEST_F(AIChatComponentTest, NeverShowThemTurnsThePreferenceOff) {
    FollowUpRig f;
    f.send("add a filter");
    f.row().hideButton().onClick();
    f.row().neverLink().onClick();
    synth::test::flushMessageQueue();
    EXPECT_FALSE(f.rig.props.getUserSettings()->getBoolValue(synth::kShowFollowUpSuggestionsSettingKey, true));
    EXPECT_FALSE(f.row().isShownRow());
    PreferencesSettingsTab tab(f.rig.props);
    EXPECT_FALSE(tab.isShowFollowUpSuggestionsEnabled());

    f.rig.chat->startNewChat();
    f.send("add a delay");
    EXPECT_FALSE(f.row().isShownRow());
}

TEST_F(AIChatComponentTest, ThePreferenceIsOnByDefaultAndTurningItBackOnBringsTheRowBack) {
    FollowUpRig f;
    PreferencesSettingsTab tab(f.rig.props);
    EXPECT_TRUE(tab.isShowFollowUpSuggestionsEnabled());
    f.send("add a filter");
    tab.setShowFollowUpSuggestionsEnabled(false);
    f.rig.chat->applyFollowUpPreference(); // MainComponent's settings listener calls this
    synth::test::flushMessageQueue();
    EXPECT_FALSE(f.row().isShownRow()) << "the open chat follows the preference";
    tab.setShowFollowUpSuggestionsEnabled(true);
    f.rig.chat->applyFollowUpPreference(); // MainComponent's settings listener calls this
    synth::test::flushMessageQueue();
    EXPECT_TRUE(f.row().isShownRow());
}

TEST_F(AIChatComponentTest, ArrowsMoveAcrossTheRowAndEscapeHidesItOnlyFromTheRow) {
    FollowUpRig f;
    f.send("add a filter");
    auto& first = f.row().chip(0);
    const juce::KeyPress right(juce::KeyPress::rightKey), left(juce::KeyPress::leftKey),
        escape(juce::KeyPress::escapeKey);
    EXPECT_TRUE(f.row().pressKeyForTesting(right, first));
    EXPECT_EQ(f.row().lastKeyTargetForTesting(), &f.row().chip(1));
    EXPECT_TRUE(f.row().pressKeyForTesting(right, f.row().chip(1)));
    EXPECT_EQ(f.row().lastKeyTargetForTesting(), &f.row().hideButton());
    EXPECT_TRUE(f.row().pressKeyForTesting(left, first));
    EXPECT_EQ(f.row().lastKeyTargetForTesting(), &first) << "stops at the end";

    // Escape anywhere else cancels the request in flight and leaves the row alone.
    f.rig.provider->holdCapability = true;
    f.rig.send("add a reverb");
    ASSERT_TRUE(f.rig.chat->isWaiting());
    EXPECT_FALSE(f.row().isShownRow()) << "no row while a reply is awaited";
    f.rig.chat->simulateEscapeKey();
    EXPECT_FALSE(f.rig.chat->isWaiting());

    f.rig.provider->holdCapability = false;
    f.send("add a delay");
    ASSERT_TRUE(f.row().isShownRow());
    EXPECT_FALSE(f.row().isNoteShown()) << "Escape elsewhere never hid the suggestions";
    EXPECT_TRUE(f.row().pressKeyForTesting(escape, f.row().chip(0)));
    EXPECT_TRUE(f.row().isNoteShown());
    EXPECT_FALSE(f.row().pressKeyForTesting(escape, f.row().neverLink())) << "nothing left to hide";
}

TEST_F(AIChatComponentTest, ABuiltSongOffersTheAppsOwnSuggestions) {
    FollowUpRig f;
    ASSERT_TRUE(f.rig.chat->showSongCardForTesting(kPlanData, "built", 3, 3));
    ASSERT_TRUE(f.row().isShownRow());
    ASSERT_EQ(f.row().chipCount(), 3);
    EXPECT_EQ(f.row().chip(0).getButtonText(), juce::String("Make it darker"));
    EXPECT_EQ(f.rig.chat->getInputHintForTesting(), juce::String("Ask for a change to this song, or ask why"));
    const auto before = f.rig.chat->getMessageCountForTesting();
    f.row().chip(0).onClick();
    // The reply arrives asynchronously: one queue flush is not enough on a busy runner.
    ASSERT_TRUE(synth::test::waitUntil([&] { return f.rig.chat->getMessageCountForTesting() >= before + 2; }));
    EXPECT_EQ(f.message(1), juce::String("Make it darker"));
    for (const auto& route : f.rig.provider->routes)
        EXPECT_NE(route, juce::String("/v1/song/plan")) << "a follow-up never plans a new song";
    EXPECT_TRUE(f.rig.chat->getInputHintForTesting().startsWith("Ask for a sound"));
}

namespace {

// "Apply again" on a built song: the same tracks as one undo step, and still there after reopening the chat.
const char* kSongEnvelope = R"({"mode":"merge","nodes":[],"connections":[],
    "timelineOps":[{"op":"addInstrumentTrack","name":"Bass","instrument":"Oscillator"},
                   {"op":"addInstrumentTrack","name":"Lead","instrument":"Oscillator"}]})";

void build(SongRig& rig) {
    rig.send("dark drum and bass");
    rig.planCard()->pressBuildForTesting();
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    rig.provider->line(juce::String(R"({"type":"done","envelope":)") +
                       juce::String(kSongEnvelope).removeCharacters("\n") +
                       R"(,"notes":[],"summary":{"tracks":2,"sections":2,"bars":48,"seconds":66}})");
    rig.provider->end();
    synth::test::waitUntil([&] { return rig.doc.getTracks().size() == 2 && rig.buildCard() != nullptr; });
}

void reopen(SongRig& rig) {
    const auto saved = synth::LocalHistoryStore::list(rig.historyDir);
    ASSERT_EQ(saved.size(), 1u);
    rig.chat->simulateRestoreConversationForTesting(saved.front().id, false);
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
}

juce::StringArray trackNames(SongRig& rig) {
    juce::StringArray names;
    for (const auto& track : rig.doc.getTracks())
        names.add(track.name);
    return names;
}

} // namespace

TEST_F(AIChatComponentTest, ApplyAgainPutsTheSameSongBackAsOneUndoStepAndAsksNothing) {
    SongRig rig;
    build(rig);
    const auto first = trackNames(rig);
    const auto nodes = rig.engine.getGraph().getNumNodes();
    ASSERT_TRUE(rig.host.undo.canUndo());
    rig.host.undo.undo();
    ASSERT_EQ(rig.doc.getTracks().size(), 0u);

    const auto routes = rig.provider->routes.size();
    const int batches = rig.host.batches;
    auto& button = rig.buildCard()->applyAgainButtonForTesting();
    const auto stops = synth::ui::focusableDescendants(*rig.chat);
    EXPECT_NE(std::find(stops.begin(), stops.end(), &button), stops.end()) << "the keyboard reaches the button";
    EXPECT_TRUE(static_cast<juce::Component&>(button).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    synth::test::waitUntil([&] { return rig.doc.getTracks().size() == 2; });

    EXPECT_EQ(trackNames(rig), first);
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), nodes);
    EXPECT_EQ(rig.host.batches, batches + 1) << "one undo step";
    EXPECT_EQ(rig.provider->routes.size(), routes) << "no request, so no uses";
    EXPECT_TRUE(rig.provider->capabilityCalls.empty());
    EXPECT_EQ(rig.buildCard()->applyAgainNoteForTesting(), juce::String("Put back. One Undo takes it out again."));
    rig.host.undo.undo();
    EXPECT_EQ(rig.doc.getTracks().size(), 0u);
}

TEST_F(AIChatComponentTest, AReopenedChatShowsTheSongCardAndItsApplyAgainStillWorks) {
    SongRig rig;
    build(rig);
    const auto details = rig.chat->getLastSongSessionForTesting()->detailsText;
    rig.host.undo.undo();
    const auto saved = synth::LocalHistoryStore::list(rig.historyDir);
    ASSERT_EQ(saved.size(), 1u);

    rig.chat->simulateRestoreConversationForTesting(saved.front().id, false);
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });

    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_EQ(rig.buildCard()->titleText(), juce::String("Dark drum and bass"));
    EXPECT_EQ(rig.chat->getLastSongSessionForTesting()->detailsText, details);
    for (const auto& turn : rig.service.getHistory())
        EXPECT_FALSE(turn.content.contains("built-song:")) << "the model never sees the saved card";

    rig.buildCard()->applyAgainButtonForTesting().onClick();
    synth::test::waitUntil([&] { return rig.doc.getTracks().size() == 2; });
    EXPECT_EQ(trackNames(rig), (juce::StringArray{"Bass", "Lead"}));
}

// The saved card keeps the plan, so its sections open with the same lines; it starts closed.
TEST_F(AIChatComponentTest, AReopenedSongCardOpensTheSameSectionDetails) {
    SongRig rig;
    build(rig);
    auto open = [&rig] {
        auto& summary = rig.buildCard()->summaryForTesting();
        summary.sectionStrip().toggleOpen(0);
        return summary.sectionDetails().rowTexts();
    };
    const auto before = open();
    ASSERT_FALSE(before.isEmpty());
    reopen(rig);

    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_EQ(rig.buildCard()->summaryForTesting().sectionStrip().openIndex(), -1);
    EXPECT_EQ(open(), before);
}

// A saved card whose sections carry only names, lengths and levels keeps the tip: a click opens nothing.
TEST_F(AIChatComponentTest, AReopenedSongCardWithoutSectionDataKeepsTheTipOnly) {
    SongRig rig;
    rig.provider->planAnswers = {
        R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",)"
        R"("sections":[{"name":"Intro","bars":16,"energy":1},{"name":"Drop","bars":32,"energy":5}],)"
        R"("tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x"}],"lanes":[]},)"
        R"("price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"track:Kit","kind":"track","label":"Kit"}],)"
        R"("token":"tok"})"};
    build(rig);
    reopen(rig);

    ASSERT_NE(rig.buildCard(), nullptr);
    auto& summary = rig.buildCard()->summaryForTesting();
    summary.sectionStrip().setOpen(0);
    EXPECT_EQ(summary.sectionStrip().openIndex(), -1);
    EXPECT_FALSE(summary.sectionDetails().isVisible());
    auto* tip = dynamic_cast<juce::TooltipClient*>(summary.sectionStrip().block(0));
    ASSERT_NE(tip, nullptr);
    EXPECT_FALSE(tip->getTooltip().isEmpty());
}

// A song from a reopened chat has no snapshots; its tracks may still be in the project. The engine keeps refusing a
// second track of one name, so the new ones are named "Bass 2" and "Lead 2" and the line says so.
TEST_F(AIChatComponentTest, ApplyAgainOnTopRenamesTheNewTracksWhileTheSongIsStillThere) {
    SongRig rig;
    build(rig);
    const auto saved = synth::LocalHistoryStore::list(rig.historyDir);
    ASSERT_EQ(saved.size(), 1u);
    rig.chat->simulateRestoreConversationForTesting(saved.front().id, false);
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    ASSERT_NE(rig.buildCard(), nullptr);
    const int batches = rig.host.batches;

    rig.buildCard()->applyAgainButtonForTesting().onClick();
    synth::test::waitUntil([&] { return rig.buildCard()->applyAgainNoteForTesting().isNotEmpty(); });
    EXPECT_EQ(rig.buildCard()->applyAgainNoteForTesting(),
              juce::String("Added on top: this song's tracks were still there, so the new ones are named Bass 2, "
                           "Lead 2. One Undo takes it back."));
    EXPECT_EQ(trackNames(rig), (juce::StringArray{"Bass", "Lead", "Bass 2", "Lead 2"}));
    EXPECT_EQ(rig.host.batches, batches + 1) << "one undo step";
}

// A built song's button is Undo while it is in the project: one new step that takes it out, and Cmd+Z brings it back.
TEST_F(AIChatComponentTest, ABuiltSongOffersUndoAndTheCardFollowsCmdZ) {
    SongRig rig;
    build(rig);
    auto& button = rig.buildCard()->applyAgainButtonForTesting();
    EXPECT_EQ(button.getButtonText(), "Undo");
    EXPECT_EQ(rig.buildCard()->statusForTesting(), juce::String::fromUTF8("\xE2\x9C\x93 Applied"));

    const int batches = rig.host.batches;
    button.onClick();
    synth::test::waitUntil([&] { return rig.doc.getTracks().empty(); });
    EXPECT_EQ(rig.host.batches, batches + 1) << "one new step";
    synth::test::waitUntil([&] {
        return rig.buildCard() != nullptr &&
               rig.buildCard()->applyAgainButtonForTesting().getButtonText() == "Apply again";
    });
    EXPECT_EQ(rig.buildCard()->statusForTesting(), "Undone");

    ASSERT_TRUE(rig.host.undo.undo());
    EXPECT_EQ(rig.doc.getTracks().size(), 2u) << "Cmd+Z brings the song back";
    EXPECT_EQ(rig.buildCard()->applyAgainButtonForTesting().getButtonText(), "Undo");
}

// On Pro the History list is the server's, which keeps no song builds.
namespace {

struct ServerHistory : synth::ConversationHistorySource {
    std::vector<synth::LocalConversationSummary> rows;
    int gets = 0, deleteAlls = 0;
    void list(std::function<void(ListResult)> callback) override { callback({true, rows, {}}); }
    void get(const juce::String& id, std::function<void(bool, synth::LocalConversation)> callback) override {
        ++gets;
        synth::LocalConversation c;
        c.id = id;
        c.messages.push_back({"user", "an edit kept on the server", {}});
        callback(true, c);
    }
    void deleteAll(std::function<void(bool, int)> callback) override {
        ++deleteAlls;
        callback(true, 0);
    }
};

// Signs the chat in on Pro, with the real local history behind a scripted server one.
struct ProHistory {
    explicit ProHistory(SongRig& r)
        : rig(r) {
        auto tokens = std::make_unique<synth::InMemoryTokenStore>();
        tokens->save("stored-refresh-token");
        account = std::make_unique<synth::AccountService>(
            "http://mock-host:8787", ai_chat_sign_in::makeSignInPerformer("pro"), std::move(tokens));
        rig.chat->setAccountService(account.get());
        ai_chat_sign_in::signInWithPlan(*account, "pro");
        auto cloud = std::make_unique<ServerHistory>();
        server = cloud.get();
        rig.chat->setHistorySourcesForTesting(std::make_unique<synth::LocalHistorySource>(rig.historyDir),
                                              std::move(cloud));
    }
    ~ProHistory() { rig.chat->setAccountService(nullptr); }

    void openList() {
        rig.chat->simulateHistoryButtonClick();
        synth::test::waitUntil([&] { return rig.chat->lastHistoryPopupWasCloudForTesting(); });
    }

    SongRig& rig;
    std::unique_ptr<synth::AccountService> account;
    ServerHistory* server = nullptr;
};

} // namespace

TEST_F(AIChatComponentTest, ProHistoryListsASongChatTheServerNeverHadAndReopensItsCard) {
    SongRig rig;
    ProHistory pro(rig);
    build(rig);
    const auto id = synth::LocalHistoryStore::list(rig.historyDir).front().id;
    rig.host.undo.undo();
    rig.chat->simulateNewChatForTesting();

    pro.openList();
    const auto& rows = rig.chat->lastHistoryListForTesting();
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows.front().id, id);

    rig.chat->simulateRestoreConversationForTesting(id, true);
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_EQ(pro.server->gets, 0);
    EXPECT_TRUE(rig.service.getConversationId().isEmpty()) << "the server has no thread to continue";
}

TEST_F(AIChatComponentTest, ProHistoryOpensThisComputersCopyOfAServerThreadThatHasASong) {
    SongRig rig;
    ProHistory pro(rig);
    rig.service.setConversationId("thread-1"); // an edit before the song gave the chat its server thread
    build(rig);
    rig.chat->simulateNewChatForTesting();
    pro.server->rows = {{"thread-1", "Server name", {}, "2020-01-01T00:00:00.000Z"}};

    pro.openList();
    ASSERT_EQ(rig.chat->lastHistoryListForTesting().size(), 1u) << "one chat, not a server and a local copy";

    rig.chat->simulateRestoreConversationForTesting("thread-1", true);
    synth::test::waitUntil([&] { return rig.buildCard() != nullptr; });
    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_EQ(rig.service.getConversationId(), juce::String("thread-1"));
    EXPECT_EQ(synth::LocalHistoryStore::list(rig.historyDir).size(), 1u);
}

TEST_F(AIChatComponentTest, ProHistoryRowActionsOnALocalOnlySongChatChangeItsFileAndClearRemovesIt) {
    SongRig rig;
    ProHistory pro(rig);
    build(rig);
    const auto id = synth::LocalHistoryStore::list(rig.historyDir).front().id;
    rig.chat->simulateNewChatForTesting();
    pro.openList();

    rig.chat->renameHistoryForTesting(id, "My song");
    EXPECT_EQ(synth::LocalHistoryStore::list(rig.historyDir).front().title, juce::String("My song"));

    rig.chat->simulateClearHistoryConfirmed();
    EXPECT_EQ(pro.server->deleteAlls, 1);
    EXPECT_TRUE(synth::LocalHistoryStore::list(rig.historyDir).empty());
}

// Giving a build up tells the server which one: closing the stream alone would leave it building and charging.
TEST_F(AIChatComponentTest, SongCancelSendsOneCancelForTheBuildAndClosesTheStream) {
    CancelRig rig;
    rig.start();
    rig.cancel();
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b1"}));
    EXPECT_EQ(rig.provider->cancelled, std::vector<uint64_t>{9});
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Build cancelled"));
    EXPECT_EQ(rig.chat->getMessageTextForTesting(rig.chat->getMessageCountForTesting() - 1),
              juce::String("The song was not built."));
    EXPECT_EQ(rig.uses(), juce::String("Stopping the build..."));
    const int height = rig.buildCard()->getHeight();

    rig.answer(R"({"charged":2})");
    EXPECT_EQ(rig.uses(), juce::String("This build used 2 uses."));
    EXPECT_EQ(rig.buildCard()->getHeight(), height) << "the number lands on the line that was waiting for it";
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 0);
}

TEST_F(AIChatComponentTest, SongCancelSaysOnlyWhatTheServerAnswers) {
    struct Reply {
        const char* data;
        int status;
        juce::String line;
    };
    for (const auto& reply : {Reply{R"({"charged":1})", 0, "This build used 1 use."},
                              Reply{R"({"charged":0})", 0, "This build used 0 uses."},
                              Reply{R"({"charged":null})", 0, juce::String("This build may have used up to 5 uses.")},
                              Reply{"", 404, juce::String("This build may have used up to 5 uses.")},
                              Reply{"", 500, juce::String("This build may have used up to 5 uses.")},
                              Reply{"nonsense", 0, juce::String("This build may have used up to 5 uses.")}}) {
        CancelRig rig;
        rig.start();
        rig.cancel();
        rig.answer(reply.data, reply.status);
        EXPECT_EQ(rig.uses(), reply.line) << reply.data << " " << reply.status;
    }
}

TEST_F(AIChatComponentTest, SongCancelBeforeTheFirstLineTellsTheServerOnceItArrives) {
    CancelRig rig;
    rig.press();
    rig.cancel();
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Build cancelled"));
    EXPECT_EQ(rig.uses(), juce::String("Stopping the build..."));
    EXPECT_TRUE(rig.streamOpen()) << "the stream is what will name the build";
    EXPECT_TRUE(rig.provider->cancelBodies.empty());

    rig.provider->line(stepsLine("late"));
    CancelRig::settle();
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"late"}));
    EXPECT_FALSE(rig.streamOpen());
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Build cancelled")) << "nothing of the stream is shown";
    rig.answer(R"({"charged":1})");
    EXPECT_EQ(rig.uses(), juce::String("This build used 1 use."));
}

TEST_F(AIChatComponentTest, SongCancelWithNoBuildToNameSaysWhatIsKnown) {
    { // the server cannot be told about this build
        CancelRig rig;
        rig.start({});
        rig.cancel();
        EXPECT_EQ(rig.uses(), juce::String("This build may have used up to 5 uses."));
        EXPECT_FALSE(rig.streamOpen());
        EXPECT_TRUE(rig.provider->cancelBodies.empty());
    }
    { // ... also when its first line comes after the Cancel
        CancelRig rig;
        rig.press();
        rig.cancel();
        rig.provider->line(stepsLine({}));
        CancelRig::settle();
        EXPECT_EQ(rig.uses(), juce::String("This build may have used up to 5 uses."));
        EXPECT_FALSE(rig.streamOpen());
    }
    { // refused: nothing was charged
        CancelRig rig;
        rig.press();
        rig.cancel();
        synth::AIProvider::AIResponse refused;
        refused.error.kind = synth::AIProvider::AIErrorKind::Quota;
        refused.error.httpStatus = 429;
        std::exchange(rig.provider->onFinished, nullptr)(refused);
        CancelRig::settle();
        EXPECT_EQ(rig.uses(), juce::String("This build used 0 uses."));
    }
    { // the connection went before the first line
        CancelRig rig;
        rig.press();
        rig.cancel();
        rig.provider->end(false);
        CancelRig::settle();
        EXPECT_EQ(rig.uses(), juce::String("This build may have used up to 5 uses."));
    }
}

TEST_F(AIChatComponentTest, SongCancelADroppedConnectionTellsTheServerToStop) {
    CancelRig rig;
    rig.start();
    rig.provider->end(false);
    CancelRig::settle();
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b1"}));
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Build stopped"));
    rig.answer(R"({"charged":2})");
    EXPECT_EQ(rig.buildCard()->headerText(), juce::String("Build stopped"));
}

TEST_F(AIChatComponentTest, SongCancelIsNotSentForABuildTheServerEnded) {
    for (const char* last : {R"({"type":"error","message":"No","refunded":true})", R"({"type":"superseded"})"}) {
        CancelRig rig;
        rig.start();
        rig.provider->line(last);
        rig.provider->end();
        CancelRig::settle();
        EXPECT_TRUE(rig.provider->cancelBodies.empty()) << last;
    }
}
