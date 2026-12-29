// AIChatComponentPinTests.cpp -- what the user adds to the chat stays pinned (docs/ai/chat-pins.md): pins
// through a selection change and a Send, both values of "Keep added context after sending", one chip per thing, the
// same thing pinned and selected, delete and undo, a new chat and a new project, removing by key, the cap, a pinned
// project never turning a question into an edit, and a timeline clip dragged onto the chat's field.
//
// It also covers the chip of the control or marker touched last, which follows the user
// (docs/ai/chat-component.md#selection-as-context): presses and keyboard focus in the app window, what replaces and
// clears it, how it hides after a Send or its x, and the one chip it shares with a pinned control.
//
// And that no chip comes or goes in one frame: an added one slides up 8 px while it fades in, a removed one fades
// out before the others glide into the gap, a selected one that is pinned fills where it stands.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/KeyboardSweepShell.h"
#include "../../Layout/ReachSweepPress.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AIChatComponentTestFixture.h"
#include "MainComponent/MainComponentAISelection.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/MacroControlModule.h"
#include "PlanRig.h"
#include "TestMode/TestModeInput.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/ChatChipRow.h"
#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include "UI/Assistant/AIChatComponent/SelectionSentLine.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/OpenedFrom.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UserSettings.h"
#include <gtest/gtest.h>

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
    ASSERT_EQ(rig.chips().chipRow->count(), 1) << "one chip per kind";
    EXPECT_EQ(rig.chips().chipRow->chip(0).getTitle(), "Pinned: 2 controls: Cutoff on Filter, Fader on Bass");
    rig.select(twoCards());
    EXPECT_EQ(rig.chips().chipTexts(), "2 controls: Cutoff on Filter, Fader on Bass | Selected: Filter, Reverb");
    EXPECT_EQ(rig.chips().chipRow->chip(1).getTitle(), "Selected: Filter, Reverb");

    rig.typeAndSend("make it brighter");
    EXPECT_EQ(rig.chips().chipTexts(), "2 controls: Cutoff on Filter, Fader on Bass")
        << "the pins stay, the selection chip leaves";
    ASSERT_EQ(rig.sent().parts.size(), 3u) << "the message keeps what it was sent with";
    rig.typeAndSend("and louder");
    EXPECT_EQ(rig.chips().chipRow->count(), 1);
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

TEST_F(AIChatComponentTest, BackspaceOnAGroupChipRemovesItsWholeKind) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    rig.chat->askAboutSelection({pin("A", "card:1:a"), pin("B", "card:2:b"), *sc::presetPart("Night Bass")});
    auto& row = *rig.chips().chipRow;
    auto& chip = row.chip(0);
    synth::ChipRemoveKeys keys([&] { row.onRemove(0); });
    ASSERT_TRUE(keys.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey), &chip));
    EXPECT_EQ(rig.chips().chipTexts(), "Preset: Night Bass");
    rig.chips().poll();
    EXPECT_EQ(rig.chips().pinTexts(), "Preset: Night Bass");
}

TEST_F(AIChatComponentTest, AtMostEightThingsArePinnedAndANewChatClearsThem) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PinRig rig;
    std::vector<sc::Part> many;
    for (int i = 0; i < 10; ++i)
        many.push_back(pin("P" + juce::String(i), "card:" + juce::String(i) + ":x"));
    rig.chat->askAboutSelection(many);
    EXPECT_EQ(rig.chips().chipRow->itemsOf(0), 8);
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
    EXPECT_EQ(rig.chips().chipRow->itemsOf(0), 8);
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
    EXPECT_EQ(rig.chips().chipRow->itemsOf(0), 8);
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
    const auto made = doc.getTracks().back().name;
    // A boxed channel goes by its macro's name, and renaming the macro renames its track with it.
    const auto rename = [this](const juce::String& from, const juce::String& to) {
        auto& editor = mc_->getGraphEditor();
        for (const auto& macro : editor.getMacros().getAll())
            if (macro.name == from) {
                editor.getMacroController().renameMacro(juce::String(macro.id), to);
                return true;
            }
        return false;
    };
    ASSERT_TRUE(rename(made, "Vocals")) << made;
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
    ASSERT_TRUE(rename("Vocals", "Choir"));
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
    auto& panel = mc_->getAiChatComponent();
    panel.askAboutSelection({*sc::presetPart("Night Bass")}); // another kind, so a second chip
    synth::test::flushMessageQueue();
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
    EXPECT_EQ(chips().pinTexts(), "Preset: Night Bass");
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
    const auto scope = aiScopeNodes(canvas, mc_->getAiChatComponent(), mc_->getTimelineDoc());
    EXPECT_NE(std::find(scope.begin(), scope.end(), card->getNodeId()), scope.end());
}

