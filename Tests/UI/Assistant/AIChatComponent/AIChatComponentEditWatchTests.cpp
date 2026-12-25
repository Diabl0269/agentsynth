// An edit made while the AI is working (docs/ai/edit-while-thinking.md): which edits count, the note under the thinking
// line, the Recalculate offer with its price, what Apply does meanwhile, and that the offer and the automatic retry
// never both answer one refusal.
//
// An edit made while the AI is working, for a plan whose new part meets music (docs/ai/edit-while-thinking.md): the
// edits that count are those of the place the plan goes to, the note and the choice outlive each other, and a plan that
// waits for the person never applies by itself.
#include "../../../TestWait.h"
#include "AI/Mcp/McpAgentAsk.h"
#include "AI/PlanRejectionReasons.h"
#include "AIChatComponentTestFixture.h"
#include "EditWatchRig.h"
#include "PlaceRowRig.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"

using namespace edit_watch_rig;
using Kind = RecalculateNote::Kind;

namespace {

// Names a module this project never had: refused whatever the user does.
constexpr const char* kNeverFits = R"({"mode":"merge","nodes":[],"connections":[{"src":9001,"dst":9002}]})";

// Everything the chat shows or reads out, for the "no numbers" checks.
juce::String everythingShown(PlanRig& rig) {
    juce::StringArray all;
    std::function<void(juce::Component*)> walk = [&](juce::Component* c) {
        for (auto* child : c->getChildren()) {
            all.add(child->getTitle());
            all.add(child->getDescription());
            if (auto* label = dynamic_cast<juce::Label*>(child))
                all.add(label->getText());
            if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
                all.add(editor->getText());
            walk(child);
        }
    };
    if (auto* list = findMessageList(*rig.chat))
        walk(list);
    for (size_t i = 0; i < rig.chat->getMessageCountForTesting(); ++i)
        all.add(rig.chat->getMessageTextForTesting(i));
    return all.joinIntoString("\n");
}

// Plans for the guard over the engine's messages.
juce::String patch(const juce::String& nodes, const juce::String& rest = R"("connections":[])") {
    return R"({"mode":"merge","nodes":)" + nodes + "," + rest + "}";
}
juce::String ops(const juce::String& list) {
    return R"({"mode":"merge","nodes":[],"connections":[],"timelineOps":)" + list + "}";
}
juce::String clip(const juce::String& body) {
    return ops(R"([{"op":"addTrack","kind":"midi","name":"T"},{"op":"placeClips","track":"T","clips":[)" + body +
               "]}]");
}
juce::String note(const juce::String& body) {
    return clip(R"({"startBeat":0,"lengthBeats":4,"notes":[)" + body + "]}");
}
juce::String repeated(const juce::String& entry, int times) {
    juce::StringArray all;
    for (int i = 0; i < times; ++i)
        all.add(entry.replace("#", juce::String(5000 + i)));
    return "[" + all.joinIntoString(",") + "]";
}

} // namespace

TEST_F(AIChatComponentTest, DeletingWhatTheAnswerChangesOffersToRecalculateWithoutIt) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());

    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::unusable);
    EXPECT_EQ(t.line(), "You deleted Filter while I was working. Recalculate without it?");
    EXPECT_EQ(t.price(), "Free");
    EXPECT_EQ(t.note()->priceForTesting().getTooltip(), "Up to 5 a day are free");
    EXPECT_EQ(t.button("Apply edit plan"), nullptr);
    ASSERT_NE(t.button("Apply is off"), nullptr);
    EXPECT_FALSE(t.button("Apply is off")->isEnabled());
    EXPECT_EQ(t.rig.chat->getMessageTextForTesting(1), "Here is what I would change.");
    EXPECT_FALSE(t.rig.findTitled("Assistant: Here is what I would change.").empty())
        << "VoiceOver speaks of no plan to apply while Apply is off";
    EXPECT_EQ(t.provider->requests.size(), 1u) << "the offer takes the automatic retry's place";
    EXPECT_FALSE(t.rig.chat->isWaiting());
    EXPECT_EQ(plan_rig::countNodesOfType(t.rig.engine.getGraph(), "Filter"), 0) << "nothing was applied";
}

