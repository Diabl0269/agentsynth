// Changing a song while it builds, through the chat: the message field stays open, the card offers the change with its
// price before anything is spent, both streams run side by side in every order, a finished song is swapped in one undo
// step, and leaving, cancelling or closing in the middle leaves nothing hanging.
#include "../../../TestWait.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AI/AccountService.h"
#include "AIChatComponentTestFixture.h"
#include "Auth/InMemoryTokenStore.h"
#include "SongChatRig.h"
#include "TestMode/TestModeScriptedProvider.h"
#include "UI/Assistant/AIChatComponent/SongSteering.h"

using namespace song_chat_rig;
using Action = synth::SongChangeOfferView::Action;
using Phase = synth::SongSession::Phase;

namespace {

const char* kSteps = R"({"type":"steps"%BUILD%,"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"},
    {"id":"pattern:Kit","kind":"pattern","label":"Writing the drums"}]})";

juce::String changePlan(const juce::String& price) {
    return R"("plan":{"title":"Dark, no keys","bpm":174,"key":"A minor","special":"",)"
           R"("sections":[{"name":"Drop","bars":32,"energy":5,"chords":"Am","description":"full"}],)"
           R"("tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Drop"]}],)"
           R"("lanes":[]},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"},)"
           R"({"id":"pattern:Kit","kind":"pattern","label":"Writing the drums"}],)"
           R"("price":{"units":)" +
           price + R"(,"estimatedUsd":0.01})";
}

juce::String changeAnswer(const juce::String& id = "c1", int units = 2, int planCharged = 0) {
    return "{\"changeId\":\"" + id +
           R"(","changesNothing":false,"removed":["Keys"],"added":["Choir"],)"
           R"("redone":{"notes":["Kit"],"sounds":[],"automation":false},)"
           R"("kept":{"notes":[],"sounds":["Kit"],"automation":false},)"
           R"("sections":{"removed":[],"added":[],"changed":[]},"tempo":null,"key":null,"planCharged":)" +
           juce::String(planCharged) + "," + changePlan(juce::String(units)) + "}";
}

juce::String songLine(const juce::StringArray& tracks) {
    juce::StringArray ops;
    for (const auto& name : tracks)
        ops.add("{\"op\":\"addInstrumentTrack\",\"name\":\"" + name + "\",\"instrument\":\"Oscillator\"}");
    return R"({"type":"done","envelope":{"mode":"merge","nodes":[],"connections":[],"timelineOps":[)" +
           ops.joinIntoString(",") + R"(]},"notes":[],"summary":{"tracks":2,"sections":1,"bars":32,"seconds":44}})";
}

const juce::StringArray kFirst{"Kit", "Keys"}, kChanged{"Kit", "Choir"};

struct SteerRig : SongRig {
    SteerRig() { provider->changeAnswer = changeAnswer(); }
    ~SteerRig() {
        if (chat != nullptr)
            chat->setAccountService(nullptr);
    }

    // A song building, its first line read; `buildId` empty = a server that cannot change it.
    void start(const juce::String& buildId = "b1") {
        send("dark drum and bass");
        ASSERT_NE(planCard(), nullptr);
        planCard()->pressBuildForTesting();
        ASSERT_TRUE(synth::test::waitUntil([this] { return buildCard() != nullptr && provider->onLine != nullptr; }));
        provider->line(steps(buildId));
        settle();
    }
    static juce::String steps(const juce::String& buildId) {
        const auto field = buildId.isEmpty() ? juce::String() : ",\"buildId\":\"" + buildId + "\"";
        return juce::String(kSteps).removeCharacters("\n").replace("%BUILD%", field);
    }
    static void settle() {
        for (int turn = 0; turn < 6; ++turn)
            synth::test::flushMessageQueue();
    }
    juce::TextEditor& field() { return chat->getInputFieldForTesting(); }
    void say(const juce::String& text) {
        field().setText(text);
        EXPECT_TRUE(chat->pressKeyInInputForTesting(juce::KeyPress(juce::KeyPress::returnKey)));
        settle();
    }
    std::shared_ptr<synth::SongSession> session() { return chat->getLastSongSessionForTesting(); }
    const synth::SongChangeOfferView& offer() { return buildCard()->offerForTesting().view(); }
    bool offerShown() { return buildCard() != nullptr && buildCard()->offerShownForTesting(); }
    void press(Action action = Action::primary) {
        ASSERT_TRUE(offerShown());
        auto& button = buildCard()->offerForTesting().buttonForTesting(action);
        ASSERT_TRUE(button.isEnabled()) << button.getButtonText();
        button.onClick();
        settle();
    }
    // Asked, offered, pressed: the change's stream is open and has said its steps.
    void change(const juce::String& text = "no keys, darker drop") {
        say(text);
        press();
        ASSERT_FALSE(provider->changes.empty());
        provider->changes.back()->line(steps("b" + juce::String((int)provider->changes.size() + 1)));
        settle();
    }
    SongProvider::ChangeStream& stream() { return *provider->changes.back(); }
    void deliverFirst() {
        provider->line(songLine(kFirst));
        provider->end();
        settle();
    }
    void deliverChanged() {
        stream().line(songLine(kChanged));
        stream().end();
        settle();
    }
    void endFirstSuperseded() {
        provider->line(R"({"type":"superseded"})");
        provider->end();
        settle();
    }
    juce::StringArray tracks() {
        juce::StringArray names;
        for (const auto& track : doc.getTracks())
            names.add(track.name);
        return names;
    }
    int buildsStarted() const {
        return (int)std::count_if(provider->routes.begin(), provider->routes.end(),
                                  [](const juce::String& route) { return route.endsWith("/build"); });
    }
    juce::String rowValue(const juce::String& label) {
        for (const auto& row : offer().rows)
            if (row.label == label)
                return row.value;
        return "(none)";
    }
    void setAccount(synth::AccountState state, int used) {
        const bool isNew = account == nullptr;
        if (isNew) {
            synth::AccountService::allowTestAccountForProcess(true);
            account = std::make_unique<synth::AccountService>(
                "http://mock-host:8787",
                [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&, int,
                   const std::atomic<bool>&) {
                    synth::AuthClient::HttpResult result;
                    result.transportFailed = true;
                    return result;
                },
                std::make_unique<synth::InMemoryTokenStore>());
        }
        synth::AccountSnapshot snapshot;
        snapshot.state = state;
        snapshot.email = "test@example.com";
        snapshot.plan = "free";
        snapshot.entitlementKnown = state == synth::AccountState::SignedIn;
        snapshot.monthlyRequestLimit = 30;
        snapshot.requestsUsed = used;
        EXPECT_TRUE(account->setSnapshotForTesting(snapshot));
        if (isNew) // attaching it again would hide the change of state from the chat
            chat->setAccountService(account.get());
        settle();
    }
    // The user turns a knob of a part the song brought.
    void moveAKnob() {
        for (auto* node : engine.getGraph().getNodes())
            for (auto* p : node->getProcessor()->getParameters())
                if (auto* ranged = dynamic_cast<juce::AudioParameterFloat*>(p)) {
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(ranged->get()) > 0.5f ? 0.1f : 0.9f);
                    settle();
                    return;
                }
        FAIL() << "the song brought no knob";
    }
    std::unique_ptr<synth::AccountService> account;
};

} // namespace

