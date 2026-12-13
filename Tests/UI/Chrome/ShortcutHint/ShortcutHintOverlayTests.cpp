// Concern: the Cmd-hold shortcut-hint overlay's timing and cancel rules, which buttons it labels,
// where the bubbles go and what they say, and the key cap's rendering. Events are delivered
// through the overlay's real handlers (modifierKeysChanged, the KeyListener and focus callbacks).
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintOverlay.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

using synth::ui::ShortcutHintOverlay;
constexpr auto kCmd = juce::ModifierKeys::commandModifier;
const juce::ModifierKeys kCmdOnly(kCmd);
const juce::ModifierKeys kNoMods;

class ShortcutHintOverlayTest : public ::testing::Test {
protected:
    void SetUp() override {
        lookAndFeel_.applyTheme(synth::theme::makeObsidian());
        host_.setLookAndFeel(&lookAndFeel_);
        host_.setSize(800, 600);
        for (auto* b : {&newButton_, &undoButton_, &panelButton_})
            host_.addAndMakeVisible(b);
        newButton_.setBounds(10, 4, 40, 40);
        undoButton_.setBounds(200, 4, 40, 40);
        panelButton_.setBounds(600, 4, 40, 40);

        overlay_ = std::make_unique<ShortcutHintOverlay>(host_, shortcuts_);
        overlay_->addTarget(newButton_, "newPatch");
        overlay_->addTarget(undoButton_, "undo");
        overlay_->addTarget(panelButton_, "toggleBottomPanel");
        overlay_->setClockForTest([this] { return nowMs_; });
    }
    void TearDown() override {
        overlay_.reset();
        host_.setLookAndFeel(nullptr);
    }

    // Presses Cmd (the real modifierKeysChanged handler) and lets `ms` pass before the next sample.
    void holdCmdFor(double ms) {
        overlay_->modifierKeysChanged(kCmdOnly);
        nowMs_ += ms;
        overlay_->modifierKeysChanged(kCmdOnly);
    }
    juce::String textFor(const juce::Component& c) const {
        for (const auto& e : overlay_->getEntries())
            if (e.bounds.getCentreX() == host_.getLocalArea(&c, c.getLocalBounds()).getCentreX())
                return e.keyText;
        return {};
    }

    synth::theme::AppLookAndFeel lookAndFeel_;
    ShortcutManager shortcuts_;
    juce::Component host_;
    juce::TextButton newButton_{"new"}, undoButton_{"undo"}, panelButton_{"panel"};
    std::unique_ptr<ShortcutHintOverlay> overlay_;
    double nowMs_ = 1000.0;
};

} // namespace

TEST_F(ShortcutHintOverlayTest, CmdHeldAloneHalfASecondShowsTheHints) {
    overlay_->modifierKeysChanged(kCmdOnly);
    EXPECT_TRUE(overlay_->isPending());
    EXPECT_FALSE(overlay_->areHintsShowing());

    nowMs_ += 499.0;
    overlay_->modifierKeysChanged(kCmdOnly);
    EXPECT_FALSE(overlay_->areHintsShowing()) << "one millisecond early";

    nowMs_ += 1.0;
    overlay_->modifierKeysChanged(kCmdOnly);
    EXPECT_TRUE(overlay_->areHintsShowing());
    EXPECT_TRUE(overlay_->isVisible());
    EXPECT_EQ(overlay_->getEntries().size(), 3u);
    EXPECT_GT(overlay_->getOpacity(), 0.0f);
}

TEST_F(ShortcutHintOverlayTest, CmdThenAnotherKeyBeforeHalfASecondNeverShowsHints) {
    overlay_->modifierKeysChanged(kCmdOnly);
    nowMs_ += 100.0;
    EXPECT_FALSE(overlay_->keyPressed(juce::KeyPress('s', kCmd, 0), &host_)) << "the key is never consumed";
    EXPECT_FALSE(overlay_->isPending());

    nowMs_ += 900.0;
    overlay_->modifierKeysChanged(kCmdOnly);
    EXPECT_FALSE(overlay_->areHintsShowing()) << "Cmd is still down, but this hold was already spent on a shortcut";
    EXPECT_FALSE(overlay_->isVisible());
}

