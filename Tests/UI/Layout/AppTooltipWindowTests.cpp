// AppTooltipWindowTests.cpp (docs/layout/animation.md#tooltips): the one tooltip window fades a tip in and out (the
// popups' plain 80 ms fade under Reduce Motion), and hides info tooltips (but never helper tips) when "Show info
// tooltips" is off. The window is a child of a plain parent component (no native window), so no VBlank frame ever
// arrives: the fade is driven by hand through the test seams, the way a VBlank would.
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/TooltipAnchor.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::AppTooltipWindow;

struct ReducedMotionGuard {
    explicit ReducedMotionGuard(bool value) { synth::ui::setReducedMotionForTest(value); }
    ~ReducedMotionGuard() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

// A parent hosting a tooltip window, over an in-memory settings file.
struct Hosted {
    Hosted() {
        juce::PropertiesFile::Options options;
        options.applicationName = "AppTooltipWindowTest";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        properties.setStorageParameters(options);
        properties.getUserSettings()->clear();
        parent.setSize(400, 300);
        window = std::make_unique<AppTooltipWindow>(&parent, &properties);
        window->setAnimateOffScreenForTest(true);
    }
    ~Hosted() {
        window.reset();
        properties.getUserSettings()->clear();
    }

    int childCount() const { return parent.getNumChildComponents(); }

    juce::ApplicationProperties properties;
    juce::Component parent;
    std::unique_ptr<AppTooltipWindow> window;
};

} // namespace

TEST(AppTooltipWindowTest, ATipFadesInFromTransparentAndLandsOnFullOpacity) {
    ReducedMotionGuard motion(false);
    Hosted h;
    h.window->displayTip({100, 100}, "Send level: drag to change");

    ASSERT_TRUE(h.window->isVisible());
    EXPECT_LT(h.window->getAlpha(), 1.0f) << "it starts transparent, so it never pops in whole";
    EXPECT_TRUE(h.window->isFading());

    h.window->applyFadeInFrameForTest(0.5f);
    EXPECT_GT(h.window->getAlpha(), 0.0f);
    EXPECT_LT(h.window->getAlpha(), 1.0f);

    h.window->applyFadeInFrameForTest(1.0f);
    EXPECT_EQ(h.window->getAlpha(), 1.0f);
}

TEST(AppTooltipWindowTest, ATipThatGoesFadesOutOnAGhostThenIsGone) {
    ReducedMotionGuard motion(false);
    Hosted h;
    h.window->displayTip({100, 100}, "Remove this send");
    h.window->applyFadeInFrameForTest(1.0f);
    const int before = h.childCount();

    h.window->setLastTipForTest("Remove this send"); // what getTipFor returned for it, as the mouse timer does
    h.window->hideTip();
    EXPECT_FALSE(h.window->isVisible()) << "the real window is hidden at once, as juce does";
    EXPECT_EQ(h.window->getAlpha(), 1.0f) << "and is ready for its next frame 0";
    EXPECT_TRUE(h.window->hasLeavingGhostForTest()) << "a copy fades out where it was";
    EXPECT_EQ(h.childCount(), before + 1);

    // A new tip while the old one is still leaving replaces the ghost.
    h.window->displayTip({100, 100}, "Add a send to a bus");
    EXPECT_FALSE(h.window->hasLeavingGhostForTest());
    EXPECT_EQ(h.childCount(), before);
}

TEST(AppTooltipWindowTest, ATipGoesWhenThePointerMovesOverAnotherWindowOfTheApp) {
    Hosted h;
    juce::Component sibling, otherWindow;
    h.parent.addAndMakeVisible(sibling);
    const auto moveOver = [&](juce::Component& c) {
        const auto now = juce::Time::getCurrentTime();
        h.window->mouseMove({juce::Desktop::getInstance().getMainMouseSource(),
                             {},
                             {},
                             0.0f,
                             0.0f,
                             0.0f,
                             0.0f,
                             0.0f,
                             &c,
                             &c,
                             now,
                             {},
                             now,
                             1,
                             false});
    };
    h.window->displayTip({100, 100}, "Send level: drag to change");
    moveOver(sibling);
    EXPECT_TRUE(h.window->isVisible()) << "juce's own timer looks after its own window";
    moveOver(otherWindow);
    EXPECT_FALSE(h.window->isVisible());
}

