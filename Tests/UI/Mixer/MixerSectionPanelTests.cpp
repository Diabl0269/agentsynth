// MixerSectionPanelTests.cpp (docs/mixer/panel.md#shared-sections): the shared Inserts/Sends/EQ
// sections across a real docked mixer -- faders line up whatever each column holds, the toolbar's
// section toggles and a hidden section's strip show/hide a section in every column (the EQ one included), a
// divider drag resizes every column in whole rows and grows the bottom dock once the fader is at its
// minimum, a long list scrolls inside its section, and the sections persist app-wide. Real off-screen
// MainComponent, synthesized mouse events into the real handlers.

#include "../../TestSettingsHelpers.h"
#include "../../UniqueTempDir.h"
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../Layout/TrackpadSwipeHarness.h"
#include "../Theme/ThemeSweep/ThemeSweepToolbarHelpers.h"
#include "../Timeline/TimelinePanel/TimelinePanelTestFixture.h"
#include "UI/Chrome/CanvasToolbar/ToolbarLabelsPreference.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelToolbar.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UserSettings.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::MixerSection;
using Layout = synth::ui::MixerSectionLayout;
using Dock = synth::ui::BottomDockComponent;

const juce::StringArray& sectionKeys() {
    static const juce::StringArray keys{Layout::kInsertsHeightKey, Layout::kSendsHeightKey, Layout::kInsertsHiddenKey,
                                        Layout::kSendsHiddenKey, Layout::kEqHiddenKey};
    return keys;
}

juce::MouseEvent eventAt(juce::Component& target, juce::Point<float> pos, juce::Point<float> downPos, int clicks = 1,
                         bool dragged = false) {
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &target, &target, now, downPos, now, clicks, dragged);
}

void click(juce::Component& component) {
    const auto pos = component.getLocalBounds().getCentre().toFloat();
    component.mouseDown(eventAt(component, pos, pos));
    component.mouseUp(eventAt(component, pos, pos));
}

// A pointer at a fixed SCREEN y, expressed in `target`'s current local frame -- `target` may have
// moved since the press (a drag that grows the dock moves the whole panel up).
juce::Point<float> localAtScreenY(juce::Component& target, juce::Point<int> downScreen, int screenY) {
    return target.getLocalPoint(nullptr, juce::Point<int>(downScreen.x, screenY)).toFloat();
}

// Presses on `divider`'s centre, drags the pointer `dy` screen pixels, and optionally releases.
struct DividerDrag {
    juce::Component& divider;
    juce::Point<int> downScreen;
    juce::Point<float> downLocal;

    explicit DividerDrag(juce::Component& d)
        : divider(d)
        , downScreen(d.localPointToGlobal(d.getLocalBounds().getCentre()))
        , downLocal(d.getLocalBounds().getCentre().toFloat()) {
        divider.mouseDown(eventAt(divider, downLocal, downLocal));
    }
    void moveBy(int dy) {
        const auto pos = localAtScreenY(divider, downScreen, downScreen.y + dy);
        divider.mouseDrag(eventAt(divider, pos, downLocal, 1, true));
    }
    void release(int dy) {
        const auto pos = localAtScreenY(divider, downScreen, downScreen.y + dy);
        divider.mouseUp(eventAt(divider, pos, downLocal, 1, true));
    }
};

int yInPanel(synth::ui::MixerPanelComponent& panel, juce::Component& c) {
    return panel.getLocalArea(&c, c.getLocalBounds()).getY();
}

class MixerSectionPanelTest : public TimelinePanelIntegrationTest {
protected:
    void SetUp() override {
        TimelinePanelIntegrationTest::SetUp();
        resetSectionKeys();
    }
    void TearDown() override {
        mc.reset();
        resetSectionKeys();
        TimelinePanelIntegrationTest::TearDown();
    }

    static void resetSectionKeys() {
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::userSettingsOptions());
        if (auto* s = props.getUserSettings()) {
            for (const auto& key : sectionKeys())
                s->removeValue(key);
            s->saveIfNeeded();
        }
    }

    // An open bottom dock on the Mixer tab, `tracks` audio tracks (each its own strip column).
    void openMixer(int tracks = 2) {
        mc = std::make_unique<MainComponent>(std::make_unique<MockProviderTL>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->newPatchForTest();
        for (int i = 0; i < tracks; ++i)
            mc->simulateAddAudioTrackClick();
        mc->simulateToggleBottomPanelClick();
        mc->getBottomDock().setActiveTab(Dock::Tab::Mixer);
        panel().rebuild();
    }

    // Grows the dock through its own resize path, so a test starts with room to spare.
    void setDockHeight(int height) {
        mc->getBottomDock().onResizeHeight(height);
        panel().resized();
    }

    void addInserts(int columnIndex, int count) {
        for (int i = 0; i < count; ++i) {
            auto* column = panel().getStripColumnForTest(columnIndex);
            ASSERT_NE(column, nullptr);
            column->getInsertListForTest().addModule("Compressor");
            panel().rebuild();
        }
    }

    synth::ui::MixerPanelComponent& panel() { return mc->getBottomDock().getMixerPanel(); }
    Layout& layout() { return panel().getSectionLayout(); }

    std::vector<synth::ui::MixerColumnComponent*> strips() {
        std::vector<synth::ui::MixerColumnComponent*> out;
        for (int i = 0; auto* c = panel().getStripColumnForTest(i); ++i)
            out.push_back(c);
        return out;
    }

    static int persistedInt(MainComponent& m, const char* key) {
        return m.getAppPropertiesForTest().getUserSettings()->getIntValue(key, -1);
    }

    std::unique_ptr<MainComponent> mc;
    BottomDockActiveTabResetGuardMDT tabGuard_;
};

} // namespace