TEST_F(AIChatComponentTest, RecalculateSendsTheSameWordsAgainAndItsAnswerTakesTheCardsPlace) {
    WatchRig t(/*signedIn=*/true);
    t.ask("close the filter a little");
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    const int sentBefore = t.freeUsed();
    t.recalculate();

    ASSERT_EQ(t.provider->requests.size(), 2u);
    EXPECT_TRUE(t.provider->requests[1].contains("close the filter a little"));
    EXPECT_TRUE(t.provider->requests[0].contains("\"Filter\"")) << "the project as it was";
    EXPECT_FALSE(t.marked(0));
    EXPECT_TRUE(t.marked(1)) << "an answer that could not be used is replaced for free";
    EXPECT_EQ(t.freeUsed(), sentBefore + 1);
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::recalculating);
    EXPECT_EQ(t.line(), "Recalculating with your change...");
    EXPECT_EQ(t.messages(), 2u) << "no second request bubble";

    t.answer(R"({"mode":"merge","nodes":[{"id":)" + juce::String(t.osc) +
             R"(,"type":"Oscillator","params":{"level":0.3}}],"connections":[]})");
    EXPECT_EQ(t.messages(), 2u) << "the new card stands where the old one was";
    EXPECT_EQ(t.note(), nullptr);
    EXPECT_NE(t.button("Apply edit plan"), nullptr);
    EXPECT_EQ(t.rig.chat->buildChatExportForTesting()["turns"].getArray()->size(), 1);
}

TEST_F(AIChatComponentTest, ChangingASettingTheAnswerUsesLeavesItUsable) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.filterPlan());

    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::usable);
    EXPECT_EQ(t.line(), "You changed Filter while I was working. Recalculate with your change?");
    EXPECT_EQ(t.price(), "Uses 1") << "the first answer could be used, so a second one is paid";
    EXPECT_EQ(t.provider->requests.size(), 1u);
    t.press("Apply edit plan anyway");
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 1.0);
    EXPECT_NE(t.button("Undo edit plan"), nullptr);
    EXPECT_EQ(t.note(), nullptr) << "applied: nothing left to offer";
}

TEST_F(AIChatComponentTest, RecalculatingAUsableAnswerIsNeverSentAsAFreeRetry) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.filterPlan());
    t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 2u);
    EXPECT_FALSE(t.marked(1));
    EXPECT_EQ(t.freeUsed(), 0);
}

TEST_F(AIChatComponentTest, SeveralChangesAreNamedByTheFirstAndCounted) {
    WatchRig t;
    const int lfo = t.add("LFO");
    t.ask();
    t.turn(t.filter, "cutoff", 5000.0);
    t.turn(t.osc, "level", 0.2);
    t.turn(lfo, "rateHz", 3.0);
    t.answer(R"({"mode":"merge","nodes":[{"id":)" + juce::String(t.filter) +
             R"(,"type":"Filter","params":{"cutoff":800}},{"id":)" + juce::String(t.osc) +
             R"(,"type":"Oscillator","params":{"level":0.5}},{"id":)" + juce::String(lfo) +
             R"(,"type":"LFO","params":{"rateHz":1}}],"connections":[]})");
    EXPECT_TRUE(t.line().contains(" and 2 more while I was working. Recalculate with your changes?")) << t.line();
}

TEST_F(AIChatComponentTest, WhatTheAnswerDoesNotUseMakesNoOffer) {
    // A moved card, a module the plan does not name, and a change that was put back.
    const std::vector<std::function<void(WatchRig&)>> edits = {
        [](WatchRig& t) { t.moveCard(t.filter); },
        [](WatchRig& t) { t.turn(t.osc, "level", 0.2); },
        [](WatchRig& t) {
            t.turn(t.filter, "cutoff", 5000.0);
            t.turn(t.filter, "cutoff", 2000.0);
        },
        [](WatchRig& t) {
            t.turn(t.filter, "cutoff", 5000.0);
            ASSERT_TRUE(t.rig.host.undo.undo());
        },
    };
    for (size_t i = 0; i < edits.size(); ++i) {
        SCOPED_TRACE((int)i);
        WatchRig t;
        t.ask();
        edits[i](t);
        t.answer(t.filterPlan());
        EXPECT_EQ(t.note(), nullptr) << t.line();
        EXPECT_NE(t.button("Apply edit plan"), nullptr);
        t.press("Apply edit plan");
        EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 1.0);
    }
}

TEST_F(AIChatComponentTest, AnEditBetweenTheAnswerAndApplyIsAskedAboutBeforeItIsOverwritten) {
    WatchRig t;
    t.ask();
    t.answer(t.filterPlan());
    ASSERT_EQ(t.note(), nullptr);
    t.turn(t.filter, "cutoff", 5000.0);
    t.press("Apply edit plan");
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 5000.0, 5.0) << "the first press applies nothing";
    EXPECT_EQ(t.line(), "You changed Filter after this answer. Recalculate with your change?");
    t.press("Apply edit plan anyway");
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 1.0);
}

