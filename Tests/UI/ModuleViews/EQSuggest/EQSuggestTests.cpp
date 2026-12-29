// Suggest in the EQ window (docs/layout/visualizers.md#suggesting-bands): what it listens to and for how long, what it
// plays, what Apply writes, and every state, key and size of its controls.

#include "EQSuggestRig.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ReducedMotion.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;
using synth::eq::BandType;
using synth::test::SuggestRig;
using State = EQSuggestModel::State;

const juce::KeyPress kEscape(juce::KeyPress::escapeKey);
const juce::KeyPress kReturn(juce::KeyPress::returnKey);

std::vector<synth::eq::EqSuggestedBand> bandsOf(const std::vector<EQSuggestModel::Offer>& offers) {
    std::vector<synth::eq::EqSuggestedBand> bands;
    for (const auto& offer : offers)
        bands.push_back(offer.band);
    return bands;
}
} // namespace

// ---- Listening ---------------------------------------------------------------------------------------------------

TEST(EQSuggestListening, EightSecondsOfSoundGiveASuggestionWithNothingTicked) {
    SuggestRig rig;
    rig.suggest().getButton().onClick();
    rig.run(4.0);
    EXPECT_EQ(rig.state(), State::Listening);
    EXPECT_EQ(rig.suggest().getButton().getButtonText(), "Listening, 3 s");
    EXPECT_NEAR(rig.suggest().getButton().getFill(), 0.46f, 0.04f);
    EXPECT_FALSE(rig.eq->isPreviewShowing());
    rig.run(6.0);
    ASSERT_EQ(rig.state(), State::Showing);
    EXPECT_TRUE(rig.eq->isPreviewShowing()) << "heard at once";
    EXPECT_TRUE(rig.suggest().getButton().getToggleState());
    const auto offers = rig.model().offersWithRoom();
    ASSERT_GE(offers.size(), 2u);
    EXPECT_NEAR(std::log2(offers[0].band.freqHz / 300.0f), 0.0f, 0.34f);
    EXPECT_LT(offers[0].band.gainDb, -1.5f);
    EXPECT_EQ(rig.source.output.tap->listenerCount(), 0) << "nothing is listened to once it has its answer";
}

TEST(EQSuggestListening, TheFaderChangesNothing) {
    SuggestRig loud, quiet;
    quiet.fader = 0.1f;
    ASSERT_TRUE(loud.suggestNow());
    ASSERT_TRUE(quiet.suggestNow());
    EXPECT_EQ(bandsOf(loud.model().offers()), bandsOf(quiet.model().offers()));

    // With a track to compare with, only what is judged after the fader may follow it.
    SuggestRig a, b;
    b.fader = 0.1f;
    for (auto* rig : {&a, &b}) {
        rig->window->getCompare()->getModel().toggle({"Vocal"});
        ASSERT_TRUE(rig->suggestNow());
    }
    EXPECT_EQ(a.model().measurement().balanceDb, b.model().measurement().balanceDb);
    EXPECT_NE(a.model().measurement().editedStripDb, b.model().measurement().editedStripDb);
    EXPECT_GT(a.model().measurement().otherDb[43], -40.0f) << "the Vocal's 3 kHz";
}

TEST(EQSuggestListening, SilenceWaitsAndTheSoundStartsIt) {
    SuggestRig rig;
    rig.suggest().getButton().onClick();
    EXPECT_EQ(rig.state(), State::Listening) << "the words do not flash past";
    rig.run(1.5, false);
    EXPECT_EQ(rig.state(), State::Waiting);
    EXPECT_EQ(rig.suggest().getButton().getButtonText(), "Waiting for sound");
    EXPECT_TRUE(rig.hint().contains("No sound yet")) << rig.hint();
    EXPECT_TRUE(rig.hint().contains("plays the song")) << rig.hint();
    rig.run(1.0);
    EXPECT_EQ(rig.state(), State::Listening);
    rig.run(9.0);
    EXPECT_EQ(rig.state(), State::Showing);
}