TEST_F(ShortcutHintOverlayTest, AShortcutPressedBeforeCmdWasEverSampledStillSpendsTheHold) {
    EXPECT_FALSE(overlay_->keyPressed(juce::KeyPress('s', kCmd, 0), &host_));
    holdCmdFor(600.0);
    EXPECT_FALSE(overlay_->areHintsShowing());

    overlay_->modifierKeysChanged(kNoMods); // release re-arms
    holdCmdFor(500.0);
    EXPECT_TRUE(overlay_->areHintsShowing());
}

TEST_F(ShortcutHintOverlayTest, AnotherKeyWhileVisibleHidesTheHintsAtOnce) {
    holdCmdFor(500.0);
    ASSERT_TRUE(overlay_->areHintsShowing());

    overlay_->keyPressed(juce::KeyPress('z', kCmd, 0), &host_);
    EXPECT_FALSE(overlay_->areHintsShowing());
    EXPECT_FALSE(overlay_->isVisible());
    EXPECT_EQ(overlay_->getOpacity(), 0.0f) << "no fade on cancel";
    EXPECT_TRUE(overlay_->getEntries().empty());
}

TEST_F(ShortcutHintOverlayTest, LosingWindowFocusHidesTheHintsAtOnce) {
    holdCmdFor(500.0);
    ASSERT_TRUE(overlay_->areHintsShowing());
    overlay_->globalFocusChanged(nullptr);
    EXPECT_FALSE(overlay_->areHintsShowing());
    EXPECT_FALSE(overlay_->isVisible());

    overlay_->modifierKeysChanged(kCmdOnly);
    nowMs_ += 600.0;
    overlay_->modifierKeysChanged(kCmdOnly);
    EXPECT_FALSE(overlay_->areHintsShowing()) << "same hold: stays cancelled until Cmd is released";
}

TEST_F(ShortcutHintOverlayTest, ChangingFocusBetweenComponentsDoesNotCancel) {
    holdCmdFor(500.0);
    overlay_->globalFocusChanged(&newButton_);
    EXPECT_TRUE(overlay_->areHintsShowing());
}

TEST_F(ShortcutHintOverlayTest, AMouseButtonDownCancels) {
    holdCmdFor(500.0);
    ASSERT_TRUE(overlay_->areHintsShowing());
    overlay_->modifierKeysChanged(juce::ModifierKeys(kCmd | juce::ModifierKeys::leftButtonModifier));
    EXPECT_FALSE(overlay_->areHintsShowing());
}

TEST_F(ShortcutHintOverlayTest, CmdWithAnotherModifierNeverStartsTheDelay) {
    overlay_->modifierKeysChanged(juce::ModifierKeys(kCmd | juce::ModifierKeys::shiftModifier));
    EXPECT_FALSE(overlay_->isPending());
}

TEST_F(ShortcutHintOverlayTest, ReleasingCmdBeforeTheDelayCancelsThePendingShow) {
    overlay_->modifierKeysChanged(kCmdOnly);
    nowMs_ += 300.0;
    overlay_->modifierKeysChanged(kNoMods);
    EXPECT_FALSE(overlay_->isPending());
    nowMs_ += 600.0;
    overlay_->modifierKeysChanged(kNoMods);
    EXPECT_FALSE(overlay_->areHintsShowing());
}

TEST_F(ShortcutHintOverlayTest, ReleasingCmdHidesTheHints) {
    holdCmdFor(500.0);
    ASSERT_TRUE(overlay_->areHintsShowing());
    overlay_->modifierKeysChanged(kNoMods);
    EXPECT_FALSE(overlay_->areHintsShowing()) << "no window on screen to fade against: lands immediately";
    EXPECT_FALSE(overlay_->isVisible());
}

TEST_F(ShortcutHintOverlayTest, OnlyShowingComponentsGetAHint) {
    undoButton_.setVisible(false);
    holdCmdFor(500.0);
    ASSERT_TRUE(overlay_->areHintsShowing());
    EXPECT_EQ(overlay_->getEntries().size(), 2u);
}