TEST_F(MixerSectionPanelTest, FadersShareOneTopAcrossColumnsWithDifferentInsertCounts) {
    openMixer(2);
    setDockHeight(600);
    const int baseInserts = strips()[0]->getInsertListForTest().getEntryCountForTest();
    addInserts(0, 3);
    auto s = strips();
    ASSERT_EQ(s.size(), 2u);
    ASSERT_EQ(s[0]->getInsertListForTest().getEntryCountForTest(), baseInserts + 3);
    ASSERT_EQ(s[1]->getInsertListForTest().getEntryCountForTest(), baseInserts);
    auto* master = panel().getMasterColumnForTest();
    ASSERT_NE(master, nullptr);
    ASSERT_TRUE(master->isVisible());

    const int faderTop = yInPanel(panel(), s[0]->getFaderForTest());
    EXPECT_EQ(yInPanel(panel(), s[1]->getFaderForTest()), faderTop) << "3 more inserts, the same fader line";
    EXPECT_EQ(yInPanel(panel(), s[0]->getSectionViewportForTest(MixerSection::Sends)),
              yInPanel(panel(), s[1]->getSectionViewportForTest(MixerSection::Sends)));
    EXPECT_EQ(yInPanel(panel(), master->getMeterReadoutForTest()), yInPanel(panel(), s[0]->getMeterReadoutForTest()))
        << "Master has no pan or sends, yet its fader row lines up with every strip's";
    EXPECT_EQ(yInPanel(panel(), master->getInsertViewportForTest()),
              yInPanel(panel(), s[0]->getSectionViewportForTest(MixerSection::Inserts)));
}

TEST_F(MixerSectionPanelTest, ToolbarToggleHidesASectionInEveryColumnAndShowsItAgain) {
    openMixer(2);
    setDockHeight(600);
    auto& toggle = panel().getToolbarForTest().getSectionToggleForTest(MixerSection::Sends);
    ASSERT_TRUE(toggle.isVisible());
    ASSERT_GT(toggle.getHeight(), 0);
    EXPECT_TRUE(toggle.getToggleState()) << "on means the section is shown";
    EXPECT_EQ(toggle.getTitle(), "Sends");
    const int faderBefore = strips()[0]->getFaderForTest().getSlider().getHeight();

    click(toggle);
    EXPECT_TRUE(layout().isHidden(MixerSection::Sends));
    for (auto* column : strips()) {
        EXPECT_FALSE(column->getSectionViewportForTest(MixerSection::Sends).isVisible());
        auto& strip = column->getCollapsedSectionForTest(MixerSection::Sends);
        EXPECT_TRUE(strip.isVisible());
        EXPECT_EQ(strip.getHeight(), Layout::kCollapsedHeight);
        EXPECT_EQ(strip.getSummary(), "No sends");
        EXPECT_EQ(column->getFaderForTest().getSlider().getHeight(), faderBefore + 60 - Layout::kCollapsedHeight)
            << "the fader gets the space back";
    }
    EXPECT_FALSE(toggle.getToggleState());
    EXPECT_EQ(persistedInt(*mc, Layout::kSendsHiddenKey), 1) << "persisted on the click";

    click(panel().getToolbarForTest().getSectionToggleForTest(MixerSection::Sends));
    EXPECT_FALSE(layout().isHidden(MixerSection::Sends));
    for (auto* column : strips())
        EXPECT_TRUE(column->getSectionViewportForTest(MixerSection::Sends).isVisible());
}

// The EQ curve's own show/hide is the same control: the toolbar toggle hides it in every column, and
// clicking the 14 px strip a column leaves behind brings it back.
TEST_F(MixerSectionPanelTest, EqToggleHidesTheCurveEverywhereAndTheStripBringsItBack) {
    openMixer(2);
    setDockHeight(600);
    auto* column = strips()[0];
    column->getInsertListForTest().addModule("Parametric EQ");
    panel().rebuild();
    column = strips()[0];
    ASSERT_TRUE(column->getEqThumbnailForTest().isVisible());
    ASSERT_EQ(column->getEqThumbnailForTest().getHeight(), Layout::kEqHeight - 2 * Layout::kPartGap);

    click(panel().getToolbarForTest().getSectionToggleForTest(MixerSection::Eq));
    ASSERT_TRUE(layout().isHidden(MixerSection::Eq));
    EXPECT_EQ(column->getEqThumbnailForTest().getHeight(), 0) << "the curve is gone";
    EXPECT_TRUE(column->getEqThumbnailForTest().isVisible()) << "isVisible() still means this column has an EQ";
    EXPECT_EQ(column->getCollapsedSectionForTest(MixerSection::Eq).getSummary(), "EQ");
    auto* other = strips()[1];
    EXPECT_EQ(other->getCollapsedSectionForTest(MixerSection::Eq).getSummary(),
              other->getEqThumbnailForTest().isVisible() ? "EQ" : "No EQ");
    EXPECT_EQ(persistedInt(*mc, Layout::kEqHiddenKey), 1);

    auto& otherStrip = strips()[1]->getCollapsedSectionForTest(MixerSection::Eq);
    ASSERT_TRUE(otherStrip.isVisible());
    click(otherStrip);
    EXPECT_FALSE(layout().isHidden(MixerSection::Eq)) << "a strip click in ANY column shows it again";
    EXPECT_EQ(column->getEqThumbnailForTest().getHeight(), Layout::kEqHeight - 2 * Layout::kPartGap);
}

