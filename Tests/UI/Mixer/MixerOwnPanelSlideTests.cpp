// MixerOwnPanelSlideTests.cpp -- the Mixer's "Own panel" opens and closes through its own
// PanelSlide (inside MixerPlacementController, separate from MainComponent's three fractions).
// Headless there is no VBlank, so the slide's frames are stood in for by the controller's test seams.

#include "../../TestWait.h"
#include "MainComponent/MainComponentUndoHistory.h"
#include "MixerOwnPanelTestFixture.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

TEST_F(MixerOwnPanelTest, HeadlessToggleLandsSynchronouslyBothWays) {
    useOwnPanelPlacement();
    MainComponent mc(std::make_unique<MockProviderTL>());
    showOwnPanel(mc);
    auto& own = mc.getMixerPlacementControllerForTest();
    ASSERT_EQ(own.getSlideProgressForTest(), 1.0f);
    const int opened = own.getOwnPanelHeight(); // the floor, or taller to fit the mixer's sections

    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // close
    EXPECT_EQ(own.getSlideProgressForTest(), 0.0f);
    EXPECT_FALSE(own.isVisible());
    EXPECT_FALSE(own.isOwnPanelShowing());
    EXPECT_FALSE(own.isSlideAnimatingForTest()) << "no VBlank off-screen, so nothing is left running";
    EXPECT_EQ(own.getCarveHeight(), 0);
    EXPECT_EQ(mc.getGraphEditor().getBounds().getBottom(), mc.getStatusBar().getBounds().getY())
        << "a closed strip carves nothing off the canvas";

    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // open
    EXPECT_EQ(own.getSlideProgressForTest(), 1.0f);
    EXPECT_TRUE(own.isOwnPanelShowing());
    EXPECT_EQ(own.getCarveHeight(), opened);
    EXPECT_EQ(own.getHeight(), opened);
    EXPECT_EQ(own.getBottom(), mc.getStatusBar().getBounds().getY());
}

TEST_F(MixerOwnPanelTest, MidSlideCarveFollowsTheFraction) {
    useOwnPanelPlacement();
    writeSetting(Controller::kOwnPanelHeightKey, 480);
    MainComponent mc(std::make_unique<MockProviderTL>());
    showOwnPanel(mc);
    auto& own = mc.getMixerPlacementControllerForTest();

    for (const float progress : {0.25f, 0.5f, 0.9f}) {
        own.setSlideProgressForTest(progress);
        mc.resized();
        const int expected = (int)std::lround(progress * 480.0);
        EXPECT_EQ(own.getCarveHeight(), expected) << progress;
        EXPECT_EQ(own.getHeight(), expected) << progress;
        EXPECT_EQ(own.getBottom(), mc.getStatusBar().getBounds().getY()) << "pinned bottom edge, " << progress;
        EXPECT_EQ(mc.getGraphEditor().getBounds().getBottom(), own.getY()) << progress;
    }
}

TEST_F(MixerOwnPanelTest, OpeningIsVisibleBeforeTheFirstFrame) {
    useOwnPanelPlacement();
    MainComponent mc(std::make_unique<MockProviderTL>());
    showOwnPanel(mc);
    auto& own = mc.getMixerPlacementControllerForTest();
    const int opened = own.getOwnPanelHeight();
    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // close (synchronous)
    ASSERT_FALSE(own.isVisible());

    own.forceSlideAnimationForTest(true);
    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // open, as a real tween
    EXPECT_TRUE(own.isSlideAnimatingForTest());
    EXPECT_TRUE(own.isVisible()) << "visible before the first frame, or the opening would be a pop";
    EXPECT_TRUE(own.isOwnPanelShowing());
    EXPECT_EQ(own.getSlideProgressForTest(), 0.0f) << "frame 0 still measures nothing";
    EXPECT_EQ(own.getHeight(), 0);

    own.applySlideFrameForTest(0.5f);
    EXPECT_GT(own.getHeight(), 0);
    EXPECT_LT(own.getHeight(), opened);

    own.finishSlideForTest();
    EXPECT_FALSE(own.isSlideAnimatingForTest());
    EXPECT_EQ(own.getSlideProgressForTest(), 1.0f);
    EXPECT_EQ(own.getHeight(), opened);
    EXPECT_TRUE(own.isVisible());
}