TEST_F(AIChatComponentTest, DeletingTheModuleAfterTheAnswerTurnsApplyOff) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.answer(t.filterPlan());
    t.deleteModule(t.filter);
    t.press("Apply edit plan");
    EXPECT_EQ(t.line(), "You deleted Filter after this answer. Recalculate without it?");
    EXPECT_FALSE(t.rig.findTitled("Assistant: Here is what I would change.").empty()) << "the bubble's name follows";
    EXPECT_EQ(t.price(), "Free");
    EXPECT_NE(t.button("Apply is off"), nullptr);
    EXPECT_EQ(plan_rig::countNodesOfType(t.rig.engine.getGraph(), "Filter"), 0);
}

TEST_F(AIChatComponentTest, UndoingTheEditTakesTheOfferAway) {
    WatchRig t;
    t.ask();
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    ASSERT_NE(t.button("Apply is off"), nullptr);
    ASSERT_TRUE(t.rig.host.undo.undo());
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.button("Apply edit plan") != nullptr; }));
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.note() == nullptr; }));
    EXPECT_FALSE(
        t.rig.findTitled("Assistant: Here is what I would change.. Includes an edit plan you can apply").empty());
    t.press("Apply edit plan");
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 1.0);
}

TEST_F(AIChatComponentTest, ARefusalTheUserDidNotCauseKeepsTheAutomaticRetryAndMakesNoOffer) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.turn(t.osc, "level", 0.2); // an edit, but not why the plan is refused
    t.answer(kNeverFits);
    ASSERT_EQ(t.provider->requests.size(), 2u);
    EXPECT_TRUE(t.marked(1));
    EXPECT_EQ(t.freeUsed(), 1) << "the automatic retry comes out of the same daily allowance";
    EXPECT_EQ(t.note(), nullptr);
    EXPECT_EQ(t.rig.chat->getMessageTextForTesting(1), "I couldn't make changes that fit this project.");
    t.answer(kNeverFits);
    EXPECT_EQ(t.provider->requests.size(), 2u);
    EXPECT_EQ(t.note(), nullptr);
}

TEST_F(AIChatComponentTest, AnEditDuringTheAutomaticRetryOffersInsteadOfAThirdRequest) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.answer(kNeverFits);
    ASSERT_EQ(t.provider->requests.size(), 2u);
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    EXPECT_EQ(t.line(), "You deleted Filter while I was working. Recalculate without it?");
    EXPECT_EQ(t.provider->requests.size(), 2u);
}

TEST_F(AIChatComponentTest, ThePriceIsTrueForEveryAccount) {
    {
        WatchRig signedOut;
        signedOut.ask();
        signedOut.deleteModule(signedOut.filter);
        signedOut.answer(signedOut.filterPlan());
        EXPECT_EQ(signedOut.price(), "Uses 1") << "a trial request always counts";
    }
    {
        WatchRig local(/*signedIn=*/false, /*hosted=*/false);
        local.ask();
        local.deleteModule(local.filter);
        local.answer(local.filterPlan());
        ASSERT_NE(local.note(), nullptr);
        EXPECT_EQ(local.price(), "") << "a local model costs nothing";
    }
    WatchRig used(/*signedIn=*/true);
    used.useFree(4);
    used.ask();
    used.deleteModule(used.filter);
    used.answer(used.filterPlan());
    EXPECT_EQ(used.price(), "Free") << "the fifth of the day";
    used.recalculate();
    used.answer(used.filterPlan()); // names the Filter that is gone by now: a new module, and nothing was edited
    EXPECT_EQ(used.freeUsed(), 5);
    used.ask("once more");
    used.deleteModule(used.osc);
    used.answer(R"({"mode":"merge","nodes":[{"id":)" + juce::String(used.osc) +
                R"(,"type":"Oscillator","params":{"level":0.5}}],"connections":[]})");
    EXPECT_EQ(used.price(), "Uses 1") << "the day's five are gone";
}

TEST_F(AIChatComponentTest, CancellingARecalculationGivesTheOfferBack) {
    WatchRig t(/*signedIn=*/true);
    t.ask();
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    t.recalculate();
    ASSERT_TRUE(t.rig.chat->isWaiting());
    EXPECT_TRUE(t.rig.chat->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    synth::test::flushMessageQueue(300);
    EXPECT_FALSE(t.rig.chat->isWaiting());
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::unusable);
    EXPECT_NE(t.button("Apply is off"), nullptr);
}

