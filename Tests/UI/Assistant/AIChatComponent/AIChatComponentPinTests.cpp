// AIChatComponentPinTests.cpp -- what the user adds to the chat stays pinned (docs/ai/chat-pins.md): pins
// through a selection change and a Send, both values of "Keep added context after sending", one chip per thing, the
// same thing pinned and selected, delete and undo, a new chat and a new project, removing by key, the cap, a pinned
// project never turning a question into an edit, and a timeline clip dragged onto the chat's field.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/KeyboardSweepShell.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AIChatComponentTestFixture.h"
#include "MainComponent/MainComponentAISelection.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/SelectionSentLine.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"

namespace {

using synth::AIChatComponent;
namespace sc = synth::selectionctx;

sc::Part pin(const juce::String& name, const juce::String& id) {
    auto part = *sc::pinnedPart(name);
    part.id = id;
    return part;
}

// Two selected cards as the app reads them: one part, each card with its own id.
sc::Snapshot twoCards() {
    auto part = *sc::cardsPart({"Filter", "Reverb"});
    part.items = {{sc::Kind::cards, "Filter", 0, {}, "node:a"}, {sc::Kind::cards, "Reverb", 0, {}, "node:b"}};
    sc::Snapshot now;
    sc::add(now, part);
    return now;
}

struct PinRig : plan_rig::PlanRig {
    explicit PinRig(bool hosted = true)
        : PlanRig(hosted) {
        provider->answer = "Sure.";
        chat->setSelectionProvider([this] { return selected; });
        keep(true);
    }
    AIChatComponent::SelectionChips& chips() { return chat->selectionForTesting(); }
    void keep(bool on) { props.getUserSettings()->setValue(synth::kKeepAddedContextSettingKey, on); }
    void select(const sc::Snapshot& snapshot) {
        selected = snapshot;
        chips().poll();
    }
    void typeAndSend(const juce::String& text) {
        chat->getInputFieldForTesting().setText(text);
        chat->triggerSend();
        synth::test::waitUntil([&] { return !chat->isWaiting(); });
    }
    const sc::Snapshot& sent() { return *chat->wordRepliesForTesting().messagesForTesting()[0].selection; }
    sc::Snapshot selected;
};

} // namespace

TEST_F(AIChatComponentTest, TwoPinsStayThroughASelectionChangeAndASend) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    rig.chat->askAboutSelection({pin("Cutoff on Filter", "card:1:cutoff"), pin("Fader on Bass", "strip:2:fader")});
    ASSERT_EQ(rig.chips().chipRow->count(), 2) << "one chip per pinned thing";
    EXPECT_EQ(rig.chips().chipRow->chip(0).getTitle(), "Pinned: About: Cutoff on Filter");
    rig.select(twoCards());
    EXPECT_EQ(rig.chips().chipTexts(), "About: Cutoff on Filter | About: Fader on Bass | Selected: Filter, Reverb");
    EXPECT_EQ(rig.chips().chipRow->chip(2).getTitle(), "Selected: Filter, Reverb");

    rig.typeAndSend("make it brighter");
    EXPECT_EQ(rig.chips().chipTexts(), "About: Cutoff on Filter | About: Fader on Bass")
        << "the pins stay, the selection chip leaves";
    ASSERT_EQ(rig.sent().parts.size(), 3u) << "the message keeps what it was sent with";
    rig.typeAndSend("and louder");
    EXPECT_EQ(rig.chips().chipRow->count(), 2);
}

TEST_F(AIChatComponentTest, WithTheSettingOffPinsLeaveWithTheMessageAndNoSelectedChipTakesTheirPlace) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    rig.keep(false);
    rig.select(twoCards());
    rig.chat->askAboutSelection({twoCards().parts[0].items[0]});
    rig.typeAndSend("make it brighter");
    EXPECT_EQ(rig.chips().chipRow->count(), 0);
    rig.chips().poll();
    EXPECT_EQ(rig.chips().chipRow->count(), 0) << "the still selected card does not come back dashed";
    ASSERT_EQ(rig.sent().parts.size(), 2u) << "the pinned card once, and the rest of the selection";
    EXPECT_EQ(rig.sent().parts[1].full, "Reverb");
}