TEST_F(MixerSectionPanelTest, DividerDragResizesEveryColumnInWholeRowsAndPersistsOnRelease) {
    openMixer(2);
    setDockHeight(700);
    auto s = strips();

    DividerDrag drag(s[1]->getSectionDividerForTest(MixerSection::Inserts));
    EXPECT_EQ(layout().getHoveredDivider(), -1);
    drag.moveBy(40); // 90 + 40 = 130 -> 7 rows of 18
    EXPECT_EQ(panel().getDragBubbleTextForTest(), "7 rows");
    for (auto* column : strips())
        EXPECT_EQ(column->getSectionViewportForTest(MixerSection::Inserts).getHeight(), 126);
    EXPECT_EQ(panel().getMasterColumnForTest()->getInsertViewportForTest().getHeight(), 126);
    EXPECT_EQ(persistedInt(*mc, Layout::kInsertsHeightKey), -1) << "nothing persists mid-drag";

    drag.release(40);
    EXPECT_EQ(panel().getDragBubbleTextForTest(), "");
    EXPECT_EQ(persistedInt(*mc, Layout::kInsertsHeightKey), 126);

    // Double-click resets to the default.
    auto& divider = s[0]->getSectionDividerForTest(MixerSection::Inserts);
    const auto centre = divider.getLocalBounds().getCentre().toFloat();
    divider.mouseDoubleClick(eventAt(divider, centre, centre, 2));
    EXPECT_EQ(layout().getRequestedHeight(MixerSection::Inserts), 90);
    EXPECT_EQ(persistedInt(*mc, Layout::kInsertsHeightKey), 90);
}

TEST_F(MixerSectionPanelTest, DividerHoverLightsTheSameDividerInEveryColumn) {
    openMixer(2);
    setDockHeight(600);
    auto& divider = strips()[0]->getSectionDividerForTest(MixerSection::Sends);
    EXPECT_TRUE(divider.getMouseCursor() == juce::MouseCursor::UpDownResizeCursor);
    const auto centre = divider.getLocalBounds().getCentre().toFloat();
    divider.mouseEnter(eventAt(divider, centre, centre));
    EXPECT_EQ(layout().getHoveredDivider(), (int)MixerSection::Sends);
    divider.mouseExit(eventAt(divider, centre, centre));
    EXPECT_EQ(layout().getHoveredDivider(), -1);
    EXPECT_FALSE(strips()[0]->getSectionDividerForTest(MixerSection::Eq).getMouseCursor() ==
                 juce::MouseCursor::UpDownResizeCursor)
        << "the EQ curve has one fixed height, so its divider does not resize";
}

TEST_F(MixerSectionPanelTest, DraggingPastTheFaderMinimumGrowsTheBottomDockAndShrinkingDoesNot) {
    openMixer(2);
    setDockHeight(220); // the user dragged the dock back to its default after it fitted the sections
    const int dockBefore = mc->getBottomDock().getHeight();
    ASSERT_EQ(dockBefore, 220);
    const int panelBefore = panel().getHeight();
    ASSERT_LT(panelBefore, panel().requiredPanelHeight()) << "at the default dock the fader is already at its minimum";
    EXPECT_EQ(strips()[0]->getFaderForTest().getSlider().getHeight(), Layout::kMinFaderHeight);

    DividerDrag drag(strips()[0]->getSectionDividerForTest(MixerSection::Inserts));
    drag.moveBy(36); // two more insert rows: 126
    ASSERT_EQ(layout().getRequestedHeight(MixerSection::Inserts), 126);
    const int required = panel().requiredPanelHeight();
    EXPECT_EQ(panel().getHeight(), required) << "the dock grew by exactly what the sections needed";
    EXPECT_EQ(mc->getBottomDock().getHeight(), dockBefore + (required - panelBefore));
    for (auto* column : strips()) {
        EXPECT_EQ(column->getSectionViewportForTest(MixerSection::Inserts).getHeight(), 126);
        EXPECT_EQ(column->getFaderForTest().getSlider().getHeight(), Layout::kMinFaderHeight);
    }
    EXPECT_EQ(mc->getAppPropertiesForTest().getUserSettings()->getIntValue(MainComponent::kTimelinePanelHeightKey, -1),
              -1)
        << "the dock height persists on release, not per step";

    drag.release(36);
    const int grownDock = mc->getBottomDock().getHeight();
    EXPECT_EQ(mc->getAppPropertiesForTest().getUserSettings()->getIntValue(MainComponent::kTimelinePanelHeightKey, -1),
              grownDock);

    DividerDrag shrink(strips()[0]->getSectionDividerForTest(MixerSection::Inserts));
    shrink.moveBy(-54); // back to 72
    shrink.release(-54);
    EXPECT_EQ(layout().getRequestedHeight(MixerSection::Inserts), 72);
    EXPECT_EQ(mc->getBottomDock().getHeight(), grownDock) << "shrinking gives the space to the fader, not back";
    EXPECT_EQ(strips()[0]->getFaderForTest().getSlider().getHeight(), Layout::kMinFaderHeight + 54);
}

