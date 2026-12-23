// TimelineBarLayoutTests.cpp: where the controls of the bar above the timeline sit, and in what order the eye, the key
// ring and Tab visit them.
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/DetachablePanelHost/DockBackButton.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <memory>

namespace {

struct BarFixture {
    synth::TimelineDoc doc; // before the panel: the panel removes its listener in its destructor
    synth::ui::TimelinePanelComponent panel;

    explicit BarFixture(int width = 1600) {
        panel.setSize(width, 400);
        panel.setTimelineDoc(&doc);
    }
    juce::Rectangle<int> inPanel(const juce::Component& c) const { return panel.getLocalArea(&c, c.getLocalBounds()); }
    juce::Component& follow() { return panel.getFollowPlayheadButtonForTest(); }
};

long indexOf(const std::vector<juce::Component*>& in, const juce::Component& c) {
    return std::find(in.begin(), in.end(), &c) - in.begin();
}

} // namespace

// Regression test for FRO2987: Follow sat between Sizing and Snap, two buttons that change how the next edit behaves.
TEST(TimelineBarLayoutTest, FollowSitsRightAfterTheMetronomeOnScreenAndInTheKeyRing) {
    BarFixture f;
    auto& bar = f.panel.getTransportBar();
    EXPECT_GE(f.inPanel(f.follow()).getX(), f.inPanel(bar.getMetronomeButton()).getRight());
    EXPECT_LE(f.inPanel(f.follow()).getRight(), f.inPanel(bar.getBpmLabel()).getX());

    const auto stops = f.panel.getTopBarKeysForTest().getStops();
    const auto at = indexOf(stops, f.follow());
    ASSERT_LT(at, (long)stops.size());
    EXPECT_EQ(at, indexOf(stops, bar.getMetronomeButton()) + 1);
    EXPECT_EQ(at, indexOf(stops, bar.getBpmLabel()) - 1);
}

TEST(TimelineBarLayoutTest, TabVisitsFollowBetweenTheMetronomeAndTheTempo) {
    BarFixture f;
    auto& bar = f.panel.getTransportBar();
    ASSERT_EQ(f.follow().getParentComponent(), &bar);
    EXPECT_EQ(f.follow().getExplicitFocusOrder(), bar.getMetronomeButton().getExplicitFocusOrder() + 1);
    EXPECT_EQ(f.follow().getExplicitFocusOrder(), bar.getBpmLabel().getExplicitFocusOrder() - 1);
}

// The timeline in its own window is the same panel with the Dock back button at the bar's right end.
TEST(TimelineBarLayoutTest, FollowIsWholeAtNarrowWidthsAndInTheTimelinesOwnWindow) {
    synth::ui::DockBackButton dockBack;
    for (const bool detached : {false, true})
        for (const int width : {720, 900, 1200}) {
            BarFixture f(width);
            f.panel.setDockBackButton(detached ? &dockBack : nullptr);
            const auto follow = f.inPanel(f.follow());
            EXPECT_GE(follow.getWidth(), 24) << width << " detached " << detached;
            EXPECT_TRUE(f.inPanel(f.panel.getTransportBar()).contains(follow)) << width << " detached " << detached;
            const auto firstTool = f.inPanel(*f.panel.getToolButton(synth::ui::EditTool::Select));
            EXPECT_FALSE(follow.intersects(firstTool)) << width << " detached " << detached;
            f.panel.setDockBackButton(nullptr);
        }
}