TEST_F(AIChatComponentTest, AThingPinnedAndSelectedShowsOnlyThePinnedChipAndRemovingItAddsNoSelectedOne) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    rig.select(twoCards());
    rig.chat->askAboutSelection({twoCards().parts[0].items[0]});
    EXPECT_EQ(rig.chips().chipTexts(), "Card: Filter | Selected: Reverb");
    rig.chips().remove(0);
    EXPECT_EQ(rig.chips().chipTexts(), "Selected: Reverb") << "what was unpinned does not reappear";
    rig.select({});
    rig.select(twoCards());
    EXPECT_EQ(rig.chips().chipTexts(), "Selected: Filter, Reverb") << "selected afresh, it shows again";
}

TEST_F(AIChatComponentTest, BackspaceOnAPinnedChipRemovesOnlyItAndTheKeysMoveToTheNext) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    rig.chat->askAboutSelection({pin("A", "card:1:a"), pin("B", "card:2:b"), pin("C", "card:3:c")});
    auto& row = *rig.chips().chipRow;
    auto& chip = row.chip(1);
    synth::ChipRemoveKeys keys([&] { row.onRemove(1); });
    ASSERT_TRUE(keys.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey), &chip));
    EXPECT_EQ(rig.chips().chipTexts(), "About: A | About: C");
    rig.chips().poll();
    EXPECT_EQ(rig.chips().pinTexts(), "About: A|About: C");
}

TEST_F(AIChatComponentTest, AtMostEightThingsArePinnedAndANewChatClearsThem) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    std::vector<sc::Part> many;
    for (int i = 0; i < 10; ++i)
        many.push_back(pin("P" + juce::String(i), "card:" + juce::String(i) + ":x"));
    rig.chat->askAboutSelection(many);
    EXPECT_EQ(rig.chips().chipRow->count(), 8);
    rig.chips().clear();
    EXPECT_EQ(rig.chips().chipRow->count(), 0);
    EXPECT_EQ(rig.chips().pinTexts(), "");
}

TEST_F(AIChatComponentTest, ANinthPinIsRefusedWithANoticeAndTheFieldKeepsTheKeys) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    juce::StringArray notices;
    rig.chips().pins.hooks.notify = [&](const juce::String& message) { notices.add(message); };
    std::vector<sc::Part> eight;
    for (int i = 0; i < 8; ++i)
        eight.push_back(pin("P" + juce::String(i), "card:" + juce::String(i) + ":x"));
    rig.chat->askAboutSelection(eight);
    EXPECT_TRUE(notices.isEmpty());
    const int asked = rig.chat->getInputFocusRequestsForTesting();
    EXPECT_FALSE(rig.chips().addPreset("Night Bass", ""));
    ASSERT_EQ(notices.size(), 1);
    EXPECT_EQ(notices[0], "8 things is the most a message can carry. Remove one first.");
    EXPECT_GT(rig.chat->getInputFocusRequestsForTesting(), asked) << "the field still gets the keys";
    EXPECT_EQ(rig.chips().chipRow->count(), 8);
}

TEST_F(AIChatComponentTest, SeveralAddedAtOncePinWhatFitsAndSayItOnce) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    juce::StringArray notices;
    rig.chips().pins.hooks.notify = [&](const juce::String& message) { notices.add(message); };
    std::vector<sc::Part> many;
    for (int i = 0; i < 11; ++i)
        many.push_back(pin("P" + juce::String(i), "card:" + juce::String(i) + ":x"));
    rig.chat->askAboutSelection(many);
    EXPECT_EQ(rig.chips().chipRow->count(), 8);
    EXPECT_EQ(notices.size(), 1);
}