// Showing the Mixer fits the host to the sections once: a 220 px dock switched to the Mixer tab
// grows so every section gets its full height beside a minimum-height fader.
TEST_F(MixerSectionPanelTest, SwitchingToTheMixerTabGrowsADefaultDockToFitTheSections) {
    mc = std::make_unique<MainComponent>(std::make_unique<MockProviderTL>());
    mc->setSize(1600, 900);
    mc->getAudioEngine().suspendDeviceCallback();
    mc->newPatchForTest();
    mc->simulateAddAudioTrackClick();
    mc->simulateToggleBottomPanelClick();
    ASSERT_NE(mc->getBottomDock().getActiveTab(), Dock::Tab::Mixer);
    ASSERT_EQ(mc->getBottomDock().getHeight(), 220) << "the Timeline tab leaves the dock alone";

    mc->getBottomDock().setActiveTab(Dock::Tab::Mixer);
    EXPECT_EQ(panel().getHeight(), panel().requiredPanelHeight());
    EXPECT_GT(mc->getBottomDock().getHeight(), 220);
    auto* column = strips()[0];
    EXPECT_EQ(column->getSectionViewportForTest(MixerSection::Inserts).getHeight(), 90);
    EXPECT_EQ(column->getSectionViewportForTest(MixerSection::Sends).getHeight(), 60);
    EXPECT_EQ(column->getFaderForTest().getSlider().getHeight(), Layout::kMinFaderHeight);
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
        EXPECT_GT(panel().getToolbarForTest().getSectionToggleForTest(section).getHeight(), 0)
            << "every toolbar toggle shows";
}

TEST_F(MixerSectionPanelTest, AUserShrinkingTheDockAfterTheFitIsKept) {
    openMixer(1);
    ASSERT_EQ(panel().getHeight(), panel().requiredPanelHeight()) << "fitted when shown";

    setDockHeight(220); // the dock's own resize handle path
    ASSERT_EQ(mc->getBottomDock().getHeight(), 220);
    mc->setSize(1600, 880); // an ordinary window resize is not a new show
    panel().rebuild();
    EXPECT_EQ(mc->getBottomDock().getHeight(), 220) << "the fit runs once per show, never on a resize";
    EXPECT_EQ(strips()[0]->getFaderForTest().getSlider().getHeight(), Layout::kMinFaderHeight)
        << "the sections squeeze instead";
}

TEST_F(MixerSectionPanelTest, ReshowingAHiddenSectionWithTheToolbarToggleGrowsTheDockToFit) {
    openMixer(1);
    auto& toggle = panel().getToolbarForTest().getSectionToggleForTest(MixerSection::Sends);
    click(toggle);
    ASSERT_TRUE(layout().isHidden(MixerSection::Sends));
    setDockHeight(220);
    ASSERT_LT(panel().getHeight(), panel().requiredPanelHeight());

    click(panel().getToolbarForTest().getSectionToggleForTest(MixerSection::Sends));
    ASSERT_FALSE(layout().isHidden(MixerSection::Sends));
    EXPECT_EQ(panel().getHeight(), panel().requiredPanelHeight());
    EXPECT_EQ(strips()[0]->getSectionViewportForTest(MixerSection::Sends).getHeight(), 60)
        << "the re-shown section gets its full height";
}

TEST_F(MixerSectionPanelTest, AHostThatCannotGrowScrollsTheWholeColumnInstead) {
    openMixer(2);
    panel().canGrowHost = [] { return false; }; // a detached window
    panel().setSize(1200, 250);
    panel().resized();
    auto* content = panel().getViewportForTest().getViewedComponent();
    ASSERT_NE(content, nullptr);
    EXPECT_EQ(content->getHeight(), layout().requiredColumnHeight()) << "every section keeps its full height";
    EXPECT_EQ(strips()[0]->getHeight(), layout().requiredColumnHeight());
    EXPECT_EQ(strips()[0]->getSectionViewportForTest(MixerSection::Inserts).getHeight(), 90);
    EXPECT_TRUE(panel().getViewportForTest().isVerticalScrollBarShown());
}

