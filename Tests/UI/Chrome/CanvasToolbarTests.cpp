// CanvasToolbarTests.cpp -- the canvas's own toolbar (docs/layout/chrome.md#canvas-toolbar): where it sits as the
// canvas's top row in the main area and in the bottom panel, what it holds, its one-Tab-stop keyboard, the canvas keys
// that reveal a hidden canvas, and the "Show button labels" switch that takes the captions off it and the top bar.
#include "../../App/MainComponent/MainComponentTestFixture.h"
#include "../../TestSettingsHelpers.h"
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Chrome/CanvasToolbar/CanvasToolbar.h"
#include "UI/Chrome/CanvasToolbar/ToolbarLabelsPreference.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusRing.h"
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <vector>

namespace {

using synth::ui::BottomDockComponent;
using synth::ui::CanvasToolbar;
using Tab = BottomDockComponent::Tab;

bool press(CanvasToolbar& toolbar, int keyCode, juce::ModifierKeys mods = {}) {
    return toolbar.keyPressed(juce::KeyPress(keyCode, mods, 0));
}

// ---- The component alone ------------------------------------------------------------------------------------------

class CanvasToolbarKeysTest : public ::testing::Test {
protected:
    CanvasToolbarKeysTest() {
        toolbar_.setBounds(0, 0, 400, CanvasToolbar::kHeight);
        for (int slot = 0; slot < CanvasToolbar::NumSlots; ++slot)
            toolbar_.buttonAt((CanvasToolbar::Slot)slot).onClick = [this, slot] { clicked_.push_back(slot); };
    }

    CanvasToolbar toolbar_;
    std::vector<int> clicked_;
};

} // namespace

// Regression test for FRO2239: a ringed button showed the bold ring and the thin outline of the whole strip at once.
TEST_F(CanvasToolbarKeysTest, AFocusedStripShowsOneRingOnTheButtonAndNoOutlineRoundTheStrip) {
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

TEST_F(CanvasToolbarKeysTest, TheRingStartsOnTheFirstButtonAndArrowsGoRoundAtTheEnds) {
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Add);
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::rightKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::AutoArrange);
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::rightKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Minimap);
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::rightKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Matrix);
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::rightKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Add) << "past the right end";
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::homeKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Add);
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::leftKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Matrix) << "past the left end";
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::endKey));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Matrix);
}

TEST_F(CanvasToolbarKeysTest, GoingRoundSkipsAGreyedButtonAtEachEndAndTheOnlyUsableOneKeepsTheRing) {
    toolbar_.addButton().setEnabled(false);
    toolbar_.matrixButton().setEnabled(false);
    press(toolbar_, juce::KeyPress::homeKey);
    press(toolbar_, juce::KeyPress::leftKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Minimap);
    press(toolbar_, juce::KeyPress::rightKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::AutoArrange);

    toolbar_.minimapButton().setEnabled(false);
    press(toolbar_, juce::KeyPress::rightKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::AutoArrange);
    toolbar_.autoArrangeButton().setEnabled(false);
    EXPECT_EQ(toolbar_.getFocusedSlot(), -1);
    EXPECT_FALSE(press(toolbar_, juce::KeyPress::rightKey));
}

TEST_F(CanvasToolbarKeysTest, DownAndEscapeLeaveThroughTheOwner) {
    EXPECT_FALSE(press(toolbar_, juce::KeyPress::escapeKey));
    int left = 0;
    toolbar_.onLeave = [&] {
        ++left;
        return true;
    };
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::downKey));
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::escapeKey));
    EXPECT_EQ(left, 2);
    EXPECT_FALSE(press(toolbar_, juce::KeyPress::tabKey));
}

TEST_F(CanvasToolbarKeysTest, SpaceAndReturnPressTheRingedButton) {
    press(toolbar_, juce::KeyPress::rightKey);
    press(toolbar_, juce::KeyPress::rightKey);
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::returnKey));
    EXPECT_TRUE(press(toolbar_, juce::KeyPress::spaceKey));
    EXPECT_EQ(clicked_, (std::vector<int>{CanvasToolbar::Minimap, CanvasToolbar::Minimap}));
}