TEST(AppTooltipWindowTest, TheFadingCopyKeepsItsOwnTextWhenTheNextControlWasAlreadyAsked) {
    // juce asks the next control for its tip before it hides the one showing.
    ReducedMotionGuard motion(false);
    Hosted h;
    h.window->setLastTipForTest("Remove this send");
    h.window->displayTip({100, 100}, "Remove this send");
    h.window->applyFadeInFrameForTest(1.0f);
    h.window->createComponentSnapshot(h.window->getLocalBounds()); // the frame the user saw
    const auto seenAt = h.window->getBounds();
    juce::TextButton next("next");
    next.setTooltip("Add a send to a bus");
    h.window->setAppInFrontForTest(true);
    ASSERT_EQ(h.window->getTipFor(next), "Add a send to a bus");
    h.window->setBounds(seenAt.translated(-120, 60).withWidth(seenAt.getWidth() + 100)); // juce places the next tip
    h.window->hideTip();
    EXPECT_EQ(h.window->leavingTipTextForTest(), "Remove this send");
    EXPECT_EQ(h.window->leavingTipBoundsForTest(), seenAt) << "it fades where the user saw it";
}

TEST(AppTooltipWindowTest, ATipThatIsAlreadyHiddenStillFadesOutWhenItsWindowIsOnScreen) {
    // The real app: juce hides the tip first, so the tip itself is no longer "showing" when the fade-out is asked
    // for. Asking the tip instead of its window made every tooltip vanish in one frame.
    ReducedMotionGuard motion(false);
    Hosted h;
    h.window->setAnimateOffScreenForTest(false);
    h.window->setHostShowingForTest(true);
    h.window->displayTip({100, 100}, "Remove this send");
    h.window->applyFadeInFrameForTest(1.0f);
    h.window->setLastTipForTest("Remove this send");
    h.window->hideTip();
    EXPECT_FALSE(h.window->isShowing());
    EXPECT_TRUE(h.window->hasLeavingGhostForTest()) << "a copy fades out where it was";
}

TEST(AppTooltipWindowTest, ReduceMotionKeepsThePopupsPlainShortFade) {
    ReducedMotionGuard motion(true);
    Hosted h;
    h.window->displayTip({100, 100}, "Send level: drag to change");
    EXPECT_LT(h.window->getAlpha(), 1.0f) << "Reduce Motion still fades, like every popup (80 ms, no slide)";
    EXPECT_TRUE(h.window->isFading());
    EXPECT_EQ(synth::ui::popup_motion::durationMs(synth::ui::popup_motion::Phase::In, true), 80.0);

    h.window->applyFadeInFrameForTest(1.0f);
    h.window->setLastTipForTest("Send level: drag to change");
    h.window->hideTip();
    EXPECT_TRUE(h.window->hasLeavingGhostForTest()) << "and it fades out too";
}

TEST(AppTooltipWindowTest, InfoTooltipsAreSuppressedWhenThePreferenceIsOffButHelperTipsStillShow) {
    Hosted h;
    juce::TextButton ordinary("ordinary");
    ordinary.setTooltip("Mute or unmute this send");
    juce::TextButton helper("helper");
    helper.setTooltip("Plays into this channel: Lead");
    synth::ui::markHelperTooltip(helper);

    EXPECT_TRUE(h.window->areInfoTooltipsOn()) << "on by default";
    EXPECT_FALSE(h.window->suppresses(ordinary));
    EXPECT_FALSE(h.window->suppresses(helper));
    const auto ordinaryWhenOn = h.window->getTipFor(ordinary);
    const auto helperWhenOn = h.window->getTipFor(helper);

    h.properties.getUserSettings()->setValue(synth::ui::kShowInfoTooltipsKey, false);
    EXPECT_FALSE(h.window->areInfoTooltipsOn()) << "read live: no restart, no push";
    EXPECT_TRUE(h.window->suppresses(ordinary));
    EXPECT_FALSE(h.window->suppresses(helper));
    EXPECT_TRUE(h.window->getTipFor(ordinary).isEmpty());
    EXPECT_EQ(h.window->getTipFor(helper), helperWhenOn) << "a helper tip is untouched by the preference";
    (void)ordinaryWhenOn;

    h.properties.getUserSettings()->setValue(synth::ui::kShowInfoTooltipsKey, true);
    EXPECT_EQ(h.window->getTipFor(ordinary), ordinaryWhenOn);
}