TEST_F(MixerSectionPanelTest, AListLongerThanItsSectionScrollsWithTheWheelInsideTheSection) {
    openMixer(2);
    setDockHeight(600);
    const int baseInserts = strips()[0]->getInsertListForTest().getEntryCountForTest();
    ASSERT_LE(baseInserts, 4) << "a fresh strip's own chain fits the default 5-row section";
    addInserts(0, 7 - baseInserts);
    auto s = strips();
    ASSERT_EQ(s[0]->getInsertListForTest().getEntryCountForTest(), 7);
    auto& longList = s[0]->getSectionViewportForTest(MixerSection::Inserts);
    auto& shortList = s[1]->getSectionViewportForTest(MixerSection::Inserts);
    EXPECT_TRUE(longList.isScrollable()) << "7 rows in a 5-row section";
    EXPECT_FALSE(shortList.isScrollable());
    EXPECT_EQ(longList.getViewPositionY(), 0);

    auto& list = s[0]->getInsertListForTest();
    const auto pos = list.getLocalBounds().getCentre().toFloat();
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = -0.5f;
    list.mouseWheelMove(eventAt(list, pos, pos), wheel);
    EXPECT_GT(longList.getViewPositionY(), 0) << "the wheel scrolled the list inside its section";
    EXPECT_EQ(s[0]->getSectionViewportForTest(MixerSection::Inserts).getHeight(), 90)
        << "the section itself keeps the shared height";

    auto& fits = s[1]->getInsertListForTest();
    fits.mouseWheelMove(eventAt(fits, pos, pos), wheel);
    EXPECT_EQ(shortList.getViewPositionY(), 0);
}

TEST_F(MixerSectionPanelTest, ColumnSectionControlsNeverTakeKeyboardFocusFromThePanel) {
    openMixer(1);
    setDockHeight(600);
    auto* column = strips()[0];
    EXPECT_TRUE(panel().getWantsKeyboardFocus());
    EXPECT_FALSE(panel().getViewportForTest().getWantsKeyboardFocus());
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq}) {
        EXPECT_FALSE(column->getSectionDividerForTest(section).getWantsKeyboardFocus());
        EXPECT_FALSE(column->getCollapsedSectionForTest(section).getWantsKeyboardFocus());
    }
    EXPECT_FALSE(column->getSectionViewportForTest(MixerSection::Inserts).getWantsKeyboardFocus());
    EXPECT_FALSE(column->getSectionViewportForTest(MixerSection::Sends).getWantsKeyboardFocus());
}

TEST_F(MixerSectionPanelTest, ToolbarButtonsAreTheirOwnTabStops) {
    openMixer(1);
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
        EXPECT_TRUE(panel().getToolbarForTest().getSectionToggleForTest(section).getWantsKeyboardFocus());
    EXPECT_TRUE(panel().getToolbarForTest().getAddBusButtonForTest().getWantsKeyboardFocus());
    EXPECT_TRUE(panel().getToolbarForTest().getResetMetersButtonForTest().getWantsKeyboardFocus());
}

TEST_F(MixerSectionPanelTest, SectionsPersistAcrossAppLaunches) {
    openMixer(1);
    setDockHeight(700);
    click(panel().getToolbarForTest().getSectionToggleForTest(MixerSection::Sends));
    DividerDrag drag(strips()[0]->getSectionDividerForTest(MixerSection::Inserts));
    drag.moveBy(18);
    drag.release(18);
    ASSERT_EQ(layout().getRequestedHeight(MixerSection::Inserts), 108);
    mc.reset();

    openMixer(1);
    EXPECT_EQ(layout().getRequestedHeight(MixerSection::Inserts), 108);
    EXPECT_TRUE(layout().isHidden(MixerSection::Sends));
    EXPECT_FALSE(layout().isHidden(MixerSection::Eq));
    EXPECT_TRUE(strips()[0]->getCollapsedSectionForTest(MixerSection::Sends).isVisible());
}

TEST_F(MixerSectionPanelTest, ToolbarSitsAtTheTopOfThePanelAndTheColumnsStartBelowIt) {
    openMixer(2);
    setDockHeight(600);
    auto& toolbar = panel().getToolbarForTest();
    ASSERT_TRUE(toolbar.isVisible());
    EXPECT_EQ(toolbar.getBounds(),
              juce::Rectangle<int>(0, 0, panel().getWidth(), synth::ui::MixerPanelToolbar::kHeight));

    std::vector<juce::Component*> buttons{&toolbar.getAddBusButtonForTest(), &toolbar.getResetMetersButtonForTest()};
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
        buttons.push_back(&toolbar.getSectionToggleForTest(section));
    for (auto* button : buttons) {
        EXPECT_TRUE(button->isVisible()) << button->getName();
        EXPECT_TRUE(toolbar.getLocalBounds().contains(button->getBounds())) << button->getName();
    }
    EXPECT_LT(toolbar.getSectionToggleForTest(MixerSection::Eq).getRight(),
              toolbar.getResetMetersButtonForTest().getX())
        << "toggles on the left, actions on the right";
    EXPECT_LT(toolbar.getResetMetersButtonForTest().getRight(), toolbar.getAddBusButtonForTest().getX());
    EXPECT_EQ(toolbar.getAddBusButtonForTest().getButtonText(), "Add Bus");
    EXPECT_EQ(toolbar.getResetMetersButtonForTest().getButtonText(), "Reset Meters");

    for (auto* column : strips())
        EXPECT_GE(yInPanel(panel(), *column), synth::ui::MixerPanelToolbar::kHeight);
}