TEST_F(AIChatComponentTest, SteerAMessageDuringABuildIsOfferedWithItsPriceAndSpendsNothing) {
    SteerRig rig;
    rig.start();
    EXPECT_FALSE(rig.field().isReadOnly());
    EXPECT_EQ(rig.chat->getInputHintForTesting(), juce::String("Change something while it builds"));

    rig.say("no keys, darker drop");
    ASSERT_EQ(rig.provider->changeBodies.size(), 1u);
    EXPECT_EQ(rig.provider->changeBodies[0]["buildId"].toString(), juce::String("b1"));
    EXPECT_EQ(rig.provider->changeBodies[0]["userPrompt"].toString(), juce::String("no keys, darker drop"));
    ASSERT_TRUE(rig.offerShown());
    EXPECT_EQ(rig.offer().request, juce::String("no keys, darker drop"));
    EXPECT_EQ(rig.rowValue("Remove"), juce::String("Keys"));
    EXPECT_EQ(rig.rowValue("Add"), juce::String("Choir"));
    EXPECT_EQ(rig.rowValue("Redo"), juce::String("The notes of Kit"));
    EXPECT_EQ(rig.offer().primary, juce::String::fromUTF8("Change it \xC2\xB7 2 more uses"));
    EXPECT_EQ(rig.offer().secondary, juce::String("Keep as is"));
    EXPECT_TRUE(rig.field().isEmpty());
    EXPECT_FALSE(rig.field().isReadOnly()) << "another message can follow";
    EXPECT_EQ(rig.buildsStarted(), 1) << "nothing is spent before the press";
    EXPECT_TRUE(rig.provider->cancelled.empty()) << "the build goes on";

    rig.press(Action::secondary);
    EXPECT_FALSE(rig.offerShown());
    EXPECT_EQ(rig.buildsStarted(), 1);
    EXPECT_EQ(rig.session()->phase, Phase::building);
    rig.deliverFirst();
    EXPECT_EQ(rig.tracks(), kFirst) << "Keep as is keeps the song that was planned";
    EXPECT_NE(rig.chat->getInputHintForTesting(), juce::String("Change something while it builds"));
}

TEST_F(AIChatComponentTest, SteerWorkingItOutShowsTheMessageAndASecondMessageReplacesTheFirst) {
    SteerRig rig;
    rig.start();
    rig.provider->holdChange = true;
    rig.say("no keys");
    ASSERT_TRUE(rig.offerShown());
    EXPECT_TRUE(rig.offer().working);
    EXPECT_EQ(rig.offer().request, juce::String("no keys"));
    EXPECT_TRUE(rig.offer().primary.isEmpty());

    rig.provider->holdChange = false;
    rig.say("no bass");
    EXPECT_EQ(rig.offer().request, juce::String("no bass"));
    EXPECT_FALSE(rig.offer().working);
    EXPECT_TRUE(rig.offer().primary.isNotEmpty()) << "the answer to the dropped message never closes the newer offer";
}

