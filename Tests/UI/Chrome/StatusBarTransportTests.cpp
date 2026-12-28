// StatusBarTransportTests.cpp -- the status bar's Play, Record, Loop and Metronome buttons on their own: order, what
// stays at each width, the fold's motion, messages beside them and keys (docs/layout/chrome.md#status-bar).
#include "../../TestWait.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/IconGlyphs.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

class StatusBarTransportTest : public ::testing::Test {
protected:
    void SetUp() override {
        synth::ui::setReducedMotionForTest(false);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
    void TearDown() override {
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
    void feed(int width) {
        bar_.setSize(width, 24);
        bar_.updateRoundTripLatency(4.0, true);
        bar_.updateTransport(false, "001.1.000", 120.0);
    }
    std::array<juce::Button*, 4> buttons() {
        return {&bar_.getTransportButton(), &bar_.getRecordButton(), &bar_.getLoopButton(), &bar_.getMetronomeButton()};
    }
    StatusBarComponent bar_;
};

} // namespace

// Regression test for FRO3336: only Play was on the bar, and it vanished in a narrow window.
TEST_F(StatusBarTransportTest, FourButtonsInTheTimelinesOrderAtEveryWidthDownToTheWindowsMinimum) {
    struct Case {
        int width, x;
        bool roundTrip, readout;
    };
    for (const auto c : {Case{1200, 332, true, true}, Case{662, 332, true, true}, Case{661, 236, false, true},
                         Case{600, 236, false, true}, Case{565, 236, false, false}, Case{480, 236, false, false}}) {
        SCOPED_TRACE(c.width);
        feed(c.width);
        const auto all = buttons();
        for (int i = 0; i < 4; ++i) {
            EXPECT_TRUE(all[(size_t)i]->isVisible());
            EXPECT_EQ(all[(size_t)i]->getBounds(), juce::Rectangle<int>(c.x + 22 * i, 2, 20, 20)) << i;
        }
        EXPECT_EQ(StatusBarComponent::geometryFor(c.width, 24).roundTrip, c.roundTrip);
        EXPECT_EQ(bar_.isReadoutShownForTest(), c.readout);
        EXPECT_LE(all[3]->getRight(), c.width - 120) << "never over the voice count";
    }
}

TEST_F(StatusBarTransportTest, ReadingTooltipsFollowTheLayout) {
    feed(600);
    EXPECT_TRUE(bar_.getTooltipForPosition({380, 10}).containsIgnoreCase("position"));
    EXPECT_TRUE(bar_.getTooltipForPosition({238, 10}).isEmpty()) << "a button's slot, not the round trip";
    feed(565);
    EXPECT_TRUE(bar_.getTooltipForPosition({380, 10}).isEmpty()) << "no readout, no tooltip";
}

TEST_F(StatusBarTransportTest, TheSwitchesAreLitFromTheStateAndRecordIsTheTimelinesRed) {
    feed(1200);
    bar_.updateTransportSwitches(true, false, true);
    EXPECT_TRUE(bar_.getRecordButton().getToggleState());
    EXPECT_FALSE(bar_.getLoopButton().getToggleState());
    EXPECT_TRUE(bar_.getMetronomeButton().getToggleState());
    auto& record = dynamic_cast<synth::ui::IconButton&>(bar_.getRecordButton());
    EXPECT_EQ(record.getOnColour(), juce::Colour(synth::theme::kRecordRedArgb));
    EXPECT_EQ(record.currentGlyph(), synth::theme::Glyph::RecordOn);
    for (auto* button : buttons())
        EXPECT_FALSE(button->getClickingTogglesState()) << "the transport is the truth";
}

TEST_F(StatusBarTransportTest, ARightClickAsksForTheMenuAndDoesNotPress) {
    feed(1200);
    juce::StringArray asked;
    bar_.onTransportContextMenu = [&asked](const juce::String& id, juce::Component&) { asked.add(id); };
    int clicks = 0;
    for (auto* button : buttons()) {
        button->onClick = [&clicks] { ++clicks; };
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const juce::MouseEvent down(source, {10.0f, 10.0f}, juce::ModifierKeys::rightButtonModifier, 1.0f, 0.0f, 0.0f,
                                    0.0f, 0.0f, button, button, juce::Time::getCurrentTime(), {10.0f, 10.0f},
                                    juce::Time::getCurrentTime(), 1, false);
        static_cast<juce::Component*>(button)->mouseDown(down);
        static_cast<juce::Component*>(button)->mouseUp(down);
        EXPECT_FALSE(button->isDown());
    }
    synth::test::flushMessageQueue();
    EXPECT_EQ(clicks, 0);
    EXPECT_EQ(asked.joinIntoString(","),
              "transportTogglePlayStop,transportRecord,transportToggleLoop,transportToggleMetronome");
}

TEST_F(StatusBarTransportTest, ClicksLeaveTheKeysWhereTheyWereAndTabWalksLeftToRight) {
    feed(1200);
    const auto stops = bar_.getKeyboardStops();
    for (int i = 0; i < 4; ++i) {
        EXPECT_FALSE(stops[(size_t)i]->getMouseClickGrabsKeyboardFocus()) << i;
        EXPECT_TRUE(stops[(size_t)i]->getWantsKeyboardFocus()) << i;
        EXPECT_EQ(bar_.stepTarget(stops[(size_t)i], true), stops[(size_t)i + 1]);
        EXPECT_EQ(bar_.stepTarget(stops[(size_t)i + 1], false), stops[(size_t)i]);
    }
    EXPECT_EQ(bar_.stepTarget(stops[0], false), nullptr) << "Shift+Tab leaves the bar";
    EXPECT_EQ(bar_.stepTarget(stops[4], true), nullptr) << "Tab leaves the bar";
}

TEST_F(StatusBarTransportTest, AMessageNeverRunsUnderTheButtons) {
    feed(1200);
    bar_.showStickyMessage("Saved");
    EXPECT_EQ(bar_.getMessageXForTest(), 6);
    bar_.showStickyMessage("Set a loop range first: drag along the top of the timeline's ruler, then press Loop again");
    EXPECT_EQ(bar_.getMessageXForTest(), bar_.getMetronomeButton().getRight() + 6);
    for (auto* button : buttons())
        EXPECT_TRUE(button->isVisible());
}

TEST_F(StatusBarTransportTest, CrossingAThresholdSlidesTheButtonsAndFadesTheReading) {
    feed(800);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    bar_.setSize(600, 24);
    ASSERT_TRUE(bar_.isFoldingForTest());
    EXPECT_EQ(bar_.getClusterXForTest(), 332) << "it starts from where it was";
    bar_.stepFoldForTest(0.25f);
    EXPECT_LT(bar_.getClusterXForTest(), 332);
    EXPECT_GT(bar_.getClusterXForTest(), 236);
    EXPECT_GT(bar_.getRoundTripAlphaForTest(), 0.0f);
    EXPECT_LT(bar_.getRoundTripAlphaForTest(), 1.0f);

    const int midway = bar_.getClusterXForTest();
    bar_.setSize(800, 24);
    EXPECT_EQ(bar_.getClusterXForTest(), midway) << "a reversal turns round without a jump";
    bar_.stepFoldForTest(1.0f);
    EXPECT_EQ(bar_.getClusterXForTest(), 332);
    EXPECT_EQ(bar_.getRoundTripAlphaForTest(), 1.0f);
}

TEST_F(StatusBarTransportTest, AResizeThatFoldsNothingDoesNotAnimate) {
    feed(800);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    bar_.setSize(900, 24);
    EXPECT_FALSE(bar_.isFoldingForTest());
}

TEST_F(StatusBarTransportTest, AnimationsOffLandsTheFoldAtOnce) {
    feed(800);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    const auto before = synth::ui::animationMode();
    synth::ui::setReducedMotionForTest(std::nullopt);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    bar_.setSize(600, 24);
    EXPECT_EQ(bar_.getClusterXForTest(), 236);
    EXPECT_EQ(bar_.getRoundTripAlphaForTest(), 0.0f);
    synth::ui::setAnimationMode(before);
}