TEST_F(ShortcutHintOverlayTest, AComponentCoveredByAnotherIsSkipped) {
    juce::TextButton cover("cover");
    host_.addAndMakeVisible(cover);
    cover.setBounds(undoButton_.getBounds());
    holdCmdFor(500.0);
    EXPECT_EQ(overlay_->getEntries().size(), 2u);
}

TEST_F(ShortcutHintOverlayTest, AnUnboundActionGetsNoHint) {
    shortcuts_.setBinding("undo", juce::KeyPress());
    holdCmdFor(500.0);
    EXPECT_EQ(overlay_->getEntries().size(), 2u);
}

TEST_F(ShortcutHintOverlayTest, BubblesShowTheBoundKeyUnderTheButton) {
    holdCmdFor(500.0);
    const auto expected = synth::ui::hint::formatKeyCapTextForPlatform(shortcuts_.getBinding("newPatch"));
    ASSERT_FALSE(expected.isEmpty());
    EXPECT_EQ(textFor(newButton_), expected);
    for (const auto& e : overlay_->getEntries()) {
        EXPECT_FALSE(e.isPill);
        EXPECT_EQ(e.bounds.getHeight(), synth::theme::AppLookAndFeel::kKeyCapHeight);
    }
}

TEST_F(ShortcutHintOverlayTest, ARebindChangesTheHintTextBothBeforeAndWhileShowing) {
    shortcuts_.setBinding("newPatch", juce::KeyPress('j', kCmd, 0));
    holdCmdFor(500.0);
    EXPECT_EQ(textFor(newButton_), synth::ui::hint::formatKeyCapTextForPlatform(juce::KeyPress('j', kCmd, 0)));

    shortcuts_.setBinding("newPatch", juce::KeyPress('h', kCmd, 0));
    EXPECT_EQ(textFor(newButton_), synth::ui::hint::formatKeyCapTextForPlatform(juce::KeyPress('h', kCmd, 0)))
        << "a rebind while the hints are up updates them";
}

TEST_F(ShortcutHintOverlayTest, TheOverlayNeverTakesClicksAndIsHiddenFromAccessibility) {
    bool allowsClicks = true, allowsChildClicks = true;
    overlay_->getInterceptsMouseClicks(allowsClicks, allowsChildClicks);
    EXPECT_FALSE(allowsClicks);
    EXPECT_FALSE(allowsChildClicks);
    EXPECT_FALSE(overlay_->hitTest(10, 10));
    EXPECT_FALSE(overlay_->isAccessible());
    EXPECT_FALSE(overlay_->getWantsKeyboardFocus());

    host_.setVisible(true); // getComponentAt() only descends into a visible component
    holdCmdFor(500.0);
    EXPECT_EQ(host_.getComponentAt(newButton_.getBounds().getCentre()), &newButton_);
}

TEST_F(ShortcutHintOverlayTest, ShowingNeverMovesOrResizesAnything) {
    const auto before = newButton_.getBounds();
    holdCmdFor(500.0);
    EXPECT_EQ(newButton_.getBounds(), before);
    EXPECT_EQ(overlay_->getBounds(), host_.getLocalBounds());
    host_.setSize(900, 700);
    EXPECT_EQ(overlay_->getBounds(), host_.getLocalBounds()) << "tracks the host's size";
}

TEST_F(ShortcutHintOverlayTest, HiddenDockShowsARowOfPillsInTabOrderAlongTheBottomEdge) {
    juce::Component statusBar;
    host_.addAndMakeVisible(statusBar);
    statusBar.setBounds(0, 576, 800, 24);
    juce::TextButton timelineTab("Timeline"), mixerTab("Mixer");
    overlay_->setDockSource([&] {
        synth::ui::DockHintInfo info;
        info.open = false;
        info.statusBar = &statusBar;
        info.toggle = &panelButton_;
        info.toggleActionId = "toggleBottomPanel";
        info.toggleLabel = "Show Panel";
        info.tabs = {{&timelineTab, "showDockTab1", "Timeline"}, {&mixerTab, "showDockTab2", "Mixer"}};
        return info;
    });
    holdCmdFor(500.0);
    ASSERT_TRUE(overlay_->areHintsShowing());

    std::vector<ShortcutHintOverlay::Entry> pills;
    for (const auto& e : overlay_->getEntries())
        if (e.isPill)
            pills.push_back(e);
    ASSERT_EQ(pills.size(), 3u);
    EXPECT_EQ(pills[0].label, "Show Panel");
    EXPECT_EQ(pills[1].label, "Timeline");
    EXPECT_EQ(pills[2].label, "Mixer");
    for (size_t i = 0; i < pills.size(); ++i) {
        EXPECT_EQ(pills[i].bounds.getBottom(), 576 - synth::ui::hint::kRowBottomMargin);
        EXPECT_TRUE(pills[i].bounds.contains(pills[i].cap));
        if (i > 0)
            EXPECT_GT(pills[i].bounds.getX(), pills[i - 1].bounds.getRight());
    }
    EXPECT_NEAR(pills.front().bounds.getX(), host_.getWidth() - pills.back().bounds.getRight(), 2);
}