TEST_F(MixerSectionPanelTest, ToolbarTogglesFollowTheLayoutWhoeverChangesIt) {
    openMixer(2);
    setDockHeight(600);
    auto& toolbar = panel().getToolbarForTest();
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
        EXPECT_TRUE(toolbar.getSectionToggleForTest(section).getToggleState());

    click(toolbar.getSectionToggleForTest(MixerSection::Inserts));
    EXPECT_FALSE(toolbar.getSectionToggleForTest(MixerSection::Inserts).getToggleState());
    EXPECT_TRUE(toolbar.getSectionToggleForTest(MixerSection::Sends).getToggleState()) << "only that section";

    click(strips()[0]->getCollapsedSectionForTest(MixerSection::Inserts));
    EXPECT_TRUE(toolbar.getSectionToggleForTest(MixerSection::Inserts).getToggleState())
        << "a strip click that re-shows the section flips the toggle back on";
}

TEST_F(MixerSectionPanelTest, PlusBusToolbarButtonAddsABusColumn) {
    openMixer(1);
    setDockHeight(600);
    const int before = panel().getColumnCount();
    click(panel().getToolbarForTest().getAddBusButtonForTest());
    EXPECT_EQ(panel().getColumnCount(), before + 1) << "the new bus's column is there without another rebuild";
}

TEST_F(MixerSectionPanelTest, ResetMetersToolbarButtonClearsEveryClippedReadout) {
    openMixer(2);
    setDockHeight(600);
    for (auto* column : strips())
        column->getMeterReadoutForTest().updatePeak(5.0f);
    ASSERT_TRUE(strips()[1]->getMeterReadoutForTest().isClippedForTest());

    click(panel().getToolbarForTest().getResetMetersButtonForTest());
    for (auto* column : strips())
        EXPECT_FALSE(column->getMeterReadoutForTest().isClippedForTest());
}

// The toolbar is the panel's own child, so a mixer detached to its own window keeps it -- and its
// toggles still work there, where the host cannot grow.
TEST_F(MixerSectionPanelTest, ToolbarTravelsWithThePanelIntoADetachedWindow) {
    openMixer(2);
    setDockHeight(600);
    auto& host = mc->getBottomDock().getMixerHost();
    host.setDetached(true);
    ASSERT_TRUE(host.isDetached());

    auto& toolbar = panel().getToolbarForTest();
    EXPECT_TRUE(panel().isParentOf(&toolbar));
    EXPECT_TRUE(toolbar.isVisible());
    EXPECT_EQ(toolbar.getY(), 0);

    click(toolbar.getSectionToggleForTest(MixerSection::Eq));
    EXPECT_TRUE(layout().isHidden(MixerSection::Eq));
    EXPECT_FALSE(toolbar.getSectionToggleForTest(MixerSection::Eq).getToggleState());

    host.setDetached(false); // redock, so the fixture's own teardown is a normal dock
}

// Not a check: renders a docked mixer with four columns of different insert/send counts to a PNG for
// a visual comparison with the design. Run with --gtest_also_run_disabled_tests; the output path is
// $MIXER_SECTIONS_RENDER_PATH, else mixer-sections.png in the temp directory.
TEST_F(MixerSectionPanelTest, DISABLED_RenderMixerSectionsToPng) {
    openMixer(3);
    setDockHeight(560);
    addInserts(0, 2);
    addInserts(1, 7);
    strips()[2]->getInsertListForTest().addModule("Parametric EQ");
    panel().rebuild();
    const auto bus = panel().createBus();
    panel().rebuild();
    strips()[0]->getSendListForTest().addSendTo(bus);
    panel().rebuild();
    strips()[1]->getSendListForTest().addSendTo(bus);
    panel().rebuild();

    synth::theme::AppLookAndFeel laf;
    panel().setLookAndFeel(&laf);
    panel().setSize(6 * 143, panel().getHeight());
    panel().resized();
    juce::Image image(juce::Image::ARGB, panel().getWidth(), panel().getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        panel().paintEntireComponent(g, true);
    }
    panel().setLookAndFeel(nullptr);

    const auto envPath = juce::SystemStats::getEnvironmentVariable("MIXER_SECTIONS_RENDER_PATH", {});
    const auto file = envPath.isNotEmpty() ? juce::File(envPath) : synth::test::uniqueTempFile("mixer-sections.png");
    file.deleteFile();
    juce::FileOutputStream out(file);
    ASSERT_TRUE(out.openedOk());
    juce::PNGImageFormat png;
    ASSERT_TRUE(png.writeImageToStream(image, out));
}

// ---- Toolbar buttons: icon chips, names beside them, "Show button labels" ----------------------------------------

namespace {
using synth::ui::MixerSection;

std::vector<synth::ui::ToolbarButton*> toolbarButtons(synth::ui::MixerPanelToolbar& toolbar) {
    std::vector<synth::ui::ToolbarButton*> out;
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
        out.push_back(dynamic_cast<synth::ui::ToolbarButton*>(&toolbar.getSectionToggleForTest(section)));
    out.push_back(&toolbar.getResetMetersButtonForTest());
    out.push_back(&toolbar.getAddBusButtonForTest());
    return out;
}

const char* const kButtonNames[] = {"Inserts", "Sends", "EQ", "Reset Meters", "Add Bus"};

void setShowLabelsPreference(MainComponent& mc, bool shown) {
    auto* settings = mc.getAppPropertiesForTest().getUserSettings();
    settings->setValue(synth::ui::kShowToolbarLabelsKey, shown);
    settings->sendSynchronousChangeMessage(); // what the app's settings broadcast does, without the message loop
}
} // namespace