TEST(EQSuggestListening, APluginIsNotToldToPressSpace) {
    SuggestRig rig;
    rig.source.plugin = true;
    rig.suggest().getButton().onClick();
    rig.run(1.5, false);
    EXPECT_TRUE(rig.hint().contains("No sound yet"));
    EXPECT_FALSE(rig.hint().contains("plays the song")) << rig.hint();
    EXPECT_TRUE(rig.hint().contains("Play the song")) << rig.hint();
}

TEST(EQSuggestListening, AnEditASoloOrATickStartsTheCountAgain) {
    const std::vector<std::function<void(SuggestRig&)>> changes = {
        [](SuggestRig& rig) { rig.addUserBands(1); },
        [](SuggestRig& rig) {
            rig.eq->setSoloBand(0);
            rig.run(0.1);
            rig.eq->clearSolo();
        },
        [](SuggestRig& rig) { rig.window->getCompare()->getModel().toggle({"Vocal"}); }};
    for (const auto& change : changes) {
        SuggestRig rig;
        rig.suggest().getButton().onClick();
        rig.run(5.0);
        ASSERT_GT(rig.model().heardSeconds(), 4.0);
        change(rig);
        rig.run(1.0);
        EXPECT_LT(rig.model().heardSeconds(), 1.0);
        EXPECT_EQ(rig.state(), State::Listening);
    }
}

TEST(EQSuggestListening, AnAutomatedBandDoesNotStartItAgain) {
    SuggestRig rig;
    rig.addUserBands(1);
    rig.suggest().getButton().onClick();
    for (int i = 0; i < 90; ++i) {
        rig.eq->setBandGain(0, 3.0f + 3.0f * std::sin((float)i * 0.3f)); // no undo step
        rig.run(0.1);
    }
    EXPECT_EQ(rig.state(), State::Showing);
    EXPECT_NE(rig.model().measurement().curveDb, EQSuggestMeasure::Bands{}) << "what the curve did is averaged";
}

TEST(EQSuggestListening, ItEndsASoloFirstAndHearsNothingOfItsOwnPreview) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    rig.eq->setSoloBand(0);
    rig.suggest().getButton().onClick(); // again, over the one showing
    EXPECT_EQ(rig.state(), State::Listening);
    EXPECT_FALSE(rig.eq->isPreviewShowing());
    EXPECT_EQ(rig.eq->getSoloBand(), -1);
    rig.run(0.2);
    EXPECT_EQ(rig.model().heardSeconds(), 0.0) << "a window that still holds some of it is not counted";
}

TEST(EQSuggestListening, AFrameCountsOnceAndAStallCountsLittle) {
    synth::ListenFrame frame;
    frame.serial = 1;
    frame.edited.sounding = true;
    frame.edited.bands.binHz = 5.0;
    EQSuggestMeasure measure;
    measure.add(1.0, &frame, nullptr, {});
    EXPECT_NEAR(measure.heardSeconds(), 0.1, 1e-9) << "one window never weighs a second";
    measure.add(1.0, &frame, nullptr, {});
    EXPECT_NEAR(measure.heardSeconds(), 0.1, 1e-9);
    frame.serial = 2;
    frame.edited.sounding = false;
    measure.add(0.03, &frame, nullptr, {});
    EXPECT_NEAR(measure.heardSeconds(), 0.1, 1e-9) << "a pause is not counted";
}

TEST(EQSuggestListening, CompareAndSuggestMayShareOneTap) {
    SuggestRig rig;
    rig.source.output.tap = rig.source.edited.tap; // an EQ on no single channel is compared at its own output
    rig.window->getCompare()->getModel().toggle({"Vocal"});
    rig.run(0.2);
    rig.suggest().getButton().onClick();
    EXPECT_EQ(rig.source.edited.tap->listenerCount(), 2);
    rig.suggest().escape();
    EXPECT_EQ(rig.source.edited.tap->listenerCount(), 1) << "Compare still listens";
}

// ---- Trying it ---------------------------------------------------------------------------------------------------