TEST_F(AIChatComponentTest, SteerABuildWithoutAnIdCannotBeChanged) {
    SteerRig rig;
    rig.start({});
    EXPECT_TRUE(rig.field().isReadOnly());
    EXPECT_NE(rig.chat->getInputHintForTesting(), juce::String("Change something while it builds"));
    rig.field().setText("no keys");
    rig.chat->pressKeyInInputForTesting(juce::KeyPress(juce::KeyPress::returnKey));
    rig.settle();
    EXPECT_TRUE(rig.provider->changeBodies.empty());
    EXPECT_FALSE(rig.offerShown());
    rig.deliverFirst();
    EXPECT_EQ(rig.session()->phase, Phase::built);
    EXPECT_FALSE(rig.field().isReadOnly());
}

TEST_F(AIChatComponentTest, SteerTheFirstStreamStaysOpenAndTheChangedSongIsTheOneThatLands) {
    for (const bool supersededFirst : {true, false}) {
        SteerRig rig;
        rig.start();
        rig.change();
        EXPECT_TRUE(rig.provider->cancelled.empty()) << "closing the first stream would cancel the first song";
        EXPECT_EQ(rig.stream().body["changeId"].toString(), juce::String("c1"));
        EXPECT_EQ(rig.rowValue("Now"), juce::String("no keys, darker drop"));
        EXPECT_TRUE(rig.offer().primary.isEmpty());

        rig.stream().line(R"({"type":"step","id":"track:Kit","status":"done","reused":true,"ms":0})");
        rig.stream().line(R"({"type":"step","id":"pattern:Kit","status":"running"})");
        rig.settle();
        EXPECT_EQ(rig.buildCard()->nowText(), juce::String("Rewriting Kit"));
        EXPECT_EQ(rig.buildCard()->progressText(), juce::String("step 2 of 2"));

        if (supersededFirst) {
            rig.endFirstSuperseded();
            EXPECT_EQ(rig.session()->phase, Phase::building) << "the changed song is still coming";
            rig.deliverChanged();
        } else {
            rig.deliverChanged();
            rig.endFirstSuperseded();
        }
        EXPECT_EQ(rig.session()->phase, Phase::built);
        EXPECT_FALSE(rig.chat->isWaiting());
        EXPECT_EQ(rig.tracks(), kChanged);
        EXPECT_EQ(rig.buildCard()->titleText(), juce::String("Dark, no keys"));
        EXPECT_FALSE(rig.offerShown());
        ASSERT_TRUE(rig.host.undo.undo());
        EXPECT_TRUE(rig.tracks().isEmpty()) << "one undo step";
    }
}

TEST_F(AIChatComponentTest, SteerAFailedChangeGivesTheFirstSongAndSaysWhatHappenedToTheUses) {
    for (const bool refunded : {true, false}) {
        SteerRig rig;
        rig.start();
        rig.change();
        rig.stream().line(juce::String(R"({"type":"error","message":"no","refunded":)") +
                          (refunded ? "true}" : "false}"));
        rig.stream().end();
        rig.settle();
        EXPECT_EQ(rig.session()->phase, Phase::building) << "the first song goes on";
        EXPECT_EQ(rig.offer().message, juce::String("The change could not be made. ") +
                                           (refunded ? "Its uses were returned. " : "It used 2 uses. ") +
                                           "The song goes on as planned.");
        rig.provider->line(R"({"type":"step","id":"track:Kit","status":"running"})");
        rig.settle();
        EXPECT_EQ(rig.buildCard()->nowText(), juce::String("Kit sound"))
            << "the card is back on the first song's steps";
        rig.deliverFirst();
        EXPECT_EQ(rig.session()->phase, Phase::built);
        EXPECT_EQ(rig.tracks(), kFirst);
    }
}

TEST_F(AIChatComponentTest, SteerWhenBothBuildsFailTheCardSaysSoOnce) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.stream().line(R"({"type":"error","message":"no","refunded":true})");
    rig.stream().end();
    rig.provider->line(R"({"type":"error","message":"The server gave up.","refunded":true})");
    rig.provider->end();
    rig.settle();
    EXPECT_EQ(rig.session()->phase, Phase::failed);
    EXPECT_FALSE(rig.offerShown());
    EXPECT_FALSE(rig.chat->isWaiting());
    EXPECT_FALSE(rig.field().isReadOnly());
    EXPECT_EQ(rig.session()->usesToSay, 7) << "both builds' uses came back";
}

// The first song may arrive while the change still builds: it goes in, and the changed one takes its place.
TEST_F(AIChatComponentTest, SteerTheFirstSongCanLandWhileTheChangeStillBuildsAndIsSwappedInOneStep) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.deliverFirst();
    EXPECT_EQ(rig.tracks(), kFirst);
    EXPECT_EQ(rig.session()->phase, Phase::building);
    EXPECT_TRUE(rig.chat->isWaiting());

    rig.deliverChanged();
    EXPECT_EQ(rig.tracks(), kChanged);
    EXPECT_EQ(rig.session()->phase, Phase::built);
    ASSERT_TRUE(rig.host.undo.undo());
    rig.settle();
    EXPECT_EQ(rig.tracks(), kFirst) << "one undo step puts the first song back";
    EXPECT_EQ(rig.buildCard()->titleText(), juce::String("Dark drum and bass")) << "and the card describes it";
    ASSERT_TRUE(rig.host.undo.redo());
    rig.settle();
    EXPECT_EQ(rig.tracks(), kChanged);
    EXPECT_EQ(rig.buildCard()->titleText(), juce::String("Dark, no keys"));
}