TEST_F(AIChatComponentTest, ADeletedThingsPinGivesUpItsPlaceWhenTheMessageIsFull) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    juce::StringArray notices, gone;
    rig.chips().pins.hooks.notify = [&](const juce::String& message) { notices.add(message); };
    rig.chips().pins.hooks.resolve = [&](const sc::Part& part) {
        return gone.contains(part.id) ? std::nullopt : std::optional<sc::Part>(part);
    };
    std::vector<sc::Part> eight;
    for (int i = 0; i < 8; ++i)
        eight.push_back(pin("P" + juce::String(i), "card:" + juce::String(i) + ":x"));
    rig.chat->askAboutSelection(eight);
    gone.add("card:2:x");
    gone.add("card:5:x");
    rig.chips().poll();
    rig.chat->askAboutSelection({pin("New", "card:9:x")});
    EXPECT_TRUE(notices.isEmpty());
    gone.clear();
    rig.chips().poll();
    EXPECT_EQ(rig.chips().pinTexts(),
              "About: P0|About: P1|About: P3|About: P4|About: P5|About: P6|About: P7|About: New")
        << "the oldest deleted one was let go, the other comes back with its undo";
}

TEST_F(AIChatComponentTest, ASentMessageNamesWhatItWasSentWith) {
    sc::Snapshot sent;
    sc::add(sent, sc::tracksPart({"Bass"}));
    synth::SelectionSentLine line(sent);
    EXPECT_EQ(line.text(), "With: Track: Bass");
}

TEST_F(AIChatComponentTest, APinnedProjectSendsAnEditAsAnEditAndAQuestionAsAQuestion) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    for (const bool hosted : {false, true}) {
        PinRig rig(hosted);
        ASSERT_TRUE(rig.chips().addWholeProject());
        rig.typeAndSend("add a filter");
        EXPECT_EQ(rig.chips().pinTexts(), "Whole project") << "still pinned";
        const auto edits = rig.provider->lastSchema.isObject() || rig.provider->capabilityCalls > 0;
        EXPECT_TRUE(edits) << "an edit, hosted " << (int)hosted;
        rig.provider->lastSchema = juce::var();
        const int calls = rig.provider->capabilityCalls;
        rig.typeAndSend("what is this?");
        EXPECT_FALSE(rig.provider->lastSchema.isObject()) << "a question is answered as one, hosted " << (int)hosted;
        if (!hosted)
            EXPECT_EQ(rig.provider->capabilityCalls, calls);
    }
}

namespace {

class PinsInTheApp : public synth::test::keyboard_sweep::KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ == nullptr)
            return;
        ASSERT_TRUE(mc_->setMainViewForTest(synth::ui::BottomDockComponent::Tab::Timeline));
        mc_->getAiChatComponent().setVisible(true);
        mc_->resized();
        auto& doc = mc_->getTimelineDoc();
        track = doc.addTrack(synth::TrackKind::Midi, "Keys");
        first = doc.addClip(track, 0.0, 4.0, "Intro");
        second = doc.addClip(track, 8.0, 4.0, "Verse");
        synth::test::flushMessageQueue();
    }
    AIChatComponent::SelectionChips& chips() { return mc_->getAiChatComponent().selectionForTesting(); }
    synth::ui::TimelinePanelComponent& timeline() { return mc_->getTimelinePanel(); }
    void askAboutClip(synth::ClipId id) {
        timeline().getClipSelection().setSelection({id});
        synth::ui::asksynthy::ask({sc::Kind::clips, std::nullopt});
        synth::test::flushMessageQueue();
    }
    synth::TrackId track;
    synth::ClipId first, second;
};

} // namespace

TEST_F(PinsInTheApp, EachClipAskedAboutGetsAChipThatFollowsItsNameDeleteAndUndo) {
    askAboutClip(first);
    askAboutClip(second);
    EXPECT_EQ(chips().pinTexts(), "Clip: Intro, bars 1|Clip: Verse, bars 3");
    EXPECT_FALSE(chips().chipTexts().contains("Selected: Verse")) << "pinned and selected: one chip";

    auto& doc = mc_->getTimelineDoc();
    ASSERT_TRUE(doc.setClipName(first, "Opening"));
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "Clip: Opening, bars 1|Clip: Verse, bars 3");

    timeline().getClipSelection().setSelection({first});
    auto& lane = timeline().getClipLaneArea();
    mc_->getUndoManager().beginNewTransaction();
    ASSERT_TRUE(lane.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    ASSERT_EQ(doc.getClip(first), nullptr);
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "Clip: Verse, bars 3") << "a deleted clip loses its chip";
    ASSERT_TRUE(mc_->getUndoManager().undo());
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "Clip: Opening, bars 1|Clip: Verse, bars 3") << "undo brings it back";

    chips().armChips();
    chips().beginRequest();
    ASSERT_FALSE(chips().sentIds().isEmpty());
    mc_->newPatchForTest();
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "") << "another project: nothing stays pinned";
    EXPECT_TRUE(chips().sentIds().isEmpty()) << "nor counts as what the last message was about";
}

