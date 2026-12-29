// ToolbarKeyboardTests.cpp -- the toolbar's roving keyboard focus (docs/layout/chrome.md#toolbar-keyboard-access):
// real juce::KeyPress objects through ToolbarComponent::keyPressed, asserting which button's onClick ran.
#include "UI/Chrome/ToolbarComponent.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusRing.h"
#include <array>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace {

class ToolbarKeyboardTest : public ::testing::Test {
protected:
    ToolbarKeyboardTest() {
        parent_.addAndMakeVisible(toolbar_);
        std::array<juce::DrawableButton*, ToolbarComponent::NumSlots> ptrs{};
        for (int slot = 0; slot < ToolbarComponent::NumSlots; ++slot) {
            auto& b = buttons_[(size_t)slot];
            b = std::make_unique<juce::DrawableButton>("b" + juce::String(slot), juce::DrawableButton::ImageFitted);
            b->setTitle("Button " + juce::String(slot));
            b->onClick = [this, slot] { clicked_.push_back(slot); };
            parent_.addAndMakeVisible(*b);
            ptrs[(size_t)slot] = b.get();
        }
        toolbar_.setButtons(ptrs);
        parent_.setSize(1600, 40);
        toolbar_.setBounds(0, 0, 1600, 40);
        toolbar_.layoutButtons(toolbar_.getLocalBounds());
    }

    bool press(int keyCode, juce::ModifierKeys mods = {}) {
        return toolbar_.keyPressed(juce::KeyPress(keyCode, mods, 0));
    }
    juce::DrawableButton& button(int slot) { return *buttons_[(size_t)slot]; }

    juce::Component parent_;
    ToolbarComponent toolbar_;
    std::array<std::unique_ptr<juce::DrawableButton>, ToolbarComponent::NumSlots> buttons_;
    std::vector<int> clicked_;
};

} // namespace

TEST_F(ToolbarKeyboardTest, RingStartsOnTheFirstButton) {
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Library);
}

TEST_F(ToolbarKeyboardTest, RightAndLeftMoveTheRingAndReturnPressesTheRingedButton) {
    EXPECT_TRUE(press(juce::KeyPress::rightKey));
    EXPECT_TRUE(press(juce::KeyPress::rightKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Save);
    EXPECT_TRUE(press(juce::KeyPress::leftKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::New);

    EXPECT_TRUE(press(juce::KeyPress::returnKey));
    EXPECT_EQ(clicked_, std::vector<int>{ToolbarComponent::New});
}

TEST_F(ToolbarKeyboardTest, SpacePressesTheRingedButtonToo) {
    press(juce::KeyPress::endKey);
    EXPECT_TRUE(press(juce::KeyPress::spaceKey));
    EXPECT_EQ(clicked_, std::vector<int>{ToolbarComponent::ToggleTheme});
}

TEST_F(ToolbarKeyboardTest, HomeAndEndJumpToTheFirstAndLastButton) {
    press(juce::KeyPress::endKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::ToggleTheme);
    press(juce::KeyPress::homeKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Library);
}

TEST_F(ToolbarKeyboardTest, ArrowsGoRoundAtBothEnds) {
    EXPECT_TRUE(press(juce::KeyPress::leftKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::ToggleTheme);
    EXPECT_TRUE(press(juce::KeyPress::rightKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Library);
}

TEST_F(ToolbarKeyboardTest, GoingRoundSkipsAGreyedButtonAtEachEnd) {
    button(ToolbarComponent::Library).setEnabled(false);
    button(ToolbarComponent::ToggleTheme).setEnabled(false);
    press(juce::KeyPress::homeKey);
    ASSERT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::New);
    press(juce::KeyPress::leftKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::ToggleBottomPanel);
    press(juce::KeyPress::rightKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::New);
}

TEST_F(ToolbarKeyboardTest, TheOnlyUsableButtonKeepsTheRing) {
    for (auto& b : buttons_)
        b->setEnabled(false);
    button(ToolbarComponent::Save).setEnabled(true);
    for (const int key :
         {juce::KeyPress::leftKey, juce::KeyPress::rightKey, juce::KeyPress::homeKey, juce::KeyPress::endKey}) {
        EXPECT_TRUE(press(key));
        EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Save);
    }
}

TEST_F(ToolbarKeyboardTest, DownAndEscapeLeaveThroughTheOwner) {
    EXPECT_FALSE(press(juce::KeyPress::downKey)) << "no owner to take the keys: they bubble on";
    int left = 0;
    toolbar_.onLeave = [&] {
        ++left;
        return true;
    };
    EXPECT_TRUE(press(juce::KeyPress::downKey));
    EXPECT_TRUE(press(juce::KeyPress::escapeKey));
    EXPECT_EQ(left, 2);
    EXPECT_FALSE(press(juce::KeyPress::tabKey)) << "Tab is the region cycle's";
}

TEST_F(ToolbarKeyboardTest, HiddenAndDisabledButtonsAreSkipped) {
    button(ToolbarComponent::New).setVisible(false);
    button(ToolbarComponent::Save).setEnabled(false);

    press(juce::KeyPress::rightKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Load);

    button(ToolbarComponent::ToggleTheme).setEnabled(false);
    press(juce::KeyPress::endKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::ToggleBottomPanel);
}

TEST_F(ToolbarKeyboardTest, ModifiedKeysAreLeftForTheAppShortcuts) {
    EXPECT_FALSE(press(juce::KeyPress::rightKey, juce::ModifierKeys::commandModifier));
    EXPECT_FALSE(press(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier));
    EXPECT_FALSE(press('a'));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Library);
    EXPECT_TRUE(clicked_.empty());
}

TEST_F(ToolbarKeyboardTest, RingResumesOnTheLastUsedButtonWhenFocusReturns) {
    press(juce::KeyPress::rightKey);
    press(juce::KeyPress::rightKey);
    press(juce::KeyPress::rightKey);
    toolbar_.focusLost(juce::Component::focusChangedByTabKey);
    toolbar_.focusGained(juce::Component::focusChangedByTabKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Load);
}

TEST_F(ToolbarKeyboardTest, RingPassesToANeighbourWhenItsButtonStopsBeingNavigable) {
    button(ToolbarComponent::Undo).onClick = [this] { button(ToolbarComponent::Undo).setEnabled(false); };
    for (int i = 0; i < (int)ToolbarComponent::Undo; ++i)
        press(juce::KeyPress::rightKey);
    ASSERT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Undo);

    press(juce::KeyPress::returnKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)ToolbarComponent::Redo) << "not back on the first button";
}