// Both songs in the queue at the same moment, in both orders: only the changed one is left.
TEST_F(AIChatComponentTest, SteerAChangeLandingAtTheSameMomentAsTheFirstSongWinsInEitherOrder) {
    for (const bool changeFirst : {true, false}) {
        SteerRig rig;
        rig.start();
        rig.change();
        auto first = [&rig] {
            rig.provider->line(songLine(kFirst));
            rig.provider->end();
        };
        if (!changeFirst)
            first();
        rig.stream().line(songLine(kChanged));
        rig.stream().end();
        if (changeFirst)
            first();
        rig.settle();
        EXPECT_EQ(rig.tracks(), kChanged) << "change first: " << changeFirst;
        EXPECT_EQ(rig.session()->phase, Phase::built);
        EXPECT_FALSE(rig.chat->isWaiting());
    }
}

// The press and the first song's last line meet: the change is made on the finished song.
TEST_F(AIChatComponentTest, SteerAPressAsTheSongFinishesStillMakesTheChange) {
    SteerRig rig;
    rig.start();
    rig.say("no keys");
    ASSERT_TRUE(rig.offerShown());
    rig.provider->line(songLine(kFirst));
    rig.provider->end();
    rig.buildCard()->offerForTesting().buttonForTesting(Action::primary).onClick();
    rig.settle();
    ASSERT_EQ(rig.provider->changes.size(), 1u);
    EXPECT_EQ(rig.session()->phase, Phase::building);
    rig.stream().line(rig.steps("b2"));
    rig.deliverChanged();
    EXPECT_EQ(rig.tracks(), kChanged);
    EXPECT_EQ(rig.session()->phase, Phase::built);
}

TEST_F(AIChatComponentTest, SteerASongThatFinishedFirstKeepsTheOfferAndIsSwappedInOneStep) {
    SteerRig rig;
    rig.start();
    rig.say("no keys");
    rig.deliverFirst();
    EXPECT_EQ(rig.session()->phase, Phase::built);
    ASSERT_TRUE(rig.offerShown()) << "the offer stays on the finished card";
    EXPECT_EQ(rig.offer().primary, juce::String::fromUTF8("Change it \xC2\xB7 2 more uses"));

    rig.press();
    ASSERT_EQ(rig.provider->changes.size(), 1u) << "nothing was moved, so nothing is asked";
    EXPECT_EQ(rig.tracks(), kFirst) << "the first song stays until the changed one is here";
    rig.stream().line(rig.steps("b2"));
    rig.deliverChanged();
    EXPECT_EQ(rig.tracks(), kChanged);
    ASSERT_TRUE(rig.host.undo.undo());
    EXPECT_EQ(rig.tracks(), kFirst);
    ASSERT_TRUE(rig.host.undo.undo());
    EXPECT_TRUE(rig.tracks().isEmpty());
}

TEST_F(AIChatComponentTest, SteerAnEditedSongIsAskedAboutBeforeAnythingIsSpent) {
    SteerRig rig;
    rig.start();
    rig.say("no keys");
    rig.deliverFirst();
    rig.moveAKnob();

    rig.press();
    EXPECT_TRUE(rig.provider->changes.empty()) << "asked first, spent later";
    EXPECT_TRUE(rig.offer().message.endsWith("Replace this song?")) << rig.offer().message;
    EXPECT_FALSE(rig.offer().message.contains("the part itself"));
    EXPECT_EQ(rig.offer().secondary, juce::String("Cancel"));
    rig.press(Action::secondary);
    EXPECT_TRUE(rig.provider->changes.empty());
    EXPECT_EQ(rig.offer().secondary, juce::String("Keep as is")) << "back at the offer";

    rig.press();
    rig.press(Action::middle);
    ASSERT_EQ(rig.provider->changes.size(), 1u);
    rig.stream().line(rig.steps("b2"));
    rig.deliverChanged();
    EXPECT_EQ(rig.tracks(), kChanged) << "asked once: the answer holds for the same knob";
    EXPECT_FALSE(rig.offerShown());
}

// The user edits the first song while the change builds: the paid song waits for the answer.
TEST_F(AIChatComponentTest, SteerAnEditWhileTheChangeBuildsIsAskedAboutWhenItArrives) {
    for (const bool replace : {true, false}) {
        SteerRig rig;
        rig.start();
        rig.change();
        rig.deliverFirst();
        rig.moveAKnob();
        rig.deliverChanged();
        EXPECT_EQ(rig.tracks(), kFirst) << "nothing is replaced before the answer";
        EXPECT_FALSE(rig.chat->isWaiting());
        ASSERT_TRUE(rig.offerShown());
        EXPECT_TRUE(rig.offer().message.startsWith("The changed song is ready.")) << rig.offer().message;
        rig.chat->simulateEscapeKey();
        rig.settle();
        ASSERT_TRUE(rig.offerShown()) << "Escape does not throw away a song that was paid for";
        rig.press(replace ? Action::middle : Action::secondary);
        EXPECT_EQ(rig.tracks(), replace ? kChanged : kFirst);
        EXPECT_FALSE(rig.offerShown());
    }
}