TEST_F(CanvasToolbarKeysTest, ADisabledButtonIsSkippedAndModifiedChordsBubbleUp) {
    toolbar_.minimapButton().setEnabled(false);
    toolbar_.focusSlot(CanvasToolbar::AutoArrange);
    press(toolbar_, juce::KeyPress::rightKey);
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Matrix) << "the greyed Minimap is not a stop";
    EXPECT_FALSE(press(toolbar_, juce::KeyPress::leftKey, juce::ModifierKeys::commandModifier));
    EXPECT_EQ(toolbar_.getFocusedSlot(), (int)CanvasToolbar::Matrix);
}

TEST_F(CanvasToolbarKeysTest, TheButtonsGiveUpFocusSoTheToolbarIsTheOnlyTabStop) {
    EXPECT_TRUE(toolbar_.getWantsKeyboardFocus());
    for (int slot = 0; slot < CanvasToolbar::NumSlots; ++slot)
        EXPECT_FALSE(toolbar_.buttonAt((CanvasToolbar::Slot)slot).getWantsKeyboardFocus());
    EXPECT_FALSE(toolbar_.getTitle().isEmpty());
}

TEST_F(CanvasToolbarKeysTest, IconOnlyNarrowsTheButtons) {
    toolbar_.resized();
    const int labelled = toolbar_.autoArrangeButton().getWidth();
    toolbar_.setIconOnly(true);
    EXPECT_LT(toolbar_.autoArrangeButton().getWidth(), labelled);
    toolbar_.setIconOnly(false);
    EXPECT_EQ(toolbar_.autoArrangeButton().getWidth(), labelled);
}

TEST_F(CanvasToolbarKeysTest, AddIsTheFirstOfFourSlots) {
    EXPECT_EQ((int)CanvasToolbar::NumSlots, 4);
    EXPECT_EQ((int)CanvasToolbar::Add, 0);
    EXPECT_EQ(&toolbar_.buttonAt(CanvasToolbar::Add), &toolbar_.addButton());
    EXPECT_EQ(toolbar_.addButton().getComponentID(), "canvasToolbar:add");
    EXPECT_LT(toolbar_.addButton().getX(), toolbar_.autoArrangeButton().getX());
}

TEST_F(CanvasToolbarKeysTest, IconOnlyLaysFourButtonsOutWithoutOverlap) {
    for (const bool iconOnly : {false, true}) {
        toolbar_.setIconOnly(iconOnly);
        for (int a = 0; a + 1 < CanvasToolbar::NumSlots; ++a) {
            const auto left = toolbar_.buttonAt((CanvasToolbar::Slot)a).getBounds();
            const auto right = toolbar_.buttonAt((CanvasToolbar::Slot)(a + 1)).getBounds();
            EXPECT_FALSE(left.getWidth() == 0) << a;
            EXPECT_LE(left.getRight(), right.getX()) << "slot " << a << " iconOnly " << iconOnly;
        }
        EXPECT_LE(toolbar_.matrixButton().getRight(), toolbar_.getWidth());
    }
}

// ---- Inside the window ---------------------------------------------------------------------------------------------

namespace {

class CanvasToolbarWindowTest : public MainComponentTest {
protected:
    void SetUp() override {
        MainComponentTest::SetUp();
        guard_.emplace(juce::StringArray{synth::ui::kShowToolbarLabelsKey});
        tabGuard_.emplace();
        mc_ = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
        mc_->setSize(1400, 900);
        mc_->newPatchForTest();
    }
    void TearDown() override {
        mc_.reset();
        tabGuard_.reset();
        guard_.reset();
        MainComponentTest::TearDown();
    }

    BottomDockComponent& dock() { return mc_->getBottomDock(); }
    CanvasToolbar& strip() { return mc_->getCanvasToolbar(); }
    GraphEditor& canvas() { return mc_->getGraphEditor(); }