TEST(EQSuggestTrying, NothingIsSavedUndoneOrMeasuredAgain) {
    SuggestRig rig;
    rig.addUserBands(2);
    const auto saved = rig.savedState();
    const int steps = rig.undo.getEditSerial();
    ASSERT_TRUE(rig.suggestNow());
    const auto heard = rig.model().measurement();
    rig.suggest().getBar().getAmount().setValue(40.0, juce::sendNotificationSync);
    rig.suggest().getBar().getSwitch().setSelectedIndex(0, juce::sendNotificationSync);
    rig.run(1.0);
    rig.suggest().getBar().getSwitch().setSelectedIndex(1, juce::sendNotificationSync);
    rig.run(1.0);
    EXPECT_EQ(rig.model().measurement(), heard) << "byte for byte";
    EXPECT_EQ(rig.savedState(), saved);
    EXPECT_EQ(rig.undo.getEditSerial(), steps);
    EXPECT_FLOAT_EQ(rig.model().amount(), 0.4f);
}

TEST(EQSuggestTrying, UserBandsPushTheWeakestOut) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    const auto all = rig.model().offersWithRoom();
    ASSERT_GE(all.size(), 2u);
    rig.addUserBands(ParametricEQModule::kMaxBands - 1);
    const auto left = rig.model().offersWithRoom();
    ASSERT_EQ(left.size(), 1u);
    for (const auto& offer : all)
        EXPECT_GE(std::abs(left[0].band.gainDb), std::abs(offer.band.gainDb));
    rig.suggest().apply();
    EXPECT_EQ(rig.eq->getEnabledBandCount(), ParametricEQModule::kMaxBands);
}

TEST(EQSuggestTrying, FillingEverySlotEndsItAndSaysWhy) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    rig.addUserBands(ParametricEQModule::kMaxBands);
    EXPECT_EQ(rig.state(), State::Idle);
    EXPECT_FALSE(rig.eq->isPreviewShowing());
    EXPECT_TRUE(rig.hint().contains("All 24 bands")) << rig.hint();
    rig.eq->setBandEnabled(3, false);
    rig.window->getCurve().timerCallback();
    EXPECT_FALSE(rig.hint().contains("All 24 bands")) << "there is room again: " << rig.hint();
}

TEST(EQSuggestTrying, AnUndoDropsItAndSoDoesClosingTheWindow) {
    SuggestRig rig;
    rig.addUserBands(1);
    ASSERT_TRUE(rig.suggestNow());
    ASSERT_TRUE(rig.undo.undo());
    rig.run(0.1);
    EXPECT_EQ(rig.state(), State::Idle);
    EXPECT_FALSE(rig.eq->isPreviewShowing());

    ASSERT_TRUE(rig.suggestNow());
    rig.window.reset();
    EXPECT_FALSE(rig.eq->isPreviewShowing());
}

TEST(EQSuggestTrying, BeforeAndAfterDimWhileTheEqDoesNotPlay) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    auto& hear = rig.suggest().getBar().getSwitch();
    EXPECT_TRUE(hear.isEnabled());
    rig.eq->setBypassed(true);
    rig.run(0.1);
    EXPECT_FALSE(hear.isEnabled());
    rig.eq->setBypassed(false);
    rig.eq->setChainFrozen(true);
    rig.run(0.1);
    EXPECT_FALSE(hear.isEnabled());
    rig.eq->setChainFrozen(false);
    rig.run(0.1);
    EXPECT_TRUE(hear.isEnabled());
}

// ---- Applying ----------------------------------------------------------------------------------------------------

TEST(EQSuggestApplying, OrdinaryBandsInOneUndoStepAllSelected) {
    SuggestRig rig;
    rig.addUserBands(2);
    const auto before = rig.savedState();
    ASSERT_TRUE(rig.suggestNow());
    const auto offers = rig.model().offersWithRoom();
    rig.suggest().getBar().getAmount().setValue(50.0, juce::sendNotificationSync);
    const int steps = rig.undo.getEditSerial();
    rig.suggest().getBar().getApply().onClick();

    EXPECT_EQ(rig.undo.getEditSerial(), steps + 1);
    EXPECT_FALSE(rig.eq->isPreviewShowing());
    EXPECT_EQ(rig.state(), State::Idle);
    const auto bands = rig.eq->getBandSnapshots();
    std::vector<int> slots;
    for (const auto& offer : offers) {
        const auto& band = bands[(size_t)offer.slot];
        slots.push_back(offer.slot);
        EXPECT_TRUE(band.enabled);
        EXPECT_EQ(band.type, offer.band.type);
        EXPECT_NEAR(band.freqHz, offer.band.freqHz, 0.01f * offer.band.freqHz);
        EXPECT_NEAR(band.gainDb, offer.band.gainDb * 0.5f, 0.06f);
        EXPECT_NEAR(band.q, offer.band.q, 0.02f);
    }
    EXPECT_EQ(rig.window->getCurve().getSelectedBands(), slots);
    EXPECT_TRUE(rig.hint().startsWith(juce::String((int)slots.size()) + " bands")) << rig.hint();
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.savedState(), before);
}