TEST_F(PinsInTheApp, APinnedClipCountsAsNamingTheSoundItPlays) {
    auto& canvas = mc_->getGraphEditor();
    auto& graph = mc_->getAudioEngine().getGraph();
    const auto add = [&graph](const juce::String& type) {
        auto node = graph.addNode(synth::AIStateMapper::createModule(type));
        synth::AIStateMapper::ensureNodeUuid(node.get());
        return node;
    };
    const auto trackIn = add("Track In"), osc = add("Oscillator");
    constexpr int midi = juce::AudioProcessorGraph::midiChannelIndex;
    ASSERT_TRUE(graph.addConnection({{trackIn->nodeID, midi}, {osc->nodeID, midi}}));
    ASSERT_TRUE(mc_->getTimelineDoc().setTrackBinding(track, trackIn->properties["uuid"].toString()));
    canvas.clearSelection();
    const auto inScope = [&] {
        const auto scope = aiScopeNodes(canvas, mc_->getAiChatComponent(), mc_->getTimelineDoc());
        return std::find(scope.begin(), scope.end(), osc->nodeID) != scope.end();
    };
    EXPECT_FALSE(inScope());
    const auto send = [&] {
        chips().armChips();
        chips().beginRequest();
    };
    askAboutClip(first);
    send();
    ASSERT_TRUE(chips().sentIds().contains(sc::clipKey(first.value)));
    EXPECT_TRUE(inScope()) << "a clip's track";
}

TEST_F(PinsInTheApp, APinnedTrackCountsAsNamingTheSoundItPlays) {
    auto& graph = mc_->getAudioEngine().getGraph();
    auto trackIn = graph.addNode(synth::AIStateMapper::createModule("Track In"));
    auto osc = graph.addNode(synth::AIStateMapper::createModule("Oscillator"));
    synth::AIStateMapper::ensureNodeUuid(trackIn.get());
    synth::AIStateMapper::ensureNodeUuid(osc.get());
    constexpr int midi = juce::AudioProcessorGraph::midiChannelIndex;
    ASSERT_TRUE(graph.addConnection({{trackIn->nodeID, midi}, {osc->nodeID, midi}}));
    ASSERT_TRUE(mc_->getTimelineDoc().setTrackBinding(track, trackIn->properties["uuid"].toString()));
    mc_->getGraphEditor().clearSelection();
    timeline().selectTracks({track}, track);
    synth::ui::asksynthy::ask({sc::Kind::tracks, std::nullopt});
    synth::test::flushMessageQueue();
    chips().armChips();
    chips().beginRequest();
    ASSERT_TRUE(chips().sentIds().contains(sc::trackKey(track.value)));
    const auto scope = aiScopeNodes(mc_->getGraphEditor(), mc_->getAiChatComponent(), mc_->getTimelineDoc());
    EXPECT_NE(std::find(scope.begin(), scope.end(), osc->nodeID), scope.end());
}