TEST_F(AIChatComponentTest, SteerAFreeChangeSaysFreeAndSaysWhenWorkingItOutCostAUse) {
    SteerRig rig;
    rig.provider->changeAnswer = changeAnswer("c1", 0, 1);
    rig.start();
    rig.say("remove the keys");
    EXPECT_EQ(rig.offer().primary, juce::String::fromUTF8("Change it \xC2\xB7 Free"));
    EXPECT_EQ(rig.offer().message, juce::String("Working this out used 1 use."));
}

TEST_F(AIChatComponentTest, SteerWithTooFewUsesTheOfferSaysSoAndCannotBePressed) {
    SteerRig rig;
    rig.setAccount(synth::AccountState::SignedIn, 10);
    rig.start();
    rig.setAccount(synth::AccountState::SignedIn, 29);
    rig.say("no keys");
    EXPECT_EQ(rig.rowValue("Uses"), juce::String("This needs 2 and you have 1 left."));
    EXPECT_FALSE(rig.offer().primaryEnabled);
    rig.setAccount(synth::AccountState::SignedIn, 20);
    EXPECT_TRUE(rig.offer().primaryEnabled) << "the offer follows the account";
    EXPECT_EQ(rig.rowValue("Uses"), juce::String("(none)"));
}

TEST_F(AIChatComponentTest, SteerAChangeThatChangesNothingOnlyNeedsOk) {
    SteerRig rig;
    rig.provider->changeAnswer = R"({"changesNothing":true,"planCharged":0})";
    rig.start();
    rig.say("make it 174 bpm");
    EXPECT_EQ(rig.offer().message, juce::String("The song is already at 174 BPM."));
    EXPECT_EQ(rig.offer().primary, juce::String("OK"));
    rig.press();
    EXPECT_FALSE(rig.offerShown());
    EXPECT_EQ(rig.session()->phase, Phase::building);
}

TEST_F(AIChatComponentTest, SteerEveryRefusalOfAMessageLeavesTheBuildAlone) {
    struct Refusal {
        int status;
        const char* code;
        const char* text;
        bool again;
    };
    for (const auto& refusal : std::vector<Refusal>{
             {404, "BUILD_NOT_FOUND", "This song can no longer be changed. Ask for a new one instead.", false},
             {409, "CHANGE_IN_PROGRESS", "Another change is still being made. Try again when it is done.", true},
             {409, "BUILD_SUPERSEDED", "This song was already changed. Try again on the newer one.", true},
             {429, "QUOTA_EXCEEDED", "You do not have enough uses left for this. The song goes on as planned.", true},
             {402, "TRIAL_EXHAUSTED", "You do not have enough uses left for this. The song goes on as planned.", true},
             {503, "SERVICE_CAPACITY_EXCEEDED", "The service is busy just now. Try again in a moment.", true},
             {502, "GENERATION_FAILED", "I could not work out this change. The song goes on as planned.", true}}) {
        SteerRig rig;
        rig.start();
        rig.provider->changeFailure.kind = synth::AIProvider::AIErrorKind::Server;
        rig.provider->changeFailure.httpStatus = refusal.status;
        rig.provider->changeFailure.code = refusal.code;
        rig.say("no keys");
        EXPECT_EQ(rig.offer().message, juce::String(refusal.text)) << refusal.code;
        EXPECT_EQ(rig.offer().primary, juce::String(refusal.again ? "Try again" : "OK")) << refusal.code;
        EXPECT_EQ(rig.session()->phase, Phase::building);
        rig.provider->changeFailure = {};
        rig.press();
        EXPECT_EQ(rig.provider->changeBodies.size(), refusal.again ? 2u : 1u) << refusal.code;
        EXPECT_EQ(rig.offerShown(), refusal.again) << refusal.code;
        rig.deliverFirst();
        EXPECT_EQ(rig.tracks(), kFirst) << refusal.code;
    }
}

TEST_F(AIChatComponentTest, SteerEveryRefusalOfThePressKeepsTheFirstSongAndSpendsNothing) {
    struct Refusal {
        int status;
        const char* code;
        bool offerStays, pressable;
    };
    for (const auto& refusal : std::vector<Refusal>{{404, "CHANGE_NOT_FOUND", false, true},
                                                    {409, "CHANGE_ALREADY_CONFIRMED", false, true},
                                                    {409, "CHANGE_IN_PROGRESS", true, true},
                                                    {429, "RATE_LIMITED", true, true},
                                                    {402, "TRIAL_EXHAUSTED", true, false},
                                                    {503, "SERVICE_CAPACITY_EXCEEDED", true, true}}) {
        SteerRig rig;
        rig.start();
        rig.say("no keys");
        rig.press();
        ASSERT_EQ(rig.provider->changes.size(), 1u);
        rig.stream().end(false, refusal.status, refusal.code);
        rig.settle();
        ASSERT_TRUE(rig.offerShown()) << refusal.code;
        EXPECT_TRUE(rig.offer().message.isNotEmpty()) << refusal.code;
        EXPECT_EQ(rig.offer().primary.startsWith("Change it"), refusal.offerStays) << refusal.code;
        EXPECT_EQ(rig.offer().primaryEnabled, refusal.pressable) << refusal.code;
        EXPECT_EQ(rig.session()->phase, Phase::building) << refusal.code;
        if (refusal.offerStays && refusal.pressable) {
            rig.press();
            ASSERT_EQ(rig.provider->changes.size(), 2u);
            EXPECT_EQ(rig.stream().body["changeId"].toString(), juce::String("c1")) << "the same offer goes out again";
            rig.stream().line(rig.steps("b2"));
            rig.deliverChanged();
            EXPECT_EQ(rig.tracks(), kChanged) << refusal.code;
            EXPECT_EQ(rig.session()->steering->builds.back().words, juce::String("dark drum and bass, then: no keys"))
                << "the refused press is not part of what was asked";
        } else {
            rig.deliverFirst();
            EXPECT_EQ(rig.tracks(), kFirst) << refusal.code;
        }
    }
}