TEST_F(MixerOwnPanelTest, ClosingStaysVisibleUntilTheSlideFinishes) {
    useOwnPanelPlacement();
    MainComponent mc(std::make_unique<MockProviderTL>());
    showOwnPanel(mc);
    auto& own = mc.getMixerPlacementControllerForTest();
    const int opened = own.getOwnPanelHeight();

    own.forceSlideAnimationForTest(true);
    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // close, as a real tween
    EXPECT_TRUE(own.isSlideAnimatingForTest());
    EXPECT_TRUE(own.isVisible()) << "a closing strip animates down instead of vanishing";
    EXPECT_TRUE(own.isOwnPanelShowing()) << "meters and the focus region treat the whole slide as showing";
    EXPECT_EQ(own.getSlideProgressForTest(), 1.0f);

    own.applySlideFrameForTest(0.5f);
    EXPECT_TRUE(own.isVisible());
    EXPECT_NEAR(own.getHeight(), opened / 2, 1) << "half-way down";

    own.finishSlideForTest();
    EXPECT_FALSE(own.isVisible());
    EXPECT_EQ(own.getSlideProgressForTest(), 0.0f);
    EXPECT_EQ(own.getCarveHeight(), 0);
    EXPECT_FALSE(own.isSlideAnimatingForTest());
}

TEST_F(MixerOwnPanelTest, AMidFlightReversalStartsFromTheCurrentFraction) {
    useOwnPanelPlacement();
    MainComponent mc(std::make_unique<MockProviderTL>());
    showOwnPanel(mc);
    auto& own = mc.getMixerPlacementControllerForTest();

    own.forceSlideAnimationForTest(true);
    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // closing...
    own.applySlideFrameForTest(0.4f);
    const float mid = own.getSlideProgressForTest();
    ASSERT_GT(mid, 0.0f);
    ASSERT_LT(mid, 1.0f);

    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer); // ...reversed mid-flight
    EXPECT_FLOAT_EQ(own.getSlideTweenStartForTest(), mid) << "from where it is, never a jump to an extreme";
    EXPECT_FLOAT_EQ(own.getSlideProgressForTest(), mid);
    EXPECT_TRUE(own.isVisible());

    own.finishSlideForTest();
    EXPECT_EQ(own.getSlideProgressForTest(), 1.0f);
    EXPECT_TRUE(own.isVisible());
}

TEST_F(MixerOwnPanelTest, SwitchingPlacementSnapsWithNoAnimation) {
    MainComponent mc(std::make_unique<MockProviderTL>());
    mc.setSize(1600, 900);
    auto& own = mc.getMixerPlacementControllerForTest();
    ASSERT_EQ(own.getCarveHeight(), 0) << "Tab placement";

    own.forceSlideAnimationForTest(true); // even with animation available, a placement change never tweens
    mc.getAppPropertiesForTest().getUserSettings()->setValue("mixerPlacement", "ownPanel");
    mc.getAppPropertiesForTest().getUserSettings()->saveIfNeeded();
    synth::test::waitUntil([&] { return (own.getPlacement()) == (Controller::Placement::OwnPanel); });

    EXPECT_EQ(own.getPlacement(), Controller::Placement::OwnPanel);
    EXPECT_EQ(own.getSlideProgressForTest(), 1.0f);
    EXPECT_FALSE(own.isSlideAnimatingForTest());
    EXPECT_TRUE(own.isOwnPanelShowing());
    // Shown by the switch, so at least the floor and tall enough for the mixer's sections.
    EXPECT_GE(own.getOwnPanelHeight(), Controller::kOwnPanelMinHeight);
    EXPECT_EQ(own.getCarveHeight(), own.getOwnPanelHeight());
    EXPECT_EQ(own.getHeight(), own.getOwnPanelHeight()) << "the live change re-lays out at once";
    EXPECT_TRUE(own.getResizeHandle().isVisible());

    mc.getAppPropertiesForTest().getUserSettings()->setValue("mixerPlacement", "tab");
    mc.getAppPropertiesForTest().getUserSettings()->saveIfNeeded();
    synth::test::waitUntil([&] { return own.getPlacement() == Controller::Placement::Tab; });

    EXPECT_EQ(own.getSlideProgressForTest(), 0.0f);
    EXPECT_FALSE(own.isOwnPanelShowing());
    EXPECT_EQ(own.getCarveHeight(), 0);
    EXPECT_FALSE(own.getResizeHandle().isVisible());
}