namespace {

namespace sc = synth::selectionctx;

struct TouchedRig : plan_rig::PlanRig {
    TouchedRig()
        : PlanRig(true) {
        chat->setSelectionProvider([this] {
            sc::Snapshot now;
            sc::add(now, touched);
            return now;
        });
    }
    synth::AIChatComponent::SelectionChips& chips() { return chat->selectionForTesting(); }
    void touch(const juce::String& label, const juce::String& id) {
        touched = sc::controlPart(label, id);
        chips().poll();
    }
    void sendWords(const juce::String& text) {
        chat->getInputFieldForTesting().setText(text);
        chat->triggerSend();
        synth::test::waitUntil([&] { return !chat->isWaiting(); });
    }
    std::optional<sc::Part> touched;
};

class LastTouchedInTheApp : public synth::test::keyboard_sweep::KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ == nullptr)
            return;
        addFilter({60, 60});
        mc_->getAiChatComponent().setVisible(true);
        synth::test::flushMessageQueue();
    }
    void addFilter(juce::Point<int> at) {
        mc_->getGraphEditor().addModuleAtCanvasPosition("Filter", at, nullptr);
        mc_->getGraphEditor().updateComponents();
    }
    ModuleComponent* filter() {
        for (auto* module : mc_->getGraphEditor().getModuleComponents())
            if (findById(*module, "Resonance") != nullptr)
                return module;
        return nullptr;
    }
    static juce::Slider* knob(ModuleComponent& on, const juce::String& id) {
        return dynamic_cast<juce::Slider*>(findById(on, id));
    }
    void press(juce::Component& on, juce::Point<int> at) {
        juce::String error;
        ASSERT_TRUE(synth::testmode::click(on, at, synth::testmode::Button::left, 1, {}, error)) << error;
        synth::test::flushMessageQueue();
    }
    void press(juce::Component& on) { press(on, on.getLocalBounds().getCentre()); }
    // A press on a card's knob where the user can see it; fails naming what covers it when something does.
    void pressKnob(ModuleComponent& card, juce::Component& knob) {
        mc_->getGraphEditor().centreViewOn(card.getBounds().getCentre().toFloat());
        const auto at = mc_->getLocalPoint(&knob, knob.getLocalBounds().getCentre());
        auto* hit = mc_->getComponentAt(at);
        ASSERT_TRUE(hit != nullptr && (hit == &knob || knob.isParentOf(hit)))
            << "the press at " << at.toString() << " lands on "
            << (hit != nullptr ? synth::test::keyboard_sweep::describe(*hit) : std::string("nothing"));
        press(knob);
    }
    void pressCutoff() {
        auto* card = filter();
        ASSERT_NE(card, nullptr);
        auto* cutoff = knob(*card, "Cutoff");
        ASSERT_NE(cutoff, nullptr);
        pressKnob(*card, *cutoff);
        ASSERT_EQ(touched(), "Control: Cutoff on Filter");
    }
    juce::String touched() {
        auto& chips = mc_->getAiChatComponent().selectionForTesting();
        chips.poll();
        for (const auto& part : chips.shown().parts)
            if (part.kind == sc::Kind::control || part.kind == sc::Kind::marker)
                return sc::chipText(part);
        return {};
    }
    // A point of the canvas with no card or bar over it.
    juce::Point<int> emptySpot() {
        auto& canvas = mc_->getGraphEditor();
        for (int y = canvas.getHeight() - 30; y > 0; y -= 20)
            for (int x = canvas.getWidth() - 30; x > 0; x -= 20)
                if (mc_->getComponentAt(mc_->getLocalPoint(&canvas, juce::Point<int>(x, y))) == &canvas)
                    return {x, y};
        return {};
    }
    const synth::test::reach::IgnoreWindowOrder order_;
};

} // namespace

TEST_F(LastTouchedInTheApp, APressedKnobShowsItsChipAndTheNextOneReplacesIt) {
    pressCutoff();
    auto* resonance = knob(*filter(), "Resonance");
    ASSERT_NE(resonance, nullptr);
    pressKnob(*filter(), *resonance);
    EXPECT_EQ(touched(), "Control: Resonance on Filter") << "one chip that follows, not one per knob";
    press(mc_->getAiChatComponent().getInputFieldForTesting());
    EXPECT_EQ(touched(), "Control: Resonance on Filter") << "the panel is where the user asks about it";
}