TEST(AppTooltipWindowTest, AWindowWithNoSettingsKeepsInfoTooltipsOn) {
    juce::Component parent;
    AppTooltipWindow window(&parent);
    juce::TextButton button("b");
    EXPECT_TRUE(window.areInfoTooltipsOn());
    EXPECT_FALSE(window.suppresses(button));
}

TEST(AppTooltipWindowTest, AComponentIsAHelperTipOnlyOnceMarked) {
    juce::TextButton button("b");
    EXPECT_FALSE(synth::ui::isHelperTooltip(button));
    synth::ui::markHelperTooltip(button);
    EXPECT_TRUE(synth::ui::isHelperTooltip(button));
}

// Regression test for FRO1499: under test mode a tip was placed at the user's own cursor (juce reads the OS cursor,
// which synthetic input never moves), so a "Level" tip floated at the window's left edge, away from its control.
TEST(AppTooltipWindowTest, UnderTestModeATipIsPlacedAtTheSyntheticPointerNotTheOsCursor) {
    struct PointerGuard {
        ~PointerGuard() { synth::ui::clearSyntheticPointer(); }
    } guard;
    Hosted h;
    const auto atScreen = [&](juce::Point<int> p) { return h.parent.getLocalPoint(nullptr, p); };

    h.window->setLastTipForTest("Level");        // what getTipFor returned for the control, as the mouse timer does
    h.window->displayTip({350, 250}, "Level");   // the OS cursor, far from the control
    const auto osPlaced = h.window->getBounds(); // where juce puts it differs by platform: only "elsewhere" is checked

    h.window->hideTip();
    synth::ui::setSyntheticPointer(juce::Point<int>(60, 40));
    h.window->displayTip({350, 250}, "Level");
    EXPECT_NE(h.window->getBounds(), osPlaced);
    EXPECT_TRUE(h.window->getBounds().expanded(40).contains(atScreen({60, 40})));
    EXPECT_FALSE(h.window->getBounds().expanded(40).contains(atScreen({350, 250}))) << "not at the OS cursor";

    juce::DynamicObject state;
    h.window->addTestModeState(state);
    EXPECT_EQ(state.getProperty("tipText").toString(), "Level");
    EXPECT_TRUE(static_cast<bool>(state.getProperty("tipAtPointer")));

    synth::ui::setSyntheticPointer(juce::Point<int>(390, 290)); // the pointer moved on; the tip did not
    juce::DynamicObject moved;
    h.window->addTestModeState(moved);
    EXPECT_FALSE(static_cast<bool>(moved.getProperty("tipAtPointer")));
}

// A held drag over a row showed the row's tip half a second in, beside the pointer; the tip window is
// hit-tested, so it took the drop's target. Test mode feeds the held button through the pointer seam as a hand does.
TEST(AppTooltipWindowTest, NoTipAppearsWhileAMouseButtonIsHeldAndItComesBackAfterTheRelease) {
    struct PointerGuard {
        ~PointerGuard() { synth::ui::clearSyntheticPointer(); }
    } guard;
    Hosted h;
    struct Row
        : juce::Component
        , juce::SettableTooltipClient {
    } row;
    row.setTooltip("Drag it onto a Sampler or an audio track");
    h.parent.addAndMakeVisible(row);

    synth::ui::setSyntheticPointer(juce::Point<int>(60, 40));
    // juce asks for no tip at all when the process is not the foreground one (a headless CI runner), which would make
    // the held-button half below pass for the wrong reason.
    if (h.window->getTipFor(row).isEmpty())
        GTEST_SKIP() << "juce gives no tips to a background process";
    EXPECT_EQ(h.window->getTipFor(row), "Drag it onto a Sampler or an audio track");

    synth::ui::setSyntheticPointer(juce::Point<int>(60, 40),
                                   juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier));
    EXPECT_TRUE(h.window->getTipFor(row).isEmpty()) << "a held button asks for no tip";

    synth::ui::setSyntheticPointer(juce::Point<int>(60, 40));
    EXPECT_EQ(h.window->getTipFor(row), "Drag it onto a Sampler or an audio track");
}