TEST_F(AIChatComponentTest, TheWaitingNoteComesWithTheFirstRealEditOnly) {
    WatchRig t;
    t.ask();
    t.moveCard(t.filter);
    synth::test::flushMessageQueue(1200); // two ticks of the wait's timer
    EXPECT_EQ(t.note(/*waiting=*/true), nullptr) << "moving a card changes nothing the answer uses";
    t.turn(t.filter, "cutoff", 5000.0);
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.note(true) != nullptr; }));
    EXPECT_EQ(t.note(true)->line(),
              "You can keep working. If you change something this answer uses, I may need to recalculate.");
    EXPECT_TRUE(t.rig.chat->isWaiting());
    t.answer(t.filterPlan());
    EXPECT_TRUE(synth::test::waitUntil([&] { return t.note(true) == nullptr; }));
}

TEST_F(AIChatComponentTest, AnAgentsRequestEndsAsFailedWhenTheUserChangedWhatItUses) {
    WatchRig t;
    juce::String refusal;
    const int job = t.rig.chat->agentAskTarget().startAgentAsk("close the filter", refusal);
    ASSERT_GT(job, 0) << refusal;
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.provider->held != nullptr; }));
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.filterPlan());
    const auto result = t.rig.chat->agentAskTarget().agentAskResult(job);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->state, synth::mcp::AgentAskResult::State::failed);
    EXPECT_TRUE(result->text.contains("Filter changed while the AI was working, so nothing was applied"))
        << result->text;
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 5000.0, 5.0);
    EXPECT_NE(t.note(), nullptr) << "the offer is still there for the person";
}

TEST_F(AIChatComponentTest, TheEnginesNumbersAreInTheExportAndNowhereInTheChat) {
    WatchRig t;
    t.ask();
    t.answer(kNeverFits);
    t.answer(kNeverFits);
    const auto shown = everythingShown(t.rig);
    EXPECT_TRUE(
        shown.contains("This plan was not applied: it named a module that isn't in this project. Nothing changed."))
        << shown;
    for (const char* leak : {"9001", "node id", "src", "Patch:"})
        EXPECT_FALSE(shown.contains(leak)) << leak << "\n" << shown;
    EXPECT_TRUE(juce::JSON::toString(t.rig.chat->buildChatExportForTesting()).contains("unknown source node id 9001"));
}