TEST_F(ToolbarKeyboardTest, NothingIsHandledWhenNoButtonIsNavigable) {
    for (auto& b : buttons_)
        b->setEnabled(false);
    EXPECT_EQ(toolbar_.getFocusedSlot(), -1);
    EXPECT_FALSE(press(juce::KeyPress::rightKey));
    EXPECT_FALSE(press(juce::KeyPress::returnKey));
}

TEST_F(ToolbarKeyboardTest, FocusedButtonNameFollowsTheRingAndButtonsDoNotTakeFocusThemselves) {
    EXPECT_EQ(toolbar_.getFocusedButtonName(), "Button 0");
    press(juce::KeyPress::rightKey);
    EXPECT_EQ(toolbar_.getFocusedButtonName(), "Button 1");

    EXPECT_TRUE(toolbar_.getWantsKeyboardFocus());
    EXPECT_FALSE(toolbar_.getTitle().isEmpty());
    for (auto& b : buttons_)
        EXPECT_FALSE(b->getWantsKeyboardFocus()) << "the toolbar is the one Tab stop";
}

// Regression test for FRO2239: a ringed button showed the bold ring and the thin outline of the whole bar at once.
TEST_F(ToolbarKeyboardTest, AFocusedBarShowsOneRingOnTheButtonAndNoOutlineRoundTheBar) {
    auto render = [this](bool outline) {
        juce::Image image(juce::Image::ARGB, toolbar_.getWidth(), toolbar_.getHeight(), true,
                          juce::SoftwareImageType());
        juce::Graphics g(image);
        synth::ui::setFocusRingsShownForTest(true);
        synth::ui::regionOutlinesShownForTest() = outline;
        toolbar_.paintOverChildren(g);
        synth::ui::regionOutlinesShownForTest() = false;
        synth::ui::setFocusRingsShownForTest(false);
        return image;
    };
    const auto ringOnly = render(false);
    const auto both = render(true);
    for (int y = 0; y < ringOnly.getHeight(); ++y)
        for (int x = 0; x < ringOnly.getWidth(); ++x)
            ASSERT_EQ(ringOnly.getPixelAt(x, y), both.getPixelAt(x, y))
                << "the region outline paints at " << x << "," << y << " beside the button's ring";
}

// Regression test for FRO2498: the ring was drawn 2 px outside a button that spans the bar's full height, so the bar
// clipped its top and bottom and only the two sides showed (the Feedback button).
TEST_F(ToolbarKeyboardTest, TheRingShowsAllFourSidesOnEveryButton) {
    synth::ui::setFocusRingsShownForTest(true);
    press(juce::KeyPress::homeKey);
    for (int step = 0; step < ToolbarComponent::NumSlots; ++step, press(juce::KeyPress::rightKey)) {
        const int slot = toolbar_.getFocusedSlot();
        ASSERT_EQ(slot, step);
        juce::Image image(juce::Image::ARGB, toolbar_.getWidth(), toolbar_.getHeight(), true,
                          juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            toolbar_.paintOverChildren(g);
        }
        const auto b = button(slot).getBounds();
        ASSERT_EQ(b.getHeight(), toolbar_.getHeight()) << "the case under test: a button as tall as the bar";
        const int cx = b.getCentreX(), cy = b.getCentreY();
        auto inked = [&image](juce::Rectangle<int> area) {
            area = area.getIntersection(image.getBounds());
            for (int y = area.getY(); y < area.getBottom(); ++y)
                for (int x = area.getX(); x < area.getRight(); ++x)
                    if (image.getPixelAt(x, y).getAlpha() > 0x80)
                        return true;
            return false;
        };
        EXPECT_TRUE(inked({cx - 2, 0, 5, 2})) << "slot " << slot << ": no top edge";
        EXPECT_TRUE(inked({cx - 2, image.getHeight() - 2, 5, 2})) << "slot " << slot << ": no bottom edge";
        EXPECT_TRUE(inked({b.getX() - 3, cy - 2, 3, 5})) << "slot " << slot << ": no left edge";
        EXPECT_TRUE(inked({b.getRight(), cy - 2, 3, 5})) << "slot " << slot << ": no right edge";
    }
    synth::ui::setFocusRingsShownForTest(false);
}