TEST_F(MixerSectionPanelTest, ToolbarButtonsShowTheirNameBesideTheIconAndFitTheBar) {
    openMixer(2);
    setDockHeight(600);
    auto& toolbar = panel().getToolbarForTest();
    const auto buttons = toolbarButtons(toolbar);
    ASSERT_EQ(buttons.size(), 5u);
    EXPECT_EQ(toolbar.getHeight(), synth::ui::MixerPanelToolbar::kHeight);
    for (size_t i = 0; i < buttons.size(); ++i) {
        auto& b = *buttons[i];
        EXPECT_EQ(b.getButtonText(), kButtonNames[i]) << "the caption is the full name";
        EXPECT_EQ(b.getTitle(), kButtonNames[i]);
        EXPECT_EQ(b.getLayout(), synth::ui::ToolbarButtonLayout::InlineCompact);
        EXPECT_LE(b.getHeight(), synth::ui::MixerPanelToolbar::kHeight)
            << kButtonNames[i] << " does not make the bar taller";
        EXPECT_GE(b.getWidth(), b.getPreferredWidth()) << kButtonNames[i] << " has room for its caption";
        EXPECT_TRUE(toolbar.getLocalBounds().contains(b.getBounds())) << kButtonNames[i];
        const auto chip = synth::theme::toolbarChipBounds(b);
        EXPECT_LE(chip.getBottom(), (float)b.getHeight()) << "the chip is not shifted down by a caption row";
        EXPECT_FLOAT_EQ(chip.getWidth(), (float)b.getWidth()) << "one chip holds glyph and caption";
    }
}

TEST_F(MixerSectionPanelTest, WithLabelsOffTheToolbarIsIconsOnlyAndKeepsItsHeightAndNames) {
    openMixer(2);
    setDockHeight(600);
    auto& toolbar = panel().getToolbarForTest();
    const int labelledWidth = toolbar.getResetMetersButtonForTest().getWidth();
    panel().setToolbarLabelsShown(false);

    EXPECT_EQ(toolbar.getHeight(), synth::ui::MixerPanelToolbar::kHeight);
    const auto buttons = toolbarButtons(toolbar);
    for (size_t i = 0; i < buttons.size(); ++i) {
        auto& b = *buttons[i];
        EXPECT_TRUE(b.getButtonText().isEmpty()) << kButtonNames[i];
        EXPECT_EQ(b.getTitle(), kButtonNames[i]) << "the screen-reader name stays the full name";
        EXPECT_TRUE(b.getTooltip().containsIgnoreCase(kButtonNames[i]))
            << "the name is in the tooltip: " << b.getTooltip();
        EXPECT_LE(b.getHeight(), synth::ui::MixerPanelToolbar::kHeight);
        EXPECT_TRUE(toolbar.getLocalBounds().contains(b.getBounds())) << kButtonNames[i];
    }
    EXPECT_LT(toolbar.getResetMetersButtonForTest().getWidth(), labelledWidth);
    EXPECT_NE(toolbar.getSectionToggleForTest(MixerSection::Sends).getTooltip().indexOf("Sends"), -1);

    panel().setToolbarLabelsShown(true);
    EXPECT_EQ(toolbar.getResetMetersButtonForTest().getWidth(), labelledWidth);
    EXPECT_EQ(toolbar.getResetMetersButtonForTest().getButtonText(), "Reset Meters");
}

TEST_F(MixerSectionPanelTest, TheSectionTogglesAreLitWhileTheirSectionIsShown) {
    openMixer(2);
    setDockHeight(600);
    auto& toolbar = panel().getToolbarForTest();
    for (auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq}) {
        auto& toggle = static_cast<synth::ui::ToolbarButton&>(toolbar.getSectionToggleForTest(section));
        EXPECT_EQ(toggle.getLitAmount(), 1.0f);
        click(toggle);
        EXPECT_EQ(toggle.getLitAmount(), 0.0f) << "hiding the section turns the switch off";
        EXPECT_EQ(toggle.getTitle(), Layout::nameOf(section));
        click(toggle);
        EXPECT_EQ(toggle.getLitAmount(), 1.0f);
    }
}

TEST_F(MixerSectionPanelTest, ShowButtonLabelsReachesTheTimelineAndTheMixerLiveEvenWhenTheMixerIsDetached) {
    synth::test::PersistedKeysGuard keys(juce::StringArray{synth::ui::kShowToolbarLabelsKey});
    openMixer(2);
    auto& toolbar = panel().getToolbarForTest();
    auto& timeline = mc->getTimelinePanel();
    EXPECT_EQ(timeline.getAddTrackButton().getButtonText(), "Add");

    setShowLabelsPreference(*mc, false);
    EXPECT_TRUE(timeline.getAddTrackButton().getButtonText().isEmpty());
    EXPECT_TRUE(timeline.getSnapToggleButton().getButtonText().isEmpty());
    EXPECT_TRUE(toolbar.getAddBusButtonForTest().getButtonText().isEmpty());

    mc->getBottomDock().getMixerHost().setDetached(true);
    ASSERT_TRUE(mc->getBottomDock().getMixerHost().isDetached());
    EXPECT_TRUE(toolbar.getResetMetersButtonForTest().getButtonText().isEmpty()) << "detaching keeps the choice";
    setShowLabelsPreference(*mc, true);
    EXPECT_EQ(toolbar.getResetMetersButtonForTest().getButtonText(), "Reset Meters") << "a detached mixer follows it";
    EXPECT_EQ(toolbar.getHeight(), synth::ui::MixerPanelToolbar::kHeight);
    EXPECT_EQ(timeline.getSnapToggleButton().getButtonText(), "Snap");
    mc->getBottomDock().getMixerHost().setDetached(false);
}