TEST_F(LastTouchedInTheApp, AKnobReachedWithTheKeysSetsTheChip) {
    ASSERT_NE(filter(), nullptr);
    auto* resonance = knob(*filter(), "Resonance");
    ASSERT_NE(resonance, nullptr);
    if (!synth::test::real_keys::takeFocus(*resonance))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    synth::test::flushMessageQueue();
    EXPECT_EQ(touched(), "Control: Resonance on Filter");
}

TEST_F(LastTouchedInTheApp, AClickOnTheEmptyCanvasADeletedCardAndANewProjectClearIt) {
    pressCutoff();
    const auto spot = emptySpot();
    ASSERT_NE(spot, juce::Point<int>());
    press(mc_->getGraphEditor(), spot);
    EXPECT_EQ(touched(), "") << "an empty click clears it, as it clears the selected cards";

    pressCutoff();
    mc_->getGraphEditor().getAudioEngine().getGraph().removeNode(filter()->getNodeId());
    mc_->getGraphEditor().updateComponents();
    EXPECT_EQ(touched(), "") << "its card is gone";

    addFilter({60, 60});
    pressCutoff();
    mc_->newPatchForTest();
    addFilter({60, 60});
    EXPECT_EQ(touched(), "") << "nothing touched in the project before names a part of this one";
}

TEST_F(LastTouchedInTheApp, ItOutlivesItsCardAndTakesTheNameTheCardHasNow) {
    pressCutoff();
    const auto node = filter()->getNodeId();
    addFilter({60, 500});
    EXPECT_EQ(touched(), "Control: Cutoff on Filter 1")
        << "two of one title are numbered as the card chips number them";
    auto* graphNode = mc_->getGraphEditor().getAudioEngine().getGraph().getNodeForId(node);
    ASSERT_NE(graphNode, nullptr);
    graphNode->properties.set("displayName", "Dark");
    EXPECT_EQ(touched(), "Control: Cutoff on Dark");
}

TEST_F(LastTouchedInTheApp, AMacrosControllerGoesByTheNameTheUserGaveIt) {
    auto& canvas = mc_->getGraphEditor();
    canvas.addModuleAtCanvasPosition("Macros", {60, 500}, nullptr);
    canvas.updateComponents();
    ModuleComponent* card = nullptr;
    MacroControlModule* bank = nullptr;
    for (auto* module : canvas.getModuleComponents())
        if (auto* found = dynamic_cast<MacroControlModule*>(module->getModule())) {
            card = module;
            bank = found;
        }
    ASSERT_NE(card, nullptr);
    auto* first = knob(*card, "M1");
    ASSERT_NE(first, nullptr);
    bank->setMacroName(0, "Wobble");
    press(*first);
    EXPECT_EQ(touched(), "Control: Wobble on Macros");
    bank->setMacroName(0, "Growl");
    EXPECT_EQ(touched(), "Control: Growl on Macros") << "a rename shows on the chip that is up";
}

TEST_F(LastTouchedInTheApp, AControlOfAWindowACardOpenedNamesThatCard) {
    ASSERT_NE(filter(), nullptr);
    juce::Component content;
    juce::Slider drive;
    juce::TextButton close{"Close"};
    drive.setTitle("Drive");
    content.addAndMakeVisible(drive);
    content.addAndMakeVisible(close);
    using synth::ui::asksynthy::controlLabelAt;
    EXPECT_EQ(controlLabelAt(&drive), "") << "a window nothing opened is no part of the project";
    synth::ui::setOpenedFrom(content, filter());
    EXPECT_EQ(controlLabelAt(&drive), "Drive on Filter");
    EXPECT_EQ(controlLabelAt(&close), "") << "a button that only acts has no value to ask about";
    synth::ui::setOpenedFrom(content, knob(*filter(), "Cutoff"));
    EXPECT_EQ(controlLabelAt(&drive), "Cutoff on Filter") << "a popover of a knob is about that knob";
}