    void setShowLabels(bool shown) {
        auto* settings = mc_->getAppPropertiesForTest().getUserSettings();
        settings->setValue(synth::ui::kShowToolbarLabelsKey, shown);
        settings->sendSynchronousChangeMessage(); // what the app's settings broadcast does, without the message loop
    }

    juce::Array<juce::Button*> everyButton() {
        juce::Array<juce::Button*> all;
        for (auto* parent : std::initializer_list<juce::Component*>{mc_.get(), &strip()})
            for (auto* child : parent->getChildren())
                if (auto* b = dynamic_cast<synth::ui::ToolbarButton*>(child))
                    all.add(b);
        return all;
    }

    std::optional<synth::test::PersistedKeysGuard> guard_;
    std::optional<BottomDockActiveTabResetGuardMDT> tabGuard_;
    std::unique_ptr<MainComponent> mc_;
};

} // namespace

TEST_F(CanvasToolbarWindowTest, TheFourButtonsAreOnTheCanvasToolbarAndNotOnTheTopBar) {
    for (const char* id : {"canvasToolbar:add", "autoArrangeButton", "toggleMinimap", "toggleModMatrix"}) {
        EXPECT_NE(strip().findChildWithID(id), nullptr) << id << " is on the canvas toolbar";
        EXPECT_EQ(mc_->findChildWithID(id), nullptr) << id << " left the window's own children";
    }
    EXPECT_EQ(mc_->getToolbar().getFocusedSlot(), (int)ToolbarComponent::Library);
}

TEST_F(CanvasToolbarWindowTest, InTheMainAreaItIsTheCanvasTopRow) {
    ASSERT_TRUE(strip().isVisible());
    EXPECT_EQ(strip().getHeight(), CanvasToolbar::kHeight);
    EXPECT_EQ(strip().getX(), canvas().getX());
    EXPECT_EQ(strip().getWidth(), canvas().getWidth());
    EXPECT_EQ(strip().getBottom(), canvas().getY()) << "the canvas starts right under the strip";
    EXPECT_GT(strip().getY(), mc_->getToolbar().getY()) << "under the top bar";
}

TEST_F(CanvasToolbarWindowTest, ItTravelsWithTheCanvasIntoTheBottomPanel) {
    mc_->setMainViewForTest(Tab::Timeline);
    EXPECT_FALSE(strip().isVisible()) << "hidden with the canvas while the panel is closed";

    mc_->ensureCanvasShowing();
    ASSERT_TRUE(canvas().isVisible());
    ASSERT_TRUE(strip().isVisible());
    const auto body = dock().getCanvasBodyBounds() + dock().getPosition();
    EXPECT_EQ(strip().getBounds(), dock().getStripAccessoryBounds() + dock().getPosition()) << "the tab strip's end";
    EXPECT_EQ(strip().getWidth(), CanvasToolbar::stripWidth());
    EXPECT_EQ(canvas().getBounds(), body) << "the whole body: no second header row";

    dock().setActiveTab(Tab::Mixer);
    EXPECT_FALSE(strip().isVisible()) << "another tab: the canvas and its toolbar are both gone";

    mc_->setMainViewForTest(Tab::Canvas);
    EXPECT_TRUE(strip().isVisible());
    EXPECT_EQ(strip().getBottom(), canvas().getY());
}