TEST_F(ShortcutHintOverlayTest, OpenDockPutsTheBubbleInsideEachTab) {
    juce::Component dock;
    host_.addAndMakeVisible(dock);
    dock.setBounds(0, 380, 800, 220);
    juce::TextButton tab("Timeline");
    dock.addAndMakeVisible(tab);
    tab.setBounds(0, 4, 260, 18);
    overlay_->setDockSource([&] {
        synth::ui::DockHintInfo info;
        info.open = true;
        info.dock = &dock;
        info.tabs = {{&tab, "showDockTab1", "Timeline"}};
        return info;
    });
    holdCmdFor(500.0);

    const auto tabBounds = host_.getLocalArea(&tab, tab.getLocalBounds());
    bool found = false;
    for (const auto& e : overlay_->getEntries())
        if (tabBounds.contains(e.bounds)) {
            found = true;
            EXPECT_EQ(e.bounds.getHeight(), synth::theme::AppLookAndFeel::kKeyCapCompactHeight);
            EXPECT_GT(e.bounds.getX(), tabBounds.getCentreX()) << "after the centred tab name";
        }
    EXPECT_TRUE(found);
}

TEST(ShortcutHintKeyCap, RendersARaisedCapIntoASoftwareImage) {
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(synth::theme::makeObsidian());
    const auto& colors = lf.getTheme().colors;

    const juce::String text = "T";
    const int w = lf.getShortcutKeyCapWidth(text);
    EXPECT_GE(w, synth::theme::AppLookAndFeel::kKeyCapMinWidth);

    // SoftwareImageType: the default (native) image type on Windows is Direct2D-backed.
    juce::Image img(juce::Image::ARGB, w + 20, 40, true, juce::SoftwareImageType());
    {
        juce::Graphics g(img);
        lf.drawShortcutKeyCap(g, {10, 10, w, synth::theme::AppLookAndFeel::kKeyCapHeight}, text);
    }

    EXPECT_EQ(img.getPixelAt(0, 0).getAlpha(), 0) << "nothing outside the cap and its shadow";
    EXPECT_EQ(img.getPixelAt(10 + 3, 10 + 3), colors.surfaceHi) << "the key face";
    EXPECT_EQ(img.getPixelAt(10 + w / 2, 10 + synth::theme::AppLookAndFeel::kKeyCapHeight - 1), colors.textDisabled)
        << "the thicker bottom edge is textDisabled, not border (border is nearly the fill on dark themes)";
    EXPECT_EQ(img.getPixelAt(10 + w / 2, 10), colors.textDisabled) << "the outline";
    EXPECT_NE(colors.textDisabled, colors.surfaceHi);
    EXPECT_GT(img.getPixelAt(10 + w / 2, 10 + synth::theme::AppLookAndFeel::kKeyCapHeight).getAlpha(), 0)
        << "the soft shadow under the cap";

    bool hasLabelPixel = false;
    for (int y = 12; y < 26 && !hasLabelPixel; ++y)
        for (int x = 12; x < 10 + w - 2 && !hasLabelPixel; ++x)
            hasLabelPixel = img.getPixelAt(x, y).getBrightness() > colors.surfaceHi.getBrightness() + 0.2f;
    EXPECT_TRUE(hasLabelPixel) << "the key text is drawn in the primary text colour";
}