namespace {
// A thin row with an avoid rect (its own bounds), standing in for the Sections strip.
struct AnchoredRow : juce::Component {
    AnchoredRow() { getProperties().set(synth::ui::tooltip_anchor::kKeepClearProperty, true); }
};

struct PointerReset {
    ~PointerReset() { synth::ui::clearSyntheticPointer(); }
};
} // namespace

// A component that names an avoid rect gets its tip below that rect at the pointer's x, whatever the pointer's height.
TEST(AppTooltipWindowTest, ATipForAnAnchoredComponentNeverIntersectsItsAvoidRect) {
    PointerReset reset;
    Hosted h;
    AnchoredRow row;
    h.parent.addAndMakeVisible(row);
    row.setBounds(20, 50, 300, 24);
    h.window->setTipComponentForTest(&row);
    h.window->setLastTipForTest("Section 1: 4 bars");
    for (const int x : {22, 100, 200, 318})
        for (const int y : {51, 62, 73}) {
            synth::ui::setSyntheticPointer(h.parent.localPointToGlobal(juce::Point<int>(x, y)));
            h.window->displayTip(h.parent.localPointToGlobal(juce::Point<int>(x, y)), "Section 1: 4 bars");
            EXPECT_FALSE(h.window->getBounds().intersects(row.getBounds())) << x << "," << y;
            EXPECT_EQ(h.window->getY(), row.getBottom() + synth::ui::tooltip_anchor::kGap);
            EXPECT_TRUE(h.parent.getLocalBounds().contains(h.window->getBounds()));
            h.window->hideTip();
        }
}

TEST(AppTooltipWindowTest, AnAnchoredTipFlipsAboveNearTheBottomOfTheWindow) {
    PointerReset reset;
    Hosted h;
    AnchoredRow row;
    h.parent.addAndMakeVisible(row);
    row.setBounds(20, 270, 300, 24); // 6 px of room below it in a 300 px window
    h.window->setTipComponentForTest(&row);
    h.window->setLastTipForTest("Section 1: 4 bars");
    synth::ui::setSyntheticPointer(h.parent.localPointToGlobal(juce::Point<int>(100, 280)));
    h.window->displayTip(h.parent.localPointToGlobal(juce::Point<int>(100, 280)), "Section 1: 4 bars");
    EXPECT_FALSE(h.window->getBounds().intersects(row.getBounds()));
    EXPECT_LE(h.window->getBottom(), row.getY()) << "above the row";
}

// A component that does not implement the interface keeps the placement it had: beside the pointer.
TEST(AppTooltipWindowTest, ADefaultComponentKeepsTheOldPlacement) {
    PointerReset reset;
    Hosted h;
    juce::Component plain;
    h.parent.addAndMakeVisible(plain);
    plain.setBounds(20, 50, 300, 24);
    h.window->setTipComponentForTest(&plain);
    h.window->setLastTipForTest("Level");
    synth::ui::setSyntheticPointer(h.parent.localPointToGlobal(juce::Point<int>(100, 60)));
    h.window->displayTip(h.parent.localPointToGlobal(juce::Point<int>(100, 60)), "Level");
    const auto expected = h.window->getLookAndFeel().getTooltipBounds("Level", {100, 60}, h.parent.getLocalBounds());
    EXPECT_EQ(h.window->getBounds(), expected) << "juce's rule: just beside the pointer, over the row if need be";
}

TEST(TooltipAnchorTest, PlaceAvoidingHoldsTheTipInsideTheAreaAndOffTheRect) {
    using synth::ui::tooltip_anchor::placeAvoiding;
    const juce::Rectangle<int> area(0, 0, 400, 300);
    const juce::Rectangle<int> avoid(20, 50, 300, 24);
    for (int x = -20; x <= 420; x += 20) {
        const auto tip = placeAvoiding({120, 22}, avoid, x, area);
        EXPECT_FALSE(tip.intersects(avoid)) << x;
        EXPECT_TRUE(area.contains(tip)) << x;
    }
    EXPECT_EQ(placeAvoiding({120, 22}, avoid, 100, area).getX(), 100) << "at the pointer's x";
}