TEST_F(LastTouchedInTheApp, APressedMarkerShowsUntilItIsDeleted) {
    ASSERT_TRUE(mc_->setMainViewForTest(synth::ui::BottomDockComponent::Tab::Timeline));
    mc_->resized();
    auto& doc = mc_->getTimelineDoc();
    const auto id = doc.addMarker(4.0, "Drop", 0xffff8800);
    ASSERT_TRUE(id.isValid());
    synth::test::flushMessageQueue();
    auto& ruler = mc_->getTimelinePanel().getRuler();
    const auto flags = ruler.buildMarkerFlags();
    ASSERT_EQ(flags.size(), 1u);
    press(ruler, flags.front().bounds.getCentre().toInt());
    EXPECT_EQ(touched(), "Marker: Drop, bar 2");
    doc.setMarkerText(id, "Big drop");
    EXPECT_EQ(touched(), "Marker: Big drop, bar 2");
    doc.removeMarker(id);
    EXPECT_EQ(touched(), "");
}

TEST_F(AIChatComponentTest, ASentOrRemovedControlStaysAwayUntilAnotherOneIsTouched) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    TouchedRig rig;
    rig.touch("Cutoff on Filter", "card:1:cutoff");
    ASSERT_EQ(rig.chips().chipTexts(), "Selected: Cutoff on Filter");
    rig.sendWords("why is this dull");
    EXPECT_EQ(rig.chips().chipTexts(), "");
    rig.touch("Cutoff on Dark", "card:1:cutoff");
    EXPECT_EQ(rig.chips().chipTexts(), "") << "a new name is not another control";
    rig.touch("Resonance on Dark", "card:1:res");
    EXPECT_EQ(rig.chips().chipTexts(), "Selected: Resonance on Dark");
    rig.chips().remove(0);
    EXPECT_EQ(rig.chips().chipTexts(), "");
    rig.touch("Cutoff on Dark", "card:1:cutoff");
    EXPECT_EQ(rig.chips().chipTexts(), "Selected: Cutoff on Dark");
}

TEST_F(AIChatComponentTest, APinnedControlHasOneChipAndItsOwnDoesNotTakeOverWhenThePinGoes) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    TouchedRig rig;
    const auto pin = sc::pinnedPart("Cutoff on Filter");
    rig.touch("Cutoff on Filter", "card:1:cutoff");
    rig.chips().toggle(pin, true);
    EXPECT_EQ(rig.chips().chipTexts(), "About: Cutoff on Filter") << "one chip, the kept one";
    rig.chips().toggle(pin, true);
    EXPECT_EQ(rig.chips().chipTexts(), "") << "the second press takes the control off, not back to its other chip";
    rig.chips().toggle(pin, true);
    EXPECT_EQ(rig.chips().chipTexts(), "About: Cutoff on Filter");
    rig.chips().remove(0);
    EXPECT_EQ(rig.chips().chipTexts(), "");

    rig.chat->askAboutSelection({*pin});
    rig.touch("Resonance on Filter", "card:1:res");
    ASSERT_EQ(rig.chips().shown().parts.size(), 2u) << "a pinned control stays while the live one moves on";
    rig.touch("Cutoff on Filter", "card:1:cutoff");
    ASSERT_EQ(rig.chips().chipTexts(), "About: Cutoff on Filter");
    rig.sendWords("why is this dull");
    EXPECT_EQ(rig.chips().chipTexts(), "About: Cutoff on Filter") << "the pin stays, still one chip";
}