TEST_F(AIChatComponentTest, SteerEscapeClosesTheOfferThenLeavesTheTextThenCancelsTheBuild) {
    SteerRig rig;
    juce::Component host;
    host.setSize(400, 700);
    host.addAndMakeVisible(*rig.chat);
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere())
        GTEST_SKIP() << "needs a display and a native window for real key delivery";
    host.addToDesktop(0);
    host.setVisible(true);
    struct Off {
        juce::Component& h;
        ~Off() { h.removeFromDesktop(); }
    } offDesktop{host};
    namespace keys = synth::test::real_keys;
    const juce::KeyPress escape(juce::KeyPress::escapeKey), enter(juce::KeyPress::returnKey);

    rig.start();
    ASSERT_TRUE(keys::takeFocus(rig.field()));
    rig.field().setText("no keys");
    keys::deliver(rig.field(), enter);
    rig.settle();
    ASSERT_TRUE(rig.offerShown());
    EXPECT_TRUE(rig.field().hasKeyboardFocus(true)) << "the caret stays in the field when the offer lands";

    rig.field().setText("dar");
    keys::deliver(rig.field(), escape);
    rig.settle();
    EXPECT_FALSE(rig.offerShown()) << "first the offer";
    EXPECT_TRUE(rig.field().hasKeyboardFocus(true));

    keys::deliver(rig.field(), escape);
    rig.settle();
    EXPECT_FALSE(rig.field().hasKeyboardFocus(true)) << "then the field";
    EXPECT_EQ(rig.field().getText(), juce::String("dar")) << "with its text kept";
    EXPECT_EQ(rig.session()->phase, Phase::building);
    EXPECT_TRUE(rig.provider->cancelled.empty());

    keys::deliver(*rig.chat, escape);
    rig.settle();
    EXPECT_EQ(rig.session()->phase, Phase::failed) << "only then the build";
    EXPECT_TRUE(rig.session()->cancelled);
}

TEST_F(AIChatComponentTest, SteerCancelDuringAChangeClosesBothStreamsAndNamesEveryUse) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.chat->simulateCancelClick();
    rig.settle();
    const auto& cancelled = rig.provider->cancelled;
    EXPECT_NE(std::find(cancelled.begin(), cancelled.end(), 9u), cancelled.end());
    EXPECT_NE(std::find(cancelled.begin(), cancelled.end(), rig.stream().id), cancelled.end());
    EXPECT_EQ(rig.session()->phase, Phase::failed);
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b2", "b1"})) << "the change first";
    EXPECT_EQ(rig.buildCard()->progressText(), juce::String("Stopping the build..."));
    rig.provider->answerCancel(0, R"({"charged":1})");
    EXPECT_EQ(rig.buildCard()->progressText(), juce::String("Stopping the build...")) << "one reply is still to come";
    rig.provider->answerCancel(1, R"({"charged":3})");
    rig.settle();
    EXPECT_EQ(rig.buildCard()->progressText(), juce::String("This build used 4 uses."));
    EXPECT_FALSE(rig.offerShown());
    EXPECT_FALSE(rig.chat->isWaiting());
    EXPECT_TRUE(rig.tracks().isEmpty());
}

TEST_F(AIChatComponentTest, SteerCancelAfterTheFirstSongLandedKeepsThatSong) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.deliverFirst();
    rig.chat->simulateCancelClick();
    rig.settle();
    EXPECT_EQ(rig.session()->phase, Phase::built);
    EXPECT_EQ(rig.tracks(), kFirst);
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b2"}));
    EXPECT_EQ(rig.session()->notice, juce::String("The change was stopped. Stopping the build..."));
    rig.provider->answerCancel(0, R"({"charged":1})");
    rig.settle();
    EXPECT_EQ(rig.session()->notice, juce::String("The change was stopped. It used 1 use."));
    EXPECT_FALSE(rig.chat->isWaiting());
}

TEST_F(AIChatComponentTest, SteerCancellingAFreeChangeSaysNothingAboutUses) {
    SteerRig rig;
    rig.provider->changeAnswer = changeAnswer("c1", 0);
    rig.start();
    rig.change("remove the keys");
    rig.deliverFirst();
    rig.chat->simulateCancelClick();
    rig.settle();
    EXPECT_EQ(rig.session()->notice, juce::String("The change was stopped."));
}

