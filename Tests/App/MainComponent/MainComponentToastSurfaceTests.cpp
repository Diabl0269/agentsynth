// Concern: a toast sits where the action that caused it happened -- a timeline hotkey's toast over the timeline, a
// canvas action's toast over the canvas. Sweeps every toast source MainComponent wires, so a new source cannot ship
// without naming its surface.
#include "../../TestWait.h"
#include "MainComponent/MainComponentMidiImport.h"
#include "MainComponent/ToastHost.h"
#include "MainComponentTestFixture.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

namespace {

synth::ui::ToastComponent* findToast(juce::Component& root) {
    for (auto* child : root.getChildren())
        if (auto* toast = dynamic_cast<synth::ui::ToastComponent*>(child))
            return toast;
    return nullptr;
}

} // namespace

TEST_F(MainComponentTest, EveryToastSourceSitsOverTheSurfaceWhereItsActionHappened) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1400, 900);
    mc.toggleBottomPanelFromShortcut(); // the fixture starts with the timeline closed
    ASSERT_TRUE(mc.isBottomDockConfiguredVisible());
    mc.resized();
    auto* toast = findToast(mc);
    ASSERT_NE(toast, nullptr);
    const auto timelineArea = mc.getLocalArea(&mc.getTimelinePanel(), mc.getTimelinePanel().getLocalBounds());
    ASSERT_FALSE(timelineArea.isEmpty());
    ASSERT_TRUE(mc.getTimelinePanel().isShowing() || !timelineArea.isEmpty());

    struct Source {
        const char* name;
        std::function<void()> fire;
        bool onTimeline;
    };
    auto& poly = mc.getGraphEditor().getPolyChain();
    const std::vector<Source> sources = {
        {"timeline hotkey", [&] { mc.getTimelinePanel().onShowMessage("Snap on"); }, true},
        {"poly chain", [&] { poly.showToast("Made 4 modules poly", "Undo", [] {}, "Undo this change"); }, false},
        {"cable refused", [&] { mc.getGraphEditor().onDropRefused("That jack cannot take it"); }, false},
    };
    for (const auto& source : sources) {
        toast->dismissNow();
        source.fire();
        ASSERT_TRUE(toast->isToastShown()) << source.name;
        toast->finishMotionForTest();
        const auto centre = toast->getBounds().getCentre();
        EXPECT_EQ(timelineArea.contains(centre), source.onTimeline) << source.name;
        // Over the timeline the toast stays inside its panel; elsewhere it clears the dock below the canvas.
        if (source.onTimeline)
            EXPECT_TRUE(timelineArea.contains(toast->getBounds())) << source.name;
        else
            EXPECT_LE(toast->getBottom(), timelineArea.getY()) << source.name;
    }
}

TEST_F(MainComponentTest, ATimelineToastFallsBackToTheCanvasWhenTheTimelineIsClosed) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1400, 900);
    ASSERT_FALSE(mc.isBottomDockConfiguredVisible());
    auto* toast = findToast(mc);
    ASSERT_NE(toast, nullptr);
    mc.getTimelinePanel().onShowMessage("Snap off");
    toast->finishMotionForTest();
    EXPECT_TRUE(toast->isToastShown());
    EXPECT_TRUE(mc.getLocalBounds().contains(toast->getBounds()));
}

// With the timeline closed, a grid size key toasts "Grid: 1/1" with a "Show timeline" button; Tab from the canvas
// enters that button (the registry's transient stop), and pressing it opens the timeline. Real focus needs a window,
// which the sweep in ReachSweepTests covers; here the decision and the action are pinned.
TEST_F(MainComponentTest, AGridKeyWithTheTimelineClosedShowsAToastWhoseActionTabEntersAndPressingItOpensTheTimeline) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1400, 900);
    ASSERT_FALSE(mc.isBottomDockConfiguredVisible());
    auto* toast = findToast(mc);
    ASSERT_NE(toast, nullptr);
    auto& regions = mc.getFocusRegionsForTest();
    EXPECT_FALSE(regions.shouldEnterTransientStop(&mc.getGraphEditor())) << "no toast, no stop";

    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::snapSetWhole, false));
    ASSERT_TRUE(synth::test::waitUntil([&] { return toast->isToastShown(); }, 2000, 10));
    toast->finishMotionForTest();
    EXPECT_EQ(toast->getMessageForTest(), "Grid: 1/1");
    EXPECT_EQ(toast->getActionButton().getButtonText(), "Show timeline");
    EXPECT_TRUE(toast->hasFocusableAction());
    EXPECT_TRUE(regions.shouldEnterTransientStop(&mc.getGraphEditor()));
    EXPECT_FALSE(regions.shouldEnterTransientStop(&toast->getActionButton())) << "from the button Tab leaves it";

    toast->getActionButton().onClick();
    EXPECT_TRUE(mc.isBottomDockConfiguredVisible());
    EXPECT_FALSE(toast->isToastShown());
    EXPECT_FALSE(regions.shouldEnterTransientStop(&mc.getGraphEditor()));
}

TEST_F(MainComponentTest, EveryToastSurfaceKeepsTheTransientStopThroughARegionRebuild) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1400, 900);
    for (const auto surface : {synth::ToastSurface::canvas, synth::ToastSurface::timeline}) {
        mc.getToastHostForTest().show(surface, "Made 4 modules poly", "Undo", [] {}, "Undo this change");
        EXPECT_TRUE(mc.getFocusRegionsForTest().shouldEnterTransientStop(&mc.getGraphEditor()));
        mc.getFocusRegionsForTest().clear();
        EXPECT_TRUE(mc.getFocusRegionsForTest().shouldEnterTransientStop(&mc.getGraphEditor()));
        mc.getToastHostForTest().view().dismissNow();
    }
}

TEST_F(MainComponentTest, ARefusedMidiImportSaysWhyInAWarningToast) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1400, 900);
    const auto file = juce::File::createTempFile("broken.mid");
    ASSERT_TRUE(file.replaceWithText("MThd but nothing else"));

    MainComponentMidiImport::importFile(mc, file, {}, 0.0);

    const auto& toast = mc.getToastHostForTest().view();
    EXPECT_EQ(toast.getSeverityForTest(), synth::ui::ToastComponent::Severity::warning);
    EXPECT_TRUE(toast.getMessageForTest().startsWith("Could not import " + file.getFileName()))
        << toast.getMessageForTest();
    file.deleteFile();
}