TEST_F(CanvasToolbarWindowTest, InTheTabStripItIsStillOneTabStopWithTheSameRingAndNames) {
    mc_->setMainViewForTest(Tab::Timeline);
    mc_->ensureCanvasShowing();
    ASSERT_TRUE(strip().isInStrip());
    const auto* region = mc_->getFocusRegionsForTest().findById("canvasToolbar");
    ASSERT_NE(region, nullptr);
    EXPECT_EQ(region->root, &strip());
    EXPECT_TRUE(region->isCurrentlyOpen());
    EXPECT_TRUE(strip().getWantsKeyboardFocus());
    for (int slot = 0; slot < CanvasToolbar::NumSlots; ++slot) {
        auto& b = strip().buttonAt((CanvasToolbar::Slot)slot);
        EXPECT_FALSE(b.getWantsKeyboardFocus()) << "the ring is the only stop";
        EXPECT_FALSE(b.getTitle().isEmpty()) << "the chip keeps its screen-reader name";
        EXPECT_FALSE(b.getTooltip().isEmpty()) << "the chip's tooltip names it, since it has no caption";
        EXPECT_GE(b.getWidth(), 24);
        EXPECT_GE(b.getHeight(), 17) << "a chip that fits the strip's row";
    }
    EXPECT_EQ(strip().getFocusedSlot(), (int)CanvasToolbar::Add);
    EXPECT_TRUE(press(strip(), juce::KeyPress::rightKey));
    EXPECT_TRUE(press(strip(), juce::KeyPress::rightKey));
    EXPECT_EQ(strip().getFocusedSlot(), (int)CanvasToolbar::Minimap);
    EXPECT_FALSE(strip().getFocusedButtonName().isEmpty());
    int clicks = 0;
    strip().minimapButton().onClick = [&] { ++clicks; };
    EXPECT_TRUE(press(strip(), juce::KeyPress::returnKey));
    EXPECT_EQ(clicks, 1) << "Return presses the ringed chip in the strip too";
}

TEST_F(CanvasToolbarWindowTest, TheCanvasKeysBringAHiddenCanvasIntoViewFirst) {
    struct Key {
        juce::CommandID command;
        const char* name;
    };
    for (const auto& key : {Key{AppCommands::autoArrange, "Cmd+L"}, Key{AppCommands::toggleMinimap, "Opt+Cmd+K"},
                            Key{AppCommands::toggleModMatrix, "Cmd+M"}}) {
        mc_->setMainViewForTest(Tab::Timeline);
        if (mc_->isBottomDockConfiguredVisible())
            mc_->simulateToggleBottomPanelClick();
        ASSERT_FALSE(canvas().isVisible()) << key.name;
        ASSERT_TRUE(mc_->getCommandManager().invokeDirectly(key.command, false)) << key.name;
        EXPECT_TRUE(canvas().isVisible()) << key.name << " revealed the canvas";
        EXPECT_EQ(dock().getActiveTab(), Tab::Canvas) << key.name;
        EXPECT_TRUE(strip().isVisible()) << key.name;
        mc_->setMainViewForTest(Tab::Canvas);
    }
}

TEST_F(CanvasToolbarWindowTest, AddingAModuleFromTheLibraryRevealsAHiddenCanvas) {
    mc_->setMainViewForTest(Tab::Timeline);
    ASSERT_FALSE(canvas().isVisible());
    ASSERT_TRUE(static_cast<bool>(mc_->getModuleLibrary().onModuleActivated));
    mc_->getModuleLibrary().onModuleActivated("Oscillator");
    EXPECT_TRUE(canvas().isVisible());
    EXPECT_EQ(dock().getActiveTab(), Tab::Canvas);
}

TEST_F(CanvasToolbarWindowTest, TurningOffShowButtonLabelsLeavesEveryTopBarAndCanvasButtonIconOnly) {
    mc_->setSize(1600, 900);
    ASSERT_FALSE(mc_->getToolbar().isNarrowMode());
    const auto buttons = everyButton();
    ASSERT_EQ(buttons.size(), 16) << "twelve on the top bar, four on the canvas toolbar";
    for (auto* b : buttons)
        EXPECT_FALSE(b->getButtonText().isEmpty()) << b->getComponentID() << " starts with a caption";
    const int labelledWidth = strip().autoArrangeButton().getWidth();

    setShowLabels(false);
    for (auto* b : buttons) {
        EXPECT_TRUE(b->getButtonText().isEmpty()) << b->getComponentID() << " is icon only";
        EXPECT_FALSE(b->getTitle().isEmpty()) << b->getComponentID() << " keeps its screen-reader name";
        EXPECT_FALSE(b->getTooltip().isEmpty()) << b->getComponentID() << " keeps its tooltip";
    }
    EXPECT_LT(strip().autoArrangeButton().getWidth(), labelledWidth);
    // "(Cmd + L)" on the Mac, "(Ctrl + L)" elsewhere.
    EXPECT_TRUE(strip().autoArrangeButton().getTooltip().containsIgnoreCase("+ L)"))
        << strip().autoArrangeButton().getTooltip() << " still names the key";

    setShowLabels(true);
    for (auto* b : buttons)
        EXPECT_FALSE(b->getButtonText().isEmpty()) << b->getComponentID() << " has its caption back";
    EXPECT_EQ(strip().autoArrangeButton().getWidth(), labelledWidth);
}