TEST(SelectionContext, TouchedThingsPointsAndSectionsSayWhatTheyAreAndReadBack) {
    sc::Snapshot now;
    sc::add(now, sc::controlPart("Cutoff on Filter", "card:1:cutoff"));
    sc::add(now, sc::automationPart({sc::pointsText(3, "Cutoff on Filter", {5, 6})}));
    sc::add(now, sc::sectionsPart({{"Chorus", {}, {9, 16}}, {"", {}, {17, 20}}}));
    ASSERT_EQ(now.parts.size(), 3u);
    EXPECT_EQ(sc::chipText(now.parts[0]), "3 points in Cutoff on Filter, bars 5-6");
    EXPECT_EQ(sc::chipText(now.parts[1]), "Sections: Chorus, bars 9-16; Section, bars 17-20");
    EXPECT_EQ(sc::chipText(*sc::sectionsPart({{"Chorus", {}, {9, 16}}})), "Section: Chorus, bars 9-16");
    EXPECT_EQ(sc::chipText(*sc::markerPart("", 9, "4")), "Marker: Marker, bar 9");
    EXPECT_EQ(sc::pointsText(1, "", {5, 5}), "1 point, bar 5");
    EXPECT_FALSE(sc::controlPart(" ", "x").has_value());
    const auto text = sc::build(now, "mine");
    EXPECT_FALSE(text.contains("card:1")) << "the identity stays in the app";
    const auto parsed = sc::parse(text);
    ASSERT_TRUE(parsed.has_value());
    ASSERT_EQ(parsed->snapshot.parts.size(), 3u);
    EXPECT_EQ(parsed->snapshot.parts[2].full, "Cutoff on Filter");
    EXPECT_EQ(parsed->field, "mine");
}