TEST(EQSuggestApplying, ASlotThatHeldACutIsWrittenWhole) {
    SuggestRig rig;
    rig.eq->setBandType(0, BandType::LowCut);
    rig.eq->setBandGain(0, 9.0f);
    ASSERT_TRUE(rig.suggestNow());
    const auto offers = rig.model().offersWithRoom();
    ASSERT_EQ(offers[0].slot, 0);
    rig.suggest().apply();
    EXPECT_EQ(rig.eq->getBandType(0), offers[0].band.type);
    EXPECT_NEAR(rig.eq->getBandSnapshots()[0].gainDb, offers[0].band.gainDb, 0.06f);
}

TEST(EQSuggestApplying, AnExactFitKeepsEveryBandThatWasHeard) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    const auto wanted = rig.model().offersWithRoom();
    rig.addUserBands(ParametricEQModule::kMaxBands - (int)wanted.size());
    ASSERT_EQ(rig.model().offersWithRoom().size(), wanted.size());
    rig.suggest().apply();
    EXPECT_EQ(rig.eq->getEnabledBandCount(), ParametricEQModule::kMaxBands);
}

TEST(EQSuggestApplying, AtNothingThereIsNothingToApply) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    rig.suggest().getBar().getAmount().setValue(0.0, juce::sendNotificationSync);
    EXPECT_FALSE(rig.suggest().getBar().getApply().isEnabled());
    const int steps = rig.undo.getEditSerial();
    rig.suggest().apply();
    EXPECT_EQ(rig.undo.getEditSerial(), steps);
    EXPECT_EQ(rig.eq->getEnabledBandCount(), 0);
    EXPECT_EQ(rig.state(), State::Showing);
}

// ---- When there is none ------------------------------------------------------------------------------------------

TEST(EQSuggestNone, AnEvenSoundSitsWell) {
    SuggestRig rig(0.0f);
    EXPECT_FALSE(rig.suggestNow());
    EXPECT_EQ(rig.state(), State::Idle);
    EXPECT_EQ(rig.hint(), "Your curve already sits well here.");
    rig.run(8.0);
    EXPECT_NE(rig.hint(), "Your curve already sits well here.") << "it passes";
}

TEST(EQSuggestNone, WhatStopsItIsSaidWhenItIsPressed) {
    const std::vector<std::pair<std::function<void(SuggestRig&)>, juce::String>> reasons = {
        {[](SuggestRig& rig) { rig.addUserBands(ParametricEQModule::kMaxBands); }, "All 24 bands"},
        {[](SuggestRig& rig) { rig.eq->setMuted(true); }, "muted"},
        {[](SuggestRig& rig) { rig.eq->setBypassed(true); }, "bypassed"},
        {[](SuggestRig& rig) { rig.eq->setChainFrozen(true); }, "frozen"},
        {[](SuggestRig& rig) { rig.eq->setPreview(&rig, {{BandType::Peak, 500.0f, -3.0f, 1.0f}}, 1.0f); },
         "Another window"}};
    for (const auto& [block, words] : reasons) {
        SuggestRig rig;
        block(rig);
        rig.suggest().getButton().onClick();
        EXPECT_EQ(rig.state(), State::Idle) << words;
        EXPECT_TRUE(rig.hint().contains(words)) << rig.hint();
        rig.suggest().getButton().onStateChange();
        EXPECT_TRUE(rig.suggest().getButton().getTooltip().contains(words));
        EXPECT_TRUE(rig.suggest().getButton().isEnabled()) << "it can still be reached and answers";
    }
}

// ---- Keys, sizes and motion --------------------------------------------------------------------------------------