// A trackpad swipe over the viewport every mixer section list and the panel's own viewports share
// (SmoothWheelViewport): an even step per display frame at 60 and 120 Hz, one move per frame, a fling into the top
// stops without moving back, and a swipe into the top it sits on moves nothing and announces nothing.
namespace {

struct CountingViewport : synth::ui::SmoothWheelViewport {
    int areaChanges = 0;
    void visibleAreaChanged(const juce::Rectangle<int>&) override { ++areaChanges; }
};

struct TrackpadViewportSurface {
    CountingViewport vp;
    juce::Component content;
    trackpad_test::Surface s;
    explicit TrackpadViewportSurface(bool horizontal) {
        content.setSize(6000, 6000);
        vp.setViewedComponent(&content, false);
        vp.setScrollBarsShown(false, false);
        vp.setWheelWithoutBars(true, true);
        vp.setSize(200, 200);
        vp.getWheelForTest().setOffScreenForTest(true);
        s.router = &vp.getWheelForTest();
        s.axis = horizontal ? 0 : 1;
        s.quantum = 1.0;
        s.send = [this, horizontal](float d, bool inertial) {
            juce::MouseWheelDetails w{};
            (horizontal ? w.deltaX : w.deltaY) = d;
            w.isSmooth = true;
            w.isInertial = inertial;
            vp.mouseWheelMove(makeClickEvent(vp, {100.0f, 60.0f}), w);
        };
        s.position = [this, horizontal] {
            return (double)(horizontal ? vp.getViewPositionX() : vp.getViewPositionY());
        };
        s.notifications = [this] { return vp.areaChanges; };
    }
};

struct TrackpadSectionSurface {
    juce::Component list;
    synth::ui::MixerSectionViewport vp;
    trackpad_test::Surface s;
    TrackpadSectionSurface() {
        vp.setList(list);
        vp.setSize(120, 90);
        vp.setContentHeight(900);
        vp.getWheelForTest().setOffScreenForTest(true);
        s.router = &vp.getWheelForTest();
        s.axis = 1;
        s.quantum = 1.0;
        s.send = [this](float d, bool inertial) {
            juce::MouseWheelDetails w{};
            w.deltaY = d;
            w.isSmooth = true;
            w.isInertial = inertial;
            vp.mouseWheelMove(makeClickEvent(vp, {60.0f, 40.0f}), w);
        };
        s.position = [this] { return (double)vp.getViewPositionY(); };
    }
};

template <typename Fixture, typename... Args>
void checkViewportSwipes(Args... args) {
    std::unique_ptr<Fixture> f;
    trackpad_test::checkEvenAtBothRates([&]() -> trackpad_test::Surface& {
        f = std::make_unique<Fixture>(args...);
        return f->s;
    });
    Fixture a(args...);
    trackpad_test::checkCoastsToAStopAtTheEnd(a.s);
    Fixture b(args...);
    trackpad_test::checkNoMoveNoNotification(b.s);
}

} // namespace

TEST(MixerTrackpadScrollTest, ViewportHorizontal) { checkViewportSwipes<TrackpadViewportSurface>(true); }
TEST(MixerTrackpadScrollTest, ViewportVertical) { checkViewportSwipes<TrackpadViewportSurface>(false); }
TEST(MixerTrackpadScrollTest, SectionListScrollsEvenly) { checkViewportSwipes<TrackpadSectionSurface>(); }

namespace tsweep = synth::test::theme_sweep;

// Regression test for AGE203: the mixer toolbar's buttons showed the default group hue until a theme switch.
TEST(ThemeSweepToolbarIcons, MixerToolbarButtonsTakeTheRootsThemeColourFromTheFirstOpen) {
    juce::MessageManager::getInstance();
    const auto themes = tsweep::sweepThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        tsweep::ThemedRoot env(themes[i], tsweep::otherTheme(themes, i));
        env.root.setSize(800, env.root.getHeight()); // wide enough for every captioned button
        auto* toolbar = new synth::ui::MixerPanelToolbar();
        env.root.addAndMakeVisible(toolbar);
        toolbar->setBounds(env.root.getLocalBounds());
        toolbar->resized();
        std::vector<synth::ui::ToolbarButton*> buttons;
        tsweep::collectToolbarButtons(*toolbar, buttons);
        int checked = 0;
        for (auto* button : buttons) {
            if (button->getWidth() <= 0 || button->getIcon() == synth::theme::Icon::kCount)
                continue;
            const auto& colours = themes[i].colors;
            const auto expected = button->getToggleState() ? colours.accent : colours.textPrimary;
            EXPECT_GT(tsweep::solidPixelsOf(tsweep::renderToImage(*button), expected), 0)
                << themes[i].id << ": " << button->getName() << " does not show the theme's colour";
            ++checked;
        }
        EXPECT_EQ(checked, 6) << themes[i].id;
    }
}