TEST(ShortcutHintKeyCap, IsBiggerThanItWas) {
    using LnF = synth::theme::AppLookAndFeel;
    EXPECT_EQ(LnF::kKeyCapHeight, 20);
    EXPECT_EQ(LnF::kKeyCapMinWidth, 20);
    EXPECT_EQ(LnF::kKeyCapSidePadding, 6);
    EXPECT_EQ(LnF::kKeyCapCompactHeight, 15);

    LnF lf;
    lf.applyTheme(synth::theme::makeObsidian());
    const auto& type = lf.getTheme().type;
    EXPECT_TRUE(lf.getShortcutKeyCapFont().isBold()) << "the medium cut is selected through the bold request";
    EXPECT_EQ(lf.getShortcutKeyCapFont().getTypefaceName(), type.monoFamily);
    EXPECT_GE(lf.getShortcutKeyCapWidth("T"), LnF::kKeyCapMinWidth);
    EXPECT_GE(lf.getShortcutKeyCapWidth("T", true), LnF::kKeyCapMinWidth);
    EXPECT_GT(lf.getShortcutKeyCapWidth("Ctrl+Shift+Z"), lf.getShortcutKeyCapWidth("Z"));
    EXPECT_GT(lf.getShortcutKeyCapFont().getHeight(), lf.getShortcutKeyCapFont(true).getHeight())
        << "the in-tab cap's text is a point smaller";
}

TEST(ShortcutHintKeyCap, CompactCapPaintsAnOutlineToo) {
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(synth::theme::makeObsidian());
    const auto& colors = lf.getTheme().colors;
    const int h = synth::theme::AppLookAndFeel::kKeyCapCompactHeight;
    const int w = lf.getShortcutKeyCapWidth("1", true);
    juce::Image img(juce::Image::ARGB, w + 20, 40, true, juce::SoftwareImageType());
    {
        juce::Graphics g(img);
        lf.drawShortcutKeyCap(g, {10, 10, w, h}, "1", true);
    }
    EXPECT_EQ(img.getPixelAt(10 + w / 2, 10 + h - 1), colors.textDisabled);
}

TEST_F(ShortcutHintOverlayTest, EachBubbleGrowsOutOfItsButtonAndSettlesOnItsTarget) {
    holdCmdFor(500.0);
    ASSERT_EQ(overlay_->getEntries().size(), 3u);
    EXPECT_FLOAT_EQ(overlay_->getOpacity(), 1.0f) << "headless: lands settled";
    for (const auto& e : overlay_->getEntries()) {
        EXPECT_EQ(e.cap, e.bounds);
        EXPECT_FALSE(e.isPill);
        EXPECT_FALSE(e.compact);
    }
    // Every button is 40x40 at y 4, so its centre is 20 px below the top.
    for (auto* button : {&newButton_, &undoButton_, &panelButton_}) {
        const auto anchor = host_.getLocalArea(button, button->getLocalBounds());
        bool found = false;
        for (const auto& e : overlay_->getEntries())
            if (e.bounds.getCentreX() == anchor.getCentreX()) {
                found = true;
                EXPECT_EQ(e.origin, anchor.getCentre().toFloat()) << "the bubble under a button grows from its centre";
            }
        EXPECT_TRUE(found);
    }
}

TEST_F(ShortcutHintOverlayTest, AFlippedBubbleStillGrowsOutOfItsButtonCentre) {
    undoButton_.setBounds(200, 560, 40, 32); // too low for a bubble underneath
    holdCmdFor(500.0);
    const auto anchor = host_.getLocalArea(&undoButton_, undoButton_.getLocalBounds());
    bool found = false;
    for (const auto& e : overlay_->getEntries())
        if (e.bounds.getCentreX() == anchor.getCentreX()) {
            found = true;
            EXPECT_LT(e.bounds.getCentreY(), anchor.getCentreY()) << "flipped above";
            EXPECT_EQ(e.origin, anchor.getCentre().toFloat());
        }
    EXPECT_TRUE(found);
}