// The song finishes while the server still works the change out: the offer lands on the finished card.
TEST_F(AIChatComponentTest, SteerASongThatFinishesBeforeTheOfferArrivesStillGetsIt) {
    SteerRig rig;
    rig.provider->holdChange = true;
    rig.start();
    rig.say("no keys");
    rig.deliverFirst();
    EXPECT_EQ(rig.session()->phase, Phase::built);
    ASSERT_TRUE((bool)rig.provider->heldChange) << "finishing the song does not drop the question";
    ASSERT_TRUE(rig.offerShown());
    synth::AIProvider::AIResponse answer;
    answer.success = true;
    answer.content = changeAnswer();
    std::exchange(rig.provider->heldChange, nullptr)(answer);
    rig.settle();
    EXPECT_FALSE(rig.offer().working);
    rig.press();
    rig.stream().line(rig.steps("b2"));
    rig.deliverChanged();
    EXPECT_EQ(rig.tracks(), kChanged);
    ASSERT_TRUE(rig.host.undo.undo());
    EXPECT_EQ(rig.tracks(), kFirst);
}

TEST_F(AIChatComponentTest, SteerAChangeThatDropsBeforeItStartsSaysWhatItMayHaveCost) {
    SteerRig rig;
    rig.start();
    rig.say("no keys");
    rig.press();
    rig.stream().end(false);
    rig.settle();
    EXPECT_EQ(rig.offer().message, juce::String("The change could not be made. It may have used up to 2 uses. ") +
                                       "The song goes on as planned.");
    EXPECT_TRUE(rig.provider->cancelBodies.empty()) << "a build that never named itself cannot be told";
    EXPECT_EQ(rig.session()->phase, Phase::building);
}

TEST_F(AIChatComponentTest, SteerADroppedChangeIsStoppedOnTheServerAndACancelAfterItNamesOnlyTheSong) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.stream().end(false);
    rig.settle();
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b2"}));
    EXPECT_EQ(rig.offer().message,
              juce::String("The change could not be made. Stopping the build... The song goes on as planned."));
    rig.provider->answerCancel(0, R"({"charged":1})");
    rig.settle();
    EXPECT_EQ(rig.offer().message,
              juce::String("The change could not be made. It used 1 use. The song goes on as planned."));

    rig.chat->simulateCancelClick();
    rig.settle();
    rig.provider->answerCancel(1, R"({"charged":4})");
    rig.settle();
    EXPECT_EQ(rig.buildCard()->progressText(), juce::String("This build used 4 uses."));
}

// The older stream the server ends by itself once the changed song is in: it is closed, not cancelled.
TEST_F(AIChatComponentTest, SteerASongThatArrivesSendsNoCancel) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.deliverChanged();
    rig.endFirstSuperseded();
    EXPECT_EQ(rig.session()->phase, Phase::built);
    EXPECT_TRUE(rig.provider->cancelBodies.empty());
}

TEST_F(AIChatComponentTest, SteerAChangedSongCanBeChangedAgainWhileItBuilds) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.provider->changeAnswer = changeAnswer("c2", 1);
    rig.say("and slower");
    EXPECT_EQ(rig.provider->changeBodies.back()["buildId"].toString(), juce::String("b2")) << "the newest build";
    rig.press();
    ASSERT_EQ(rig.provider->changes.size(), 2u);
    rig.stream().line(rig.steps("b3"));
    rig.endFirstSuperseded();
    rig.provider->changes[0]->line(R"({"type":"superseded"})");
    rig.provider->changes[0]->end();
    rig.settle();
    EXPECT_EQ(rig.session()->phase, Phase::building);
    rig.deliverChanged();
    EXPECT_EQ(rig.tracks(), kChanged);
    EXPECT_EQ(rig.session()->phase, Phase::built);
}

TEST_F(AIChatComponentTest, SteerLeavingInTheMiddleLeavesNothingHanging) {
    enum class Leave { newChat, projectLoads, documentReplaced };
    for (const auto leave : {Leave::newChat, Leave::projectLoads, Leave::documentReplaced}) {
        for (const bool confirmed : {true, false}) {
            SteerRig rig;
            rig.start();
            if (confirmed) {
                rig.change();
            } else {
                rig.provider->holdChange = true;
                rig.say("no keys");
            }
            if (leave == Leave::newChat)
                rig.chat->simulateNewChatForTesting();
            else if (leave == Leave::projectLoads)
                rig.chat->setProjectLoading(true);
            else
                rig.chat->documentReplacing();
            rig.settle();
            const auto what = juce::String((int)leave) + (confirmed ? " confirmed" : " asking");
            EXPECT_FALSE(rig.chat->isWaiting()) << what;
            EXPECT_FALSE((bool)rig.provider->onFinished) << what << ": the first stream is closed";
            if (confirmed)
                EXPECT_FALSE((bool)rig.stream().onFinished) << what << ": and the change's";
            else
                EXPECT_FALSE((bool)rig.provider->heldChange) << what << ": and the question to the server";
            EXPECT_TRUE(rig.tracks().isEmpty()) << what;
        }
    }
}

// The build is paid for and goes on; only changing it needs the account.
TEST_F(AIChatComponentTest, SteerSigningOutClosesTheOfferAndLetsTheSongFinish) {
    SteerRig rig;
    rig.setAccount(synth::AccountState::SignedIn, 0);
    rig.start();
    rig.say("no keys");
    ASSERT_TRUE(rig.offerShown());
    rig.setAccount(synth::AccountState::SignedOut, 0);
    EXPECT_FALSE(rig.offerShown());
    EXPECT_TRUE(rig.field().isReadOnly());
    rig.deliverFirst();
    EXPECT_EQ(rig.tracks(), kFirst);
    EXPECT_EQ(rig.session()->phase, Phase::built);
}