namespace {

using synth::ChatChipRow;

constexpr int kWidth = 100;

// Chips of one width side by side, rising into place as the chat's context chips do.
struct MotionRig {
    explicit MotionRig(synth::ui::AnimationMode mode)
        : animate(mode) {
        juce::LookAndFeel::setDefaultLookAndFeel(&lf);
        row = std::make_unique<ChatChipRow>(
            ChatChipRow::Look{"row", "Row", "chip", "remove", "more", "Remove", nullptr, /*riseFromBelow=*/true});
        parent.setSize(400, 60);
        parent.setVisible(true);
        parent.addChildComponent(*row);
        row->setSize(400, ChatChipRow::kHeight);
    }
    ~MotionRig() {
        row.reset();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    static ChatChipRow::Entry pinned(const juce::String& name) {
        ChatChipRow::Entry entry{name, name, name};
        entry.key = name;
        entry.itemKeys = {name};
        entry.style = ChatChipRow::Style::pinned;
        return entry;
    }
    void show(const std::vector<ChatChipRow::Entry>& entries) {
        row->setEntries(entries);
        std::vector<juce::Rectangle<int>> places;
        for (int i = 0; i < row->count(); ++i)
            places.push_back({i * (kWidth + ChatChipRow::kChipGap), 0, kWidth, ChatChipRow::kHeight});
        row->play(row->setLayout(places, {}, 0));
    }
    // The first chips, with the row's own fade finished.
    void start(const std::vector<ChatChipRow::Entry>& entries) {
        show(entries);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        synth::ui::FadeAmount::stepAllForTest(1.0f);
        row->stepChangeForTesting(1.0f);
    }
    juce::Button& chip(int i) { return row->chip(i); }

    FadeAnimateGuard animate;
    synth::theme::AppLookAndFeel lf;
    juce::Component parent;
    std::unique_ptr<ChatChipRow> row;
};

} // namespace

TEST_F(AIChatComponentTest, AnAddedChipSlidesUpEightPixelsWhileItFadesIn) {
    MotionRig rig(synth::ui::AnimationMode::full);
    rig.start({MotionRig::pinned("Bass")});
    rig.show({MotionRig::pinned("Bass"), MotionRig::pinned("Lead")});
    EXPECT_FLOAT_EQ(rig.chip(1).getAlpha(), 0.0f) << "not there in one frame";
    EXPECT_EQ(rig.chip(1).getY(), 8) << "it starts 8 px below its place";
    rig.row->stepChangeForTesting(0.25f);
    EXPECT_GT(rig.chip(1).getAlpha(), 0.0f);
    EXPECT_LT(rig.chip(1).getAlpha(), 1.0f);
    EXPECT_GT(rig.chip(1).getY(), 0);
    EXPECT_LT(rig.chip(1).getY(), 8);
    EXPECT_EQ(rig.chip(0).getBounds().getPosition(), juce::Point<int>(0, 0)) << "the chip there already stays";
    EXPECT_FLOAT_EQ(rig.chip(0).getAlpha(), 1.0f);
    rig.row->stepChangeForTesting(1.0f);
    EXPECT_EQ(rig.chip(1).getY(), 0);
    EXPECT_FLOAT_EQ(rig.chip(1).getAlpha(), 1.0f);
}

TEST_F(AIChatComponentTest, ARemovedChipFadesOutAndThenTheOthersGlideIntoTheGap) {
    MotionRig rig(synth::ui::AnimationMode::full);
    rig.start({MotionRig::pinned("Bass"), MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    const int was = rig.chip(1).getX();
    rig.show({MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    EXPECT_EQ(rig.row->leavingCount(), 1) << "the removed chip is still drawn, fading";
    EXPECT_EQ(rig.chip(0).getX(), was) << "nothing moves in the first frame";
    rig.row->stepChangeForTesting(0.2f);
    EXPECT_EQ(rig.chip(0).getX(), was) << "it waits for the leaving chip";
    rig.row->stepChangeForTesting(0.6f);
    EXPECT_GT(rig.chip(0).getX(), 0) << "then glides";
    EXPECT_LT(rig.chip(0).getX(), was);
    EXPECT_FLOAT_EQ(rig.chip(0).getAlpha(), 1.0f);
    rig.row->stepChangeForTesting(1.0f);
    EXPECT_EQ(rig.chip(0).getX(), 0);
    EXPECT_EQ(rig.chip(1).getX(), was);
}

TEST_F(AIChatComponentTest, ASelectedChipThatIsPinnedFillsWhereItStands) {
    MotionRig rig(synth::ui::AnimationMode::full);
    ChatChipRow::Entry selected{"Selected: Bass", "Selected: Bass", "tip"};
    selected.key = "selection";
    selected.itemKeys = {"Bass"};
    selected.style = ChatChipRow::Style::selected;
    rig.start({selected});
    auto* chip = &rig.chip(0);
    const auto bounds = chip->getBounds();
    const auto fill = [chip] { return chip->findColour(juce::TextButton::buttonColourId); };
    const auto dashed = fill();
    rig.show({MotionRig::pinned("Bass")});
    ASSERT_EQ(&rig.chip(0), chip) << "the same chip, not a new one";
    EXPECT_EQ(fill(), dashed) << "the first frame is unchanged";
    synth::ui::FadeAmount::stepAllForTest(0.5f);
    const auto between = fill();
    EXPECT_NE(between, dashed);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_NE(fill(), between) << "the accent fills in over the fade";
    rig.row->stepChangeForTesting(1.0f);
    EXPECT_EQ(chip->getBounds(), bounds);
    EXPECT_FLOAT_EQ(chip->getAlpha(), 1.0f);
}

TEST_F(AIChatComponentTest, UnderReduceMotionChipsOnlyFade) {
    MotionRig rig(synth::ui::AnimationMode::reduced);
    rig.start({MotionRig::pinned("Bass"), MotionRig::pinned("Lead")});
    rig.show({MotionRig::pinned("Bass"), MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    rig.row->stepChangeForTesting(0.5f);
    EXPECT_EQ(rig.chip(2).getY(), 0) << "an added chip does not slide";
    EXPECT_GT(rig.chip(2).getAlpha(), 0.0f);
    EXPECT_LT(rig.chip(2).getAlpha(), 1.0f);
    rig.row->stepChangeForTesting(1.0f);

    rig.show({MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    EXPECT_GE(rig.row->leavingCount(), 1);
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ(rig.chip(i).getX(), i * (kWidth + ChatChipRow::kChipGap)) << "nothing glides";
        EXPECT_FLOAT_EQ(rig.chip(i).getAlpha(), 0.0f) << "it fades in at its new place";
    }
}
