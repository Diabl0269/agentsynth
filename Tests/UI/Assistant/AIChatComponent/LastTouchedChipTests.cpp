// LastTouchedChipTests.cpp -- the control or marker touched last as a chip that follows the user
// (docs/ai/chat-component.md#selection-as-context): real presses and keyboard focus in the app's window, what replaces
// it, what clears it (an empty canvas, its card deleted, a project load), and in the panel alone how it hides after a
// Send or its x until another control is touched, and shares one chip with a pinned one.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/KeyboardSweepShell.h"
#include "../../Layout/ReachSweepPress.h"
#include "AIChatComponentTestFixture.h"
#include "Modules/MacroControlModule.h"
#include "PlanRig.h"
#include "TestMode/TestModeInput.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/OpenedFrom.h"
#include "UI/Timeline/TimelineRulerComponent.h"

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