TEST(EQSuggestWindow, EscapeGoesOneStepAtATime) {
    SuggestRig rig;
    int closed = 0;
    rig.window->onRequestClose = [&] { ++closed; };
    rig.suggest().getButton().onClick();
    rig.run(1.0);
    EXPECT_TRUE(rig.window->keyPressed(kEscape));
    EXPECT_EQ(rig.state(), State::Idle);
    EXPECT_EQ(closed, 0);
    ASSERT_TRUE(rig.suggestNow());
    EXPECT_TRUE(rig.window->keyPressed(kEscape));
    EXPECT_FALSE(rig.eq->isPreviewShowing());
    EXPECT_EQ(closed, 0);
    EXPECT_TRUE(rig.window->keyPressed(kEscape));
    EXPECT_EQ(closed, 1);
}

// The hint line is the only place that says what Escape now does, so it stays for as long as the suggestion does.
TEST(EQSuggestWindow, TheHintStandsWhileTheSuggestionShows) {
    SuggestRig rig;
    EXPECT_TRUE(rig.suggest().getButton().getTooltip().isNotEmpty());
    rig.suggest().getButton().onClick();
    EXPECT_TRUE(rig.suggest().getButton().getTooltip().isEmpty()) << "it would cover the seconds";
    rig.run(30.0);
    ASSERT_EQ(rig.state(), State::Showing);
    const auto lead = juce::String((int)rig.model().offersWithRoom().size()) + " bands suggested: ";
    const auto escape = " drops them";
    EXPECT_TRUE(rig.hint().startsWith(lead + "You hear it now") && rig.hint().endsWith(escape)) << rig.hint();
    rig.suggest().getBar().getAmount().setValue(40.0, juce::sendNotificationSync);
    EXPECT_TRUE(rig.hint().startsWith("At 0 %")) << rig.hint();
    rig.run(5.0);
    EXPECT_TRUE(rig.hint().startsWith(lead)) << rig.hint();
    rig.suggest().getBar().getSwitch().setSelectedIndex(0, juce::sendNotificationSync);
    EXPECT_TRUE(rig.hint().startsWith(lead + "You hear your own curve")) << rig.hint();
    rig.addUserBands(ParametricEQModule::kMaxBands - 1);
    EXPECT_TRUE(rig.hint().startsWith("1 band suggested")) << rig.hint();
    rig.suggest().escape();
    EXPECT_FALSE(rig.hint().contains("suggested")) << rig.hint();
}

// An undo or another project can delete the EQ before its window: neither a listening nor a showing one touches it.
TEST(EQSuggestWindow, OutlivesItsEq) {
    for (const double seconds : {2.0, 10.0}) {
        SuggestRig rig;
        rig.suggest().getButton().onClick();
        rig.run(seconds);
        ASSERT_NE(rig.state(), State::Idle);
        const juce::WeakReference<ParametricEQModule> gone(rig.eq);
        rig.engine.getGraph().removeNode(rig.node->nodeID);
        rig.node = nullptr;
        ASSERT_EQ(gone.get(), nullptr);
        rig.model().step(0.1);
        EXPECT_EQ(rig.state(), State::Idle);
        rig.window.reset();
    }
}