TEST_F(AIChatComponentTest, NoRefusalPutsAnIdAFieldNameOrAPositionInTheChat) {
    WatchRig t(/*signedIn=*/false, /*hosted=*/false);
    auto* filterNode = t.rig.engine.getGraph().getNodeForId(juce::AudioProcessorGraph::NodeID((juce::uint32)t.filter));
    const auto id = juce::String(t.filter), uuid = synth::AIStateMapper::ensureNodeUuid(filterNode);
    for (const auto kind : {synth::TrackKind::Midi, synth::TrackKind::Midi, synth::TrackKind::Automation})
        t.rig.doc.addTrack(kind, kind == synth::TrackKind::Midi ? "Twin" : "Moves");
    const auto lane = [&](const juce::String& points) {
        return ops(R"([{"op":"writeLane","nodeUuid":")" + uuid + R"(","paramId":"cutoff","points":)" + points + "}]");
    };
    const std::vector<juce::String> plans = {
        // The shape of the answer
        "[]",
        "{}",
        R"({"mode":"sideways","nodes":[],"connections":[]})",
        patch("7"),
        patch("[]", R"("connections":7)"),
        patch("[]", R"("connections":[],"modulations":7)"),
        patch("[]", R"("connections":[],"remove":7)"),
        patch("[7]"),
        patch(R"([{"type":"Filter"}])"),
        patch(R"([{"id":"x","type":"Filter"}])"),
        patch(R"([{"id":70}])"),
        patch(R"([{"id":70,"type":7}])"),
        patch(R"([{"id":70,"type":""}])"),
        patch("[]", R"("connections":[7])"),
        patch("[]", R"("connections":[],"modulations":[7])"),
        patch("[]", R"("connections":[],"remove":["x"])"),
        patch("[]", R"("connections":[],"removeModulations":[7])"),
        R"({"timelineOps":7})",
        ops("[]"),
        ops("[7]"),
        ops("[{}]"),
        ops(R"([{"op":"explode"}])"),
        // Modules, settings and cables
        patch(R"([{"id":70,"type":"Theremin"}])"),
        patch(R"([{"id":70,"type":"Filter"},{"id":70,"type":"Filter"}])"),
        patch(R"([{"id":)" + id + R"(,"type":"Oscillator"}])"),
        patch(R"([{"id":70,"type":"Filter","params":{"wobble":1}}])"),
        patch(R"([{"id":70,"type":"Filter","params":{"filterType":"Sideways"}}])"),
        patch(R"([{"id":70,"type":"Filter","params":{"filterType":900}}])"),
        patch(R"([{"id":70,"type":"Filter","params":{"cutoff":"loud"}}])"),
        patch(R"([{"id":70,"type":"Filter","params":{"cutoff":{}}}])"),
        patch("[]", R"("connections":[{"src":9001,"srcPort":0,"dst":)" + id + R"(,"dstPort":0}])"),
        patch("[]", R"("connections":[{"src":)" + id + R"(,"srcPort":0,"dst":9002,"dstPort":0}])"),
        patch("[]", R"("connections":[{"src":)" + id + R"(,"srcPort":0,"dst":)" + id + R"(,"dstPort":0}])"),
        patch(R"([{"id":70,"type":"Filter"}])",
              R"("connections":[{"src":70,"srcPort":99,"dst":)" + id + R"(,"dstPort":0}])"),
        patch(R"([{"id":70,"type":"LFO"}])",
              R"("connections":[],"modulations":[{"source":9001,"dest":70,"destParam":"rate","amount":1}])"),
        patch(R"([{"id":70,"type":"LFO"}])",
              R"("connections":[],"modulations":[{"source":70,"dest":9002,"destParam":"cutoff","amount":1}])"),
        patch(R"([{"id":70,"type":"LFO"}])",
              R"("connections":[],"modulations":[{"source":70,"dest":)" + id + R"(,"destParam":"nope","amount":1}])"),
        patch(R"([{"id":70,"type":"LFO"}])",
              R"("connections":[],"modulations":[{"source":70,"dest":)" + id + R"(,"destPort":999,"amount":1}])"),
        patch(R"([{"id":70,"type":"LFO"}])",
              R"("connections":[],"modulations":[{"source":70,"dest":)" + id + R"(,"amount":1}])"),
        patch(R"([{"id":70,"type":"LFO"}])",
              R"("connections":[],"modulations":[{"source":70,"dest":70,"destParam":"rate","amount":1}])"),
        patch(repeated(R"({"id":#,"type":"LFO"})", 600)),
        patch("[]", R"("connections":[],"timeline":{})"),
        patch(R"([{"id":900,"type":"Filter"}])", R"("connections":[],"macros":[])"),
        // Tracks
        ops(R"([{"op":"addTrack","kind":"audio","name":"T"}])"),
        ops(R"([{"op":"addTrack","kind":"midi"}])"),
        ops(R"([{"op":"addTrack","kind":"midi","name":""}])"),
        ops(R"([{"op":"addTrack","kind":"midi","name":")" + juce::String::repeatedString("n", 500) + R"("}])"),
        ops(R"([{"op":"addTrack","kind":"midi","name":"T","colour":1}])"),
        ops(R"([{"op":"addInstrumentTrack","name":"T","instrument":"Theremin"}])"),
        ops(R"([{"op":"addInstrumentTrack","name":"T","instrument":"Oscillator","shape":1}])"),
        ops(R"([{"op":"addInstrumentTrack","name":"T","instrument":"Oscillator","instrumentParams":{"nope":1}}])"),
        ops(R"([{"op":"addInstrumentTrack","name":"Twin","instrument":"Oscillator"}])"),
        ops(R"([{"op":"addInstrumentTrack","name":"T","instrument":"Oscillator","instrumentId":)" + id + "}]"),
        ops(repeated(R"({"op":"addTrack","kind":"midi","name":"T#"})", 200)),
        ops(repeated(R"({"op":"addTrack","kind":"midi","name":"T#"})", 1200)),
        ops(R"([{"op":"placeClips","track":"Nobody","clips":[{"startBeat":0,"lengthBeats":4,"notes":[]}]}])"),
        ops(R"([{"op":"placeClips","track":"Twin","clips":[{"startBeat":0,"lengthBeats":4,"notes":[]}]}])"),
        ops(R"([{"op":"placeClips","track":"Moves","clips":[{"startBeat":0,"lengthBeats":4,"notes":[]}]}])"),
        ops(R"([{"op":"placeClips","track":{"index":99},"clips":[{"startBeat":0,"lengthBeats":4,"notes":[]}]}])"),
        ops(R"([{"op":"placeClips","track":{"index":0},"clips":[]}])"),
        // Clips and notes
        clip("7"),
        clip(R"({"startBeat":"x","lengthBeats":4,"notes":[]})"),
        clip(R"({"startBeat":-4,"lengthBeats":4,"notes":[]})"),
        clip(R"({"startBeat":0,"lengthBeats":0,"notes":[]})"),
        clip(R"({"startBeat":0,"lengthBeats":4,"notes":7})"),
        clip(R"({"startBeat":0,"lengthBeats":4,"asset":"x"})"),
        note("7"),
        note(R"({"startBeat":0,"lengthBeats":1,"pitch":300})"),
        note(R"({"startBeat":0,"lengthBeats":1,"pitch":60,"velocity":900})"),
        note(R"({"startBeat":0,"lengthBeats":1,"pitch":60,"wobble":1})"),
        note(R"({"startBeat":-1,"lengthBeats":1,"pitch":60})"),
        ops(R"([{"op":"placeMidiClip","track":{"index":0},"startBeat":0,"midBase64":"%%%"}])"),
        ops(R"([{"op":"placeMidiClip","track":{"index":0},"startBeat":0,"midBase64":"AAAA"}])"),
        ops(R"([{"op":"clearRange","tracks":["Nobody"],"startBeat":0,"endBeat":4}])"),
        ops(R"([{"op":"clearRange","tracks":["Moves"],"startBeat":0,"endBeat":4}])"),
        ops(R"([{"op":"clearRange","startBeat":8,"endBeat":4}])"),
        // Lanes, tempo, key, sections, markers
        lane("[]"),
        lane("[7]"),
        lane(R"([{"beat":0,"value":99999999}])"),
        lane(R"([{"beat":-3,"value":400}])"),
        lane(R"([{"beat":0,"value":400,"curve":9}])"),
        lane(R"([{"beat":0,"value":400},{"beat":0,"value":500}])"),
        ops(R"([{"op":"writeLane","nodeUuid":"0b1c2d3e","paramId":"cutoff","points":[{"beat":0,"value":1}]}])"),
        ops(R"([{"op":"writeLane","nodeUuid":")" + uuid + R"(","paramId":"wobble","points":[{"beat":0,"value":1}]}])"),
        ops(R"([{"op":"writeLane","nodeId":9001,"paramId":"cutoff","points":[{"beat":0,"value":1}]}])"),
        ops(R"([{"op":"setTempo","bpm":9000}])"),
        ops(R"([{"op":"setTempo"}])"),
        ops(R"([{"op":"setSongKey","root":"H","scale":"nope"}])"),
        ops(R"([{"op":"makeSection","name":"","startBeat":0,"endBeat":4}])"),
        ops(R"([{"op":"makeSection","name":"A","startBeat":8,"endBeat":4}])"),
        ops(R"([{"op":"placeSection","name":"Nobody","beat":4}])"),
        ops(R"([{"op":"addMarker","name":"","beat":0}])"),
    };

    const auto reasons = synth::planrejection::plainReasons();
    int refused = 0;
    for (const auto& json : plans) {
        const auto result = t.rig.service.previewProjectEdit(juce::JSON::parse(json));
        if (result.ok)
            continue; // the engine repairs or skips some details; what it lets through has no message
        ++refused;
        const auto plain = synth::planrejection::plainReason(result.message);
        EXPECT_TRUE(reasons.contains(plain)) << result.message;
        EXPECT_NE(plain, juce::String(synth::planrejection::kGeneric)) << "no rule for: " << result.message;
        if (!json.startsWith(R"({"mode":"merge")"))
            continue; // an answer in no plan's shape is shown as text and has no card
        if (json.contains(R"("addInstrumentTrack","name":"Twin")"))
            continue; // the card numbers a new track's taken name (docs/ai/plan-placement.md), so it refuses nothing
        t.rig.chat->showAssistantAnswerForTesting(json, 5);
        synth::test::flushMessageQueue(20);
        EXPECT_NE(t.button("Apply is off"), nullptr) << result.message;
        const auto shown = everythingShown(t.rig);
        EXPECT_TRUE(shown.contains("This plan was not applied: " + plain + ". Nothing changed.")) << shown;
        EXPECT_FALSE(shown.contains(result.message)) << shown;
        t.rig.chat->simulateNewChatForTesting();
    }
    EXPECT_GE(refused, 60) << "the plans above must really be refused for this to guard anything";
}

using namespace place_row_rig;

namespace {

// Drums play bars 5-8, and the answers put a drum part there.
struct PlacedRig : WatchRig {
    PlacedRig() {
        setAutoApply(rig.props, false);
        const auto first = rig.service.applyProjectEdit(juce::JSON::parse(drumPlan(16, 16, 36)));
        EXPECT_TRUE(first.ok) << first.message;
    }
    ~PlacedRig() { setAutoApply(rig.props, false); }

    // A drum part in bars 5-8 and the Filter closed, in one plan.
    juce::String bothPlan() const {
        const auto ops = drumPlan(16, 16, 50).fromFirstOccurrenceOf(R"("timelineOps":)", true, false);
        return filterPlan().dropLastCharacters(1) + "," + ops;
    }
    void addToDrums() {
        const auto added = rig.service.applyProjectEdit(juce::JSON::parse(drumPlan(64, 16, 40, false)));
        ASSERT_TRUE(added.ok) << added.message;
    }
    void deleteDrums() {
        edit([&] {
            for (const auto& track : rig.doc.getTracks())
                if (track.name == "Drums") {
                    rig.doc.removeTrack(track.id);
                    return;
                }
        });
    }
    synth::PlaceRow& row() { return *lastRow(*rig.chat); }
    juce::String drums() { return musicOf(rig.doc, "Drums"); }
    // What the newest card says the plan does.
    juce::String cardText() {
        juce::String text;
        for (auto* c : allOf<juce::Component>(*rig.chat))
            if (c->getComponentID() == "planPreviewText")
                text = c->getDescription();
        return text;
    }
};

const juce::String kReplaces = "Clears bars 5-8 on Drums, then puts the new part there";
const juce::String kMerges = "New notes play together with yours on Drums, with your sound";
const juce::String kSecondTrack = "A second track Drums 2 will be added";

} // namespace

TEST_F(AIChatComponentTest, APlanThatUsesWhatTheUserChangedDoesNotApplyByItself) {
    for (const bool edited : {false, true}) {
        PlacedRig t;
        setAutoApply(t.rig.props, true);
        t.ask();
        if (edited)
            t.turn(t.filter, "cutoff", 5000.0);
        t.answer(t.filterPlan());
        EXPECT_NEAR(param(t.node(t.filter), "cutoff"), edited ? 5000.0 : 800.0, 2.0);
        EXPECT_EQ(t.note() != nullptr, edited);
        EXPECT_EQ(t.button("Undo edit plan") != nullptr, !edited) << "without the edit the setting applies it";
        if (edited)
            EXPECT_NE(t.button("Apply edit plan anyway"), nullptr) << "the plan waits for the person";
    }
}

TEST_F(AIChatComponentTest, OnlyTheTrackThePlanGoesToCounts) {
    PlacedRig t;
    t.ask("write a drum part");
    t.addToDrums();
    t.answer(drumPlan(16, 16, 50));
    ASSERT_TRUE(asks(*t.rig.chat));
    EXPECT_EQ(t.row().lineText(), kSecondTrack);
    EXPECT_EQ(t.note(), nullptr) << "a second track leaves the edited Drums alone";

    pickByKeys(t.row(), 1);
    ASSERT_NE(t.note(), nullptr) << "Replace writes over the track that was edited";
    EXPECT_EQ(t.line(), "You changed Drums while I was working. Recalculate with your change?");
    EXPECT_NE(t.button("Apply edit plan anyway"), nullptr);
    pickByKeys(t.row(), 1);
    ASSERT_NE(t.note(), nullptr) << "and Merge adds to it";

    pickByKeys(t.row(), -2);
    synth::test::flushMessageQueue(400);
    EXPECT_EQ(t.note(), nullptr);
    EXPECT_NE(t.button("Apply edit plan"), nullptr);
    EXPECT_EQ(t.provider->requests.size(), 1u) << "no choice asks the AI again";
}

TEST_F(AIChatComponentTest, ChangingThePlaceKeepsTheOffer) {
    PlacedRig t;
    t.ask("write a drum part and close the filter");
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.bothPlan());
    const juce::String line = "You changed Filter while I was working. Recalculate with your change?";
    ASSERT_EQ(t.line(), line);
    for (const auto& place : {kReplaces, kMerges}) {
        pickByKeys(t.row(), 1);
        EXPECT_EQ(t.row().lineText(), place);
        EXPECT_EQ(t.line(), line);
    }
    t.press("Apply edit plan anyway");
    EXPECT_EQ(t.drums(), "16:36 16:50") << "applied in the place that was picked";
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 2.0);
}

TEST_F(AIChatComponentTest, AnAnswerThatCannotBeUsedNamesBarsAndCanStillBeMoved) {
    PlacedRig t;
    t.ask("write a drum part and close the filter");
    t.deleteModule(t.filter);
    t.answer(t.bothPlan());
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::unusable);
    for (int i = 0; i < 2; ++i) {
        EXPECT_TRUE(t.cardText().contains("bars 5-8")) << t.cardText();
        EXPECT_FALSE(t.cardText().contains("16-32")) << t.cardText();
        EXPECT_EQ(t.line(), "You deleted Filter while I was working. Recalculate without it?");
        EXPECT_NE(t.button("Apply is off"), nullptr);
        pickByKeys(t.row(), 1);
        EXPECT_EQ(t.row().lineText(), i == 0 ? kReplaces : kMerges);
    }
    EXPECT_EQ(t.drums(), "16:36");
}

TEST_F(AIChatComponentTest, RecalculatingKeepsThePlaceThatWasPicked) {
    const std::vector<std::pair<bool, bool>> cases = {{false, false}, {true, false}, {true, true}};
    for (const auto& [picked, fails] : cases) {
        PlacedRig t;
        t.ask("write a drum part and close the filter");
        t.turn(t.filter, "cutoff", 5000.0);
        t.answer(t.bothPlan());
        if (picked)
            pickByKeys(t.row(), 1);
        t.recalculate();
        ASSERT_EQ(t.provider->requests.size(), 2u);
        if (fails) { // Try again recalculates the same card, place and all
            synth::AIProvider::AIResponse none;
            none.error.kind = synth::AIProvider::AIErrorKind::Timeout;
            std::exchange(t.provider->held, nullptr)(none);
            synth::test::flushMessageQueue(300);
            auto* notice = t.rig.chat->noticeViewForTesting(t.messages() - 1);
            ASSERT_NE(notice, nullptr);
            notice->primaryButtonForTesting().triggerClick();
            synth::test::flushMessageQueue(300);
            ASSERT_EQ(t.provider->requests.size(), 3u);
        }
        EXPECT_FALSE(asks(*t.rig.chat)) << "nothing to pick while the answer is on its way";
        t.answer(t.bothPlan());
        ASSERT_TRUE(asks(*t.rig.chat));
        EXPECT_EQ(t.row().lineText(), picked ? kReplaces : kSecondTrack);
        EXPECT_EQ(t.note(), nullptr);
    }
}

TEST_F(AIChatComponentTest, ARecalculatedAnswerWithNothingInItsWayAsksNothing) {
    PlacedRig t;
    t.ask("write a drum part and close the filter");
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.bothPlan());
    pickByKeys(t.row(), 1);
    t.deleteDrums();
    t.recalculate();
    if (t.provider->requests.size() ==
        1u) // the offer names the deleted track too now, so it is shown before it is sent
        t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 2u);
    t.answer(t.bothPlan());
    EXPECT_FALSE(asks(*t.rig.chat));
    t.press("Apply edit plan");
    EXPECT_EQ(t.drums(), "16:50");
}