// ---- the right-hand column runs beside the bottom strips ----

namespace {

// With the AI panel and the Undo History open: the column runs down to the status bar and no bottom strip reaches
// under it.
void expectColumnBesideTheStrips(MainComponent& mc, const juce::String& step) {
    SCOPED_TRACE(step.toStdString());
    auto& ai = mc.getAiChatComponent();
    auto* history = MainComponentUndoHistory::panelOf(mc);
    ASSERT_NE(history, nullptr);
    const int statusTop = mc.getStatusBar().getBounds().getY();
    EXPECT_EQ(ai.getBottom(), statusTop);
    EXPECT_EQ(ai.getRight(), mc.getWidth());
    EXPECT_EQ(history->getBottom(), statusTop);
    EXPECT_EQ(history->getRight(), ai.getX());
    auto& dock = mc.getBottomDock();
    if (dock.isVisible())
        EXPECT_LE(dock.getRight(), history->getX()) << "the bottom panel stops at the column";
    auto& own = mc.getMixerPlacementControllerForTest();
    if (own.isOwnPanelShowing())
        EXPECT_LE(own.getRight(), history->getX()) << "the mixer's own panel stops at the column";
}

void openRightColumn(MainComponent& mc) {
    mc.simulateToggleAiPanelClick();
    MainComponentUndoHistory::toggle(mc);
}

} // namespace

TEST_F(MixerOwnPanelTest, TheRightColumnRunsFullHeightBesideTheBottomPanel) {
    MainComponent mc(std::make_unique<MockProviderTL>());
    mc.setSize(1600, 900);
    openRightColumn(mc);
    expectColumnBesideTheStrips(mc, "no bottom strip");

    mc.simulateToggleBottomPanelClick();
    ASSERT_TRUE(mc.getBottomDock().isVisible());
    expectColumnBesideTheStrips(mc, "timeline");
    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Mixer);
    expectColumnBesideTheStrips(mc, "mixer tab");

    mc.setSize(480, 400); // the smallest window: the strip has no width left, and nothing may reach under the column
    EXPECT_GE(mc.getBottomDock().getWidth(), 0);
    EXPECT_EQ(mc.getAiChatComponent().getBottom(), mc.getStatusBar().getBounds().getY());
}

TEST_F(MixerOwnPanelTest, TheRightColumnRunsFullHeightBesideTheMixersOwnPanel) {
    useOwnPanelPlacement();
    MainComponent mc(std::make_unique<MockProviderTL>());
    showOwnPanel(mc);
    openRightColumn(mc);
    ASSERT_TRUE(mc.getMixerPlacementControllerForTest().isOwnPanelShowing());
    expectColumnBesideTheStrips(mc, "own panel");
    mc.simulateToggleBottomPanelClick();
    ASSERT_TRUE(mc.getBottomDock().isVisible());
    expectColumnBesideTheStrips(mc, "own panel and timeline");
}