TEST(EQSuggestWindow, TheKeysOfTheRow) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    auto& bar = rig.suggest().getBar();
    auto& amount = static_cast<juce::Component&>(bar.getAmount());
    EXPECT_TRUE(amount.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_FLOAT_EQ(rig.model().amount(), 0.95f);
    EXPECT_TRUE(amount.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_FLOAT_EQ(rig.model().amount(), 0.96f);
    EXPECT_TRUE(rig.hint().contains("At 0 %")) << rig.hint();
    for (juce::Component* control : std::initializer_list<juce::Component*>{
             &rig.suggest().getButton(), &bar.getAmount(), &bar.getSwitch(), &bar.getDismiss(), &bar.getApply()}) {
        EXPECT_TRUE(control->getWantsKeyboardFocus()) << control->getComponentID();
        EXPECT_FALSE(control->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space is play and stop";
        EXPECT_FALSE(control->keyPressed(kEscape)) << "Escape is the window's";
    }
}

TEST(EQSuggestWindow, TabGoesFromCompareThroughTheRowInOrder) {
    SuggestRig rig;
    ASSERT_TRUE(rig.suggestNow());
    juce::StringArray order;
    for (auto* component : juce::KeyboardFocusTraverser().getAllComponents(rig.window.get()))
        if (component->getComponentID().startsWith("eqSuggest") || component->getComponentID() == "eqCompare")
            order.add(component->getComponentID());
    EXPECT_EQ(order.joinIntoString(" "),
              "eqCompare eqSuggest eqSuggestAmount eqSuggestHear eqSuggestDismiss eqSuggestApply");
}

TEST(EQSuggestWindow, EverythingFitsTheSmallestWindow) {
    SuggestRig rig;
    rig.window->setSize(EQWindow::kMinWidth, EQWindow::kMinHeight);
    const auto toolbar = rig.suggest().getButton().getBounds();
    EXPECT_EQ(toolbar.getWidth(), EQSuggestButton::idealWidth());
    const int curveBefore = rig.window->getCurve().getHeight();
    ASSERT_TRUE(rig.suggestNow());
    auto& bar = rig.suggest().getBar();
    EXPECT_TRUE(bar.isVisible());
    EXPECT_TRUE(rig.window->getLocalBounds().contains(bar.getBounds()));
    EXPECT_GE(bar.getY(), rig.suggest().getButton().getBottom());
    EXPECT_EQ(rig.window->getCurve().getHeight(), curveBefore - EQSuggest::kBarRoom) << "the curve gives the room";
    EXPECT_GE(rig.window->getCurve().getHeight(), 100);
    juce::Rectangle<int> last;
    for (juce::Component* control : std::initializer_list<juce::Component*>{&bar.getAmount(), &bar.getSwitch(),
                                                                            &bar.getDismiss(), &bar.getApply()}) {
        EXPECT_GE(control->getX(), last.getRight());
        EXPECT_GE(control->getWidth(), 50);
        EXPECT_LE(control->getRight(), bar.getWidth());
        last = control->getBounds();
    }
}

TEST(EQSuggestGhostMotion, ItGrowsStepsAndShrinksWithoutAJump) {
    EQSuggestGhost ghost;
    const EQSuggestGhost::Curve flat = [](float) { return 0.0f; };
    ghost.show({{{BandType::Peak, 1000.0f, -6.0f, 1.0f}, 0}});
    const auto y = [&] { return ghost.dotCentres(600.0f, 300.0f, flat).front().y; };
    const float rest = y();
    float last = rest;
    const auto follow = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            ghost.step(16.0, true, false);
            if (ghost.isEmpty())
                return;
            EXPECT_LT(std::abs(y() - last), 8.0f);
            last = y();
        }
    };
    follow(12);
    EXPECT_NEAR(last - rest, 30.0f, 0.5f) << "6 dB of the plot's 60";
    EXPECT_TRUE(ghost.isSettled());
    ghost.setAmount(0.0f, false);
    follow(12);
    EXPECT_NEAR(last, rest, 0.01f) << "at nothing it lies on the curve";
    ghost.setAmount(1.0f, true);
    EXPECT_NEAR(y() - rest, 30.0f, 0.5f) << "a drag is followed at once";
    last = y();
    ghost.leave();
    follow(12);
    EXPECT_TRUE(ghost.isEmpty());
}

TEST(EQSuggestGhostMotion, WithReduceMotionItOnlyFades) {
    EQSuggestGhost ghost;
    ghost.show({{{BandType::Peak, 1000.0f, -6.0f, 1.0f}, 0}});
    ghost.step(16.0, false, false);
    const EQSuggestGhost::Curve flat = [](float) { return 0.0f; };
    EXPECT_NEAR(ghost.dotCentres(600.0f, 300.0f, flat).front().y, 180.0f, 0.5f) << "in its place from the start";
    EXPECT_GT(ghost.presence(), 0.0f);
    EXPECT_LT(ghost.presence(), 1.0f);
    ghost.step(80.0, false, false);
    ghost.leave();
    ghost.step(16.0, false, true);
    EXPECT_TRUE(ghost.isEmpty()) << "with animations off it goes at once";
}