TEST_F(CanvasToolbarWindowTest, ANarrowWindowStaysIconOnlyWhateverThePreferenceSays) {
    setShowLabels(true);
    mc_->setSize(480, 400);
    ASSERT_TRUE(mc_->getToolbar().isNarrowMode());
    for (auto* b : everyButton())
        EXPECT_TRUE(b->getButtonText().isEmpty()) << b->getComponentID();
    EXPECT_TRUE(strip().isIconOnly());
}

TEST_F(CanvasToolbarWindowTest, AShortCanvasKeepsTheMinimapButtonOn) {
    mc_->setMainViewForTest(Tab::Timeline);
    mc_->ensureCanvasShowing();
    dock().setActiveTab(Tab::Canvas);
    mc_->setSize(1400, 420);
    EXPECT_FALSE(canvas().isMinimapSuppressedBySize());
    EXPECT_TRUE(strip().minimapButton().isEnabled());
    EXPECT_TRUE(strip().minimapButton().getTooltip().contains("Minimap"));
}

TEST_F(CanvasToolbarWindowTest, TheGreyedMinimapKeepsItsExplanationAndIsNotATabStop) {
    mc_->setMainViewForTest(Tab::Timeline);
    mc_->ensureCanvasShowing();
    dock().setActiveTab(Tab::Canvas);
    mc_->setSize(300, 200);
    ASSERT_TRUE(canvas().isMinimapSuppressedBySize())
        << "canvas " << canvas().getWidth() << "x" << canvas().getHeight();
    EXPECT_FALSE(strip().minimapButton().isEnabled());
    EXPECT_EQ(strip().minimapButton().getTooltip(), "Needs a taller canvas");
    strip().focusSlot(CanvasToolbar::AutoArrange);
    press(strip(), juce::KeyPress::rightKey);
    EXPECT_NE(strip().getFocusedSlot(), (int)CanvasToolbar::Minimap);
}

TEST_F(CanvasToolbarWindowTest, TheToolbarIsOneTabStopBetweenTheLibraryAndTheCanvas) {
    auto& regions = mc_->getFocusRegionsForTest();
    const auto* region = regions.findById("canvasToolbar");
    ASSERT_NE(region, nullptr);
    EXPECT_EQ(region->root, &strip());
    EXPECT_TRUE(region->isCurrentlyOpen());
    EXPECT_EQ(regions.nextOpenRegionId("canvasToolbar", true), "canvas");

    mc_->setMainViewForTest(Tab::Timeline);
    // The swap re-registers every region, so the earlier pointer is stale.
    region = regions.findById("canvasToolbar");
    ASSERT_NE(region, nullptr);
    EXPECT_FALSE(region->isCurrentlyOpen()) << "no stop while the canvas is hidden";
}

// The owner's wiring: both toolbars hand the keyboard to what lies under them.
TEST_F(CanvasToolbarWindowTest, DownAndEscapeLeaveEitherToolbarForTheViewUnderIt) {
    juce::StringArray focused;
    mc_->getFocusRegionsForTest().onRegionFocused = [&](const juce::String& id) { focused.add(id); };
    for (const int key : {juce::KeyPress::downKey, juce::KeyPress::escapeKey}) {
        EXPECT_TRUE(mc_->getToolbar().keyPressed(juce::KeyPress(key)));
        EXPECT_TRUE(mc_->getCanvasToolbar().keyPressed(juce::KeyPress(key)));
    }
    EXPECT_EQ(focused.joinIntoString(","), "canvas,canvas,canvas,canvas");
    mc_->getFocusRegionsForTest().onRegionFocused = nullptr;
}