TEST_F(PinsInTheApp, ACardPinIsGoneWithItsCardAndBackWithUndo) {
    auto& canvas = mc_->getGraphEditor();
    ASSERT_TRUE(mc_->setMainViewForTest(synth::ui::BottomDockComponent::Tab::Mixer));
    canvas.addModuleAtCanvasPosition("Filter", {60, 60}, nullptr);
    canvas.updateComponents();
    ModuleComponent* card = nullptr;
    for (auto* module : canvas.getModuleComponents())
        if (module->getModule() != nullptr && module->getModule()->getName().contains("Filter"))
            card = module;
    ASSERT_NE(card, nullptr);
    canvas.selectModule(card->getNodeId(), false);
    synth::ui::asksynthy::ask({sc::Kind::cards, std::nullopt});
    EXPECT_EQ(chips().pinTexts(), "Card: Filter");
    mc_->getUndoManager().beginNewTransaction();
    canvas.deleteModule(card);
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "");
    ASSERT_TRUE(mc_->getUndoManager().undo());
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "Card: Filter") << "the card is the same one again";
}

TEST_F(PinsInTheApp, AMixerControlPinFollowsItsTracksName) {
    auto& doc = mc_->getTimelineDoc();
    mc_->simulateAddAudioTrackClick();
    const auto added = doc.getTracks().back().id;
    ASSERT_TRUE(doc.setTrackName(added, "Vocals"));
    const auto snapshot =
        synth::buildMixerSnapshot(mc_->getAudioEngine().getGraph(), doc, mc_->getGraphEditor().getMacros());
    const auto strip = std::find_if(snapshot.columns.begin(), snapshot.columns.end(),
                                    [](const auto& column) { return column.name == "Vocals"; });
    ASSERT_TRUE(strip != snapshot.columns.end());
    const auto on = "strip:" + juce::String(strip->nodeId.uid) + ":";
    mc_->getAiChatComponent().askAboutSelection(
        {pin("Gain on Vocals", on + "gain"), pin("Solo on Vocals", on + "solo")});
    chips().poll();
    ASSERT_EQ(chips().pinTexts(), "About: Gain on Vocals|About: Solo on Vocals");
    ASSERT_TRUE(doc.setTrackName(added, "Choir"));
    chips().poll();
    EXPECT_EQ(chips().pinTexts(), "About: Gain on Choir|About: Solo on Choir");
}

TEST_F(PinsInTheApp, AClipDraggedOntoTheChatFieldIsPinnedAndDoesNotMove) {
    auto& lane = timeline().getClipLaneArea();
    const auto rect = lane.getClipRect(first);
    ASSERT_FALSE(rect.isEmpty());
    auto& field = mc_->getAiChatComponent().getInputFieldForTesting();
    const auto from = rect.getCentre();
    const auto to = lane.getLocalPoint(&field, field.getLocalBounds().getCentre());
    const auto event = [&](juce::Point<int> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
                                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &lane, &lane, juce::Time::getCurrentTime(), from.toFloat(),
                                juce::Time::getCurrentTime(), 1, dragged);
    };
    const bool couldUndo = mc_->getUndoManager().canUndo();
    lane.mouseDown(event(from, false));
    lane.mouseDrag(event(to, true));
    lane.mouseUp(event(to, true));
    EXPECT_EQ(chips().pinTexts(), "Clip: Intro, bars 1");
    EXPECT_EQ(mc_->getTimelineDoc().getClip(first)->startBeat, 0.0) << "pinned, not moved";
    EXPECT_EQ(mc_->getUndoManager().canUndo(), couldUndo) << "no undo step";
}

