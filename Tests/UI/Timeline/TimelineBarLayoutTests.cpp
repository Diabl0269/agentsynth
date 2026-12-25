// TimelineBarLayoutTests.cpp: where the controls of the bar above the timeline sit, and in what order the eye, the key
// ring and Tab visit them.
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/DetachablePanelHost/DockBackButton.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/EditToolStrip.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

namespace {

// Text is measured in the app's own font, as it is on screen.
struct AppLook {
    synth::theme::AppLookAndFeel lf;
    AppLook() { juce::LookAndFeel::setDefaultLookAndFeel(&lf); }
    ~AppLook() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
};

struct BarFixture {
    AppLook look;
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
        for (const int width : {640, 720, 900, 1200}) {
            BarFixture f(width);
            f.panel.setDockBackButton(detached ? &dockBack : nullptr);
            const auto follow = f.inPanel(f.follow());
            EXPECT_GE(follow.getWidth(), 28) << width << " detached " << detached;
            EXPECT_TRUE(f.inPanel(f.panel.getTransportBar()).contains(follow)) << width << " detached " << detached;
            const auto firstTool = f.inPanel(*f.panel.getToolButton(synth::ui::EditTool::Select));
            EXPECT_FALSE(follow.intersects(firstTool)) << width << " detached " << detached;
            f.panel.setDockBackButton(nullptr);
        }
}

// A control that no longer fits goes as a whole; none is ever cut or runs past the bar.
TEST(TimelineBarLayoutTest, ABarOfAnyWidthShowsAPlaybackControlWholeOrNotAtAll) {
    BarFixture f(1200);
    auto& bar = f.panel.getTransportBar();
    const std::vector<juce::Component*> controls{&bar.getReturnToStartButton(),
                                                 &bar.getPlayStopButton(),
                                                 &bar.getRecordButton(),
                                                 &bar.getLoopButton(),
                                                 &bar.getMetronomeButton(),
                                                 &f.follow(),
                                                 &bar.getBpmLabel(),
                                                 &bar.getTimeSigLabel()};
    std::vector<int> whole;
    for (const auto* c : controls)
        whole.push_back(c->getWidth());
    for (int width = 460; width < 1200; width += 7) {
        f.panel.setSize(width, 400);
        for (size_t i = 0; i < controls.size(); ++i) {
            const auto bounds = controls[i]->getBounds();
            EXPECT_TRUE(bounds.getWidth() == 0 || bounds.getWidth() == whole[i]) << width << " px, control " << i;
            EXPECT_LE(bounds.getRight(), bar.getWidth()) << width << " px, control " << i;
        }
    }
    // Far narrower than any window: the controls on the right go whole as well, and nothing overlaps.
    const std::vector<juce::Component*> right{&f.panel.getToolStrip(), &f.panel.getClipSizingButton(),
                                              &f.panel.getSnapToggleButton(), &f.panel.getSnapCombo()};
    f.panel.setSize(470, 400);
    std::vector<int> rightWhole;
    for (const auto* c : right)
        rightWhole.push_back(c->getWidth());
    for (int width = 60; width < 460; width += 7) {
        f.panel.setSize(width, 400);
        int edge = f.inPanel(bar).getRight();
        for (size_t i = 0; i < right.size(); ++i) {
            const auto bounds = f.inPanel(*right[i]);
            if (bounds.isEmpty())
                continue;
            EXPECT_EQ(bounds.getWidth(), rightWhole[i]) << width << " px, right control " << i;
            EXPECT_GE(bounds.getX(), edge) << width << " px, right control " << i;
            edge = bounds.getRight();
        }
    }
}

// A bar with no room for the captions shows icons alone before it cuts a playback button or the time, and takes the
// captions back when it widens. The preference still wins on a wide bar.
TEST(TimelineBarLayoutTest, ANarrowBarDropsItsCaptionsBeforeItCutsTheTransport) {
    BarFixture f(1200);
    EXPECT_EQ(f.panel.getSnapToggleButton().getButtonText(), "Snap");
    EXPECT_TRUE(f.panel.getClipSizingButton().isCaptionShown());
    f.panel.setSize(760, 400);
    EXPECT_TRUE(f.panel.getSnapToggleButton().getButtonText().isEmpty());
    EXPECT_FALSE(f.panel.getClipSizingButton().isCaptionShown());
    const auto timeSig = f.inPanel(f.panel.getTransportBar().getTimeSigLabel());
    EXPECT_GE(timeSig.getWidth(), 40) << "the time signature is whole";
    f.panel.setSize(1200, 400);
    EXPECT_EQ(f.panel.getSnapToggleButton().getButtonText(), "Snap");
    f.panel.setToolbarLabelsShown(false);
    EXPECT_TRUE(f.panel.getSnapToggleButton().getButtonText().isEmpty());
}