TEST_F(AIChatComponentTest, SteerClosingTheChatDuringAChangeIsSafe) {
    for (const bool confirmed : {true, false}) {
        SteerRig rig;
        rig.start();
        std::shared_ptr<SongProvider::ChangeStream> stream;
        if (confirmed) {
            rig.change();
            stream = rig.provider->changes.back();
        } else {
            rig.provider->holdChange = true;
            rig.say("no keys");
        }
        rig.chat.reset();
        if (stream != nullptr && stream->onLine)
            stream->line(songLine(kChanged));
        rig.settle();
        EXPECT_TRUE(rig.tracks().isEmpty());
    }
}

TEST_F(AIChatComponentTest, SteerAReopenedChatShowsTheChangedSongWithNoOffer) {
    SteerRig rig;
    rig.start();
    rig.change();
    rig.endFirstSuperseded();
    rig.deliverChanged();
    rig.say("anything after this is an ordinary message");
    EXPECT_EQ(rig.provider->changeBodies.size(), 1u) << "a finished song's chat takes ordinary messages";

    const auto saved = synth::LocalHistoryStore::list(rig.historyDir);
    ASSERT_EQ(saved.size(), 1u);
    rig.chat->simulateRestoreConversationForTesting(saved.front().id, false);
    rig.settle();
    synth::BuildStepsCard* card = nullptr;
    for (size_t i = 0; i < rig.chat->getMessageCountForTesting(); ++i)
        if (auto* found = dynamic_cast<synth::BuildStepsCard*>(rig.chat->getSongCardForTesting(i)))
            card = found;
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->titleText(), juce::String("Dark, no keys"));
    EXPECT_FALSE(card->offerShownForTesting());
    EXPECT_FALSE(rig.field().isReadOnly());
}

// The server the ui-verify scenarios talk to: its plan, change, streams and song are ones the app reads and can put in.
TEST_F(AIChatComponentTest, SteerTheScriptedServerPlaysAChangeFromTheMessageToTheSong) {
    for (const juce::String change : {"keys", "free"}) {
        SteerRig rig;
        auto script = std::make_shared<synth::testmode::ScriptedAnswers>();
        script->delayMs = 1;
        script->songStepMs = 40;
        script->songChange = change;
        rig.provider = nullptr;
        rig.service.setProvider(synth::testmode::makeScriptedProvider(script));
        rig.chat->refreshModels();
        rig.send("make me a dark techno song");
        ASSERT_TRUE(synth::test::waitUntil([&rig] { return rig.planCard() != nullptr; }));
        rig.planCard()->pressBuildForTesting();
        ASSERT_TRUE(synth::test::waitUntil([&rig] { return rig.buildCard() != nullptr && !rig.field().isReadOnly(); }));
        rig.say("no keys, darker drop");
        ASSERT_TRUE(synth::test::waitUntil([&rig] { return rig.offerShown() && !rig.offer().working; }));
        EXPECT_EQ(rig.offer().primary.contains("Free"), change == "free") << rig.offer().primary;
        rig.press();
        ASSERT_TRUE(synth::test::waitUntil([&rig] { return rig.session()->phase == Phase::built; }));
        EXPECT_EQ(rig.tracks(), (juce::StringArray{"Kit", "Bass", "Lead"})) << change;
        for (const auto& track : rig.doc.getTracks())
            EXPECT_FALSE(track.clips.empty()) << track.name;
        ASSERT_TRUE(rig.host.undo.undo());
        EXPECT_TRUE(rig.tracks().isEmpty());
    }
}

TEST_F(AIChatComponentTest, SongCancelAReplyAfterBuildAgainLeavesTheNewCardAlone) {
    CancelRig rig;
    rig.start();
    rig.cancel();
    auto* again = dynamic_cast<juce::Button*>(&rig.buildCard()->buildAgainButtonForTesting());
    ASSERT_NE(again, nullptr);
    again->onClick();
    ASSERT_TRUE(
        synth::test::waitUntil([&] { return rig.chat->getLastSongSessionForTesting()->phase == Phase::building; }));
    CancelRig::settle();
    const auto line = rig.uses();
    rig.answer(R"({"charged":2})");
    EXPECT_EQ(rig.uses(), line);
}

TEST_F(AIChatComponentTest, SongCancelLeavingOrClosingBeforeTheReplyIsSafe) {
    for (const bool closing : {false, true}) {
        CancelRig rig;
        rig.start();
        if (closing) {
            rig.chat.reset(); // quitting
        } else {
            rig.chat->simulateNewChatForTesting();
        }
        CancelRig::settle();
        EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b1"})) << (int)closing;
        EXPECT_FALSE(rig.streamOpen()) << (int)closing;
        rig.answer(R"({"charged":2})");
    }
}

TEST_F(AIChatComponentTest, SongCancelThenClosingWhileTheReplyIsPendingIsSafe) {
    CancelRig rig;
    rig.start();
    rig.cancel();
    rig.chat.reset();
    rig.answer(R"({"charged":2})");
    EXPECT_EQ(rig.provider->cancelledBuildIds(), juce::StringArray({"b1"}));
}