// The handler is global and holds the chat: it has to be gone once the window that wired it is.
TEST_F(AIChatComponentTest, ARemovedMenuHandlerTakesTheClipDragHandlerWithIt) {
    int calls = 0;
    synth::ui::asksynthy::setClipDragHandler([&calls](std::optional<juce::Point<int>>, bool) { return ++calls > 0; });
    synth::ui::asksynthy::setHandler(nullptr);
    EXPECT_FALSE(synth::ui::asksynthy::clipDrag(juce::Point<int>(), false));
    EXPECT_EQ(calls, 0);
}

TEST_F(PinsInTheApp, ShiftTabReachesTheChipsLeftAndRightWalkThemAndBackspaceTakesOne) {
    askAboutClip(first);
    askAboutClip(second);
    auto& panel = mc_->getAiChatComponent();
    ASSERT_TRUE(panel.getInputFieldForTesting().hasKeyboardFocus(true));
    auto& row = *chips().chipRow;
    const auto focused = [] { return juce::Component::getCurrentlyFocusedComponent(); };
    const auto press = [&](const juce::KeyPress& key) { synth::test::real_keys::deliver(*focused(), key); };
    int presses = 0;
    juce::StringArray visited;
    while (focused() != &row.chip(0) && focused() != &row.chip(1) && presses++ < 8) {
        press(juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0));
        visited.add(focused() != nullptr ? focused()->getTitle() : juce::String("none"));
    }
    ASSERT_TRUE(focused() == &row.chip(0) || focused() == &row.chip(1))
        << "Shift+Tab from the field: " << visited.joinIntoString(", ");
    ASSERT_EQ(focused(), &row.chip(0)) << "the first chip";
    press(juce::KeyPress(juce::KeyPress::rightKey));
    EXPECT_EQ(focused(), &row.chip(1));
    press(juce::KeyPress(juce::KeyPress::leftKey));
    EXPECT_EQ(focused(), &row.chip(0));
    press(juce::KeyPress(juce::KeyPress::backspaceKey));
    EXPECT_EQ(chips().pinTexts(), "Clip: Verse, bars 3");
    EXPECT_EQ(focused(), &row.chip(0)) << "the keys move to the next chip";
    EXPECT_NE(mc_->getTimelineDoc().getClip(first), nullptr) << "no clip was deleted";
    EXPECT_NE(mc_->getTimelineDoc().getClip(second), nullptr) << "no clip was deleted";

    // Up from the field steps back through the row's controls and reaches the chips too.
    panel.getInputFieldForTesting().grabKeyboardFocus();
    for (presses = 0; !row.isParentOf(focused()) && presses < 4; ++presses)
        press(juce::KeyPress(juce::KeyPress::upKey));
    EXPECT_TRUE(row.isParentOf(focused())) << "Up from the field";
}

TEST_F(PinsInTheApp, ACardTheMessageWasAboutIsShownInFullAfterItIsNoLongerSelected) {
    auto& canvas = mc_->getGraphEditor();
    ASSERT_TRUE(mc_->setMainViewForTest(synth::ui::BottomDockComponent::Tab::Mixer));
    canvas.addModuleAtCanvasPosition("Filter", {60, 60}, nullptr);
    canvas.updateComponents();
    ModuleComponent* card = nullptr;
    for (auto* module : canvas.getModuleComponents())
        if (module->getModule() != nullptr && module->getModule()->getName().contains("Filter"))
            card = module;
    ASSERT_NE(card, nullptr);
    canvas.selectModule(card->getNodeId(), false);
    synth::ui::asksynthy::ask({sc::Kind::cards, std::nullopt});
    canvas.clearSelection();
    chips().armChips();
    chips().beginRequest();
    const auto scope = aiScopeNodes(canvas, mc_->getAiChatComponent());
    EXPECT_NE(std::find(scope.begin(), scope.end(), card->getNodeId()), scope.end());
}