TEST_F(ShortcutHintOverlayTest, TabBubbleGrowsOutOfTheTabCentreAndFitsTheStripWithAMargin) {
    juce::Component dock;
    host_.addAndMakeVisible(dock);
    dock.setBounds(0, 380, 800, 220);
    juce::TextButton tab("Timeline");
    dock.addAndMakeVisible(tab);
    // The real strip: 22 px tall, the top 5 belong to the resize handle, so a tab is 17 px.
    tab.setBounds(0, 5, 260, 17);
    overlay_->setDockSource([&] {
        synth::ui::DockHintInfo info;
        info.open = true;
        info.dock = &dock;
        info.tabs = {{&tab, "showDockTab1", "Timeline"}};
        return info;
    });
    holdCmdFor(500.0);

    const auto tabBounds = host_.getLocalArea(&tab, tab.getLocalBounds());
    bool found = false;
    for (const auto& e : overlay_->getEntries())
        if (tabBounds.contains(e.bounds)) {
            found = true;
            EXPECT_TRUE(e.compact);
            EXPECT_EQ(e.origin, tabBounds.toFloat().getCentre());
            EXPECT_GE(e.bounds.getY() - tabBounds.getY(), 1) << "a pixel above the cap";
            EXPECT_GE(tabBounds.getBottom() - e.bounds.getBottom(), 1) << "a pixel below the cap";
        }
    EXPECT_TRUE(found);
}

TEST_F(ShortcutHintOverlayTest, HiddenRowPillsAreTallerAndRiseIntoPlace) {
    juce::Component statusBar;
    host_.addAndMakeVisible(statusBar);
    statusBar.setBounds(0, 576, 800, 24);
    overlay_->setDockSource([&] {
        synth::ui::DockHintInfo info;
        info.open = false;
        info.statusBar = &statusBar;
        info.toggle = &panelButton_;
        info.toggleActionId = "toggleBottomPanel";
        info.toggleLabel = "Show Panel";
        return info;
    });
    holdCmdFor(500.0);
    bool found = false;
    for (const auto& e : overlay_->getEntries())
        if (e.isPill) {
            found = true;
            EXPECT_EQ(e.bounds.getHeight(), synth::ui::hint::kPillHeight);
            EXPECT_EQ(e.cap.getHeight(), synth::theme::AppLookAndFeel::kKeyCapHeight);
            EXPECT_TRUE(e.bounds.contains(e.cap));
            EXPECT_FLOAT_EQ(e.origin.x, e.bounds.toFloat().getCentreX());
            EXPECT_FLOAT_EQ(e.origin.y, e.bounds.toFloat().getCentreY() + 12.0f);
        }
    EXPECT_TRUE(found);
}

TEST_F(ShortcutHintOverlayTest, TheTweenTimingsAreOneSixtyInAndOneTenOut) {
    EXPECT_DOUBLE_EQ(ShortcutHintOverlay::kFadeInMs, 160.0);
    EXPECT_DOUBLE_EQ(ShortcutHintOverlay::kFadeOutMs, 110.0);
    EXPECT_DOUBLE_EQ(ShortcutHintOverlay::kShowDelayMs, 500.0);
}

// Holding Cmd to wheel- or pinch-zoom must not bring every key cap up over what is being zoomed.
TEST_F(ShortcutHintOverlayTest, ScrollingOrPinchingWithCmdHeldSpendsTheHold) {
    const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), {}, kCmdOnly, 0.0f, 0.0f, 0.0f, 0.0f,
                             0.0f, &host_, &host_, juce::Time(), {}, juce::Time(), 0, false);
    juce::MouseListener& listener = *overlay_; // how the desktop delivers them
    for (const bool pinch : {false, true}) {
        overlay_->modifierKeysChanged(kNoMods);
        overlay_->modifierKeysChanged(kCmdOnly);
        ASSERT_TRUE(overlay_->isPending()) << pinch;
        if (pinch)
            listener.mouseMagnify(e, 1.1f);
        else
            listener.mouseWheelMove(e, juce::MouseWheelDetails{});
        EXPECT_FALSE(overlay_->isPending()) << pinch;
        nowMs_ += 900.0;
        overlay_->modifierKeysChanged(kCmdOnly);
        EXPECT_FALSE(overlay_->areHintsShowing()) << pinch;
    }
}