// The answer takes the place of a card with a later request under it, which asked for something else.
TEST_F(AIChatComponentTest, ARecalculatedAnswerIsPlacedByItsOwnRequestsWords) {
    PlacedRig t;
    t.ask("replace my drums and close the filter");
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.bothPlan());
    ASSERT_EQ(t.row().lineText(), kReplaces);
    t.ask("layer something on top of my drums");
    t.answer("Sure, what kind of sound?");
    t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 3u);
    t.answer(t.bothPlan());
    ASSERT_TRUE(asks(*t.rig.chat));
    EXPECT_EQ(t.row().lineText(), kReplaces);
}

// "Merge into Drums" with Drums gone would otherwise make a new track without a word.
TEST_F(AIChatComponentTest, DeletingTheTrackThePlanMergesIntoIsAskedAboutAtApply) {
    PlacedRig t;
    t.ask("write a drum part");
    t.answer(drumPlan(16, 16, 50));
    pickByKeys(t.row(), 2);
    t.deleteDrums();
    t.press("Apply edit plan");
    EXPECT_EQ(t.drums(), "no track") << "nothing was applied";
    EXPECT_EQ(t.line(), "You deleted Drums after this answer. Recalculate without it?");
    t.press("Apply edit plan anyway");
    EXPECT_EQ(t.drums(), "16:50");
}
