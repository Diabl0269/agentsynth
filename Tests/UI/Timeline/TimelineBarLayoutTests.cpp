// TimelineBarLayoutTests.cpp: where the controls of the bar above the timeline sit, in what order the eye, the key ring
// and Tab visit them, and how a narrow bar folds what no longer fits into a More button whose menu does it all.
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include "UI/Layout/DetachablePanelHost/DockBackButton.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/EditToolStrip.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TransportReadout.h"
#include "UI/Timeline/TransportRowFold.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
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

struct FoldFixture {
    AppLook look;
    synth::TransportService transport;
    synth::TimelineDoc doc; // before the panel: the panel removes its listener in its destructor
    synth::ui::TimelinePanelComponent panel;

    explicit FoldFixture(int width) {
        panel.setSize(width, 400);
        panel.setTimelineDoc(&doc);
        panel.getTransportBar().setTransport(&transport);
    }
    synth::ui::TransportMoreButton& more() {
        auto* button = dynamic_cast<synth::ui::TransportMoreButton*>(panel.findChildWithID("timelineTransportMore"));
        jassert(button != nullptr);
        return *button;
    }
    std::vector<juce::Component*> foldable() {
        auto controls = panel.getTransportBar().getFoldableControls();
        controls.insert(controls.end(), {&panel.getClipSizingButton(), &panel.getSnapToggleButton(),
                                         &panel.getSnapCombo(), &panel.getToolStrip()});
        return controls;
    }
};

// The first row, submenus included, whose text or switch name starts with `startsWith`.
std::optional<juce::PopupMenu::Item> findItem(const juce::PopupMenu& menu, const juce::String& startsWith) {
    for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        if (it.getItem().text.startsWith(startsWith))
            return it.getItem();
    return std::nullopt;
}

// Every control of the bar that is on screen now, as drawn (its transform applied), with its name.
std::vector<std::pair<juce::String, juce::Rectangle<float>>> drawnControls(FoldFixture& f) {
    auto controls = f.foldable();
    auto& bar = f.panel.getTransportBar();
    controls.insert(controls.end(), {&bar.getPlayStopButton(), &bar.getBpmLabel(), &bar.getTimeSigLabel(), &f.more()});
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> drawn;
    for (auto* c : controls) {
        const auto rect = f.panel.getLocalArea(c, c->getLocalBounds().toFloat());
        if (c->isVisible() && c->getAlpha() > 0.02f && !rect.isEmpty())
            drawn.emplace_back(c->getTitle().isNotEmpty() ? c->getTitle() : c->getName(), rect);
    }
    return drawn;
}

void expectNoOverlap(FoldFixture& f, const juce::String& when) {
    const auto drawn = drawnControls(f);
    for (size_t i = 0; i < drawn.size(); ++i)
        for (size_t j = i + 1; j < drawn.size(); ++j)
            EXPECT_FALSE(drawn[i].second.reduced(1.0f, 0.0f).intersects(drawn[j].second.reduced(1.0f, 0.0f)))
                << when << ": '" << drawn[i].first << "' " << drawn[i].second.toString() << " over '" << drawn[j].first
                << "' " << drawn[j].second.toString();
}

struct AnimatedBar {
    AnimatedBar() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~AnimatedBar() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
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
            if (!f.follow().isVisible()) { // folded into More (TransportRowFoldTests)
                EXPECT_LT(width, 900) << "detached " << detached;
                f.panel.setDockBackButton(nullptr);
                continue;
            }
            const auto follow = f.inPanel(f.follow());
            EXPECT_GE(follow.getWidth(), 28) << width << " detached " << detached;
            EXPECT_TRUE(f.inPanel(f.panel.getTransportBar()).contains(follow)) << width << " detached " << detached;
            if (f.panel.getToolStrip().isVisible()) {
                const auto firstTool = f.inPanel(*f.panel.getToolButton(synth::ui::EditTool::Select));
                EXPECT_FALSE(follow.intersects(firstTool)) << width << " detached " << detached;
            }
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
                                                 &bar.getPunchButton(),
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

TEST(TransportRowFoldTest, NothingFoldsWhileAllFitAndTheFirstListedGivesWayFirst) {
    using synth::ui::planTransportFold;
    EXPECT_EQ(planTransportFold({10, 20, 30}, 60, 16), (std::vector<bool>{false, false, false}));
    // One px short: the More button needs its own room, so the first two fold.
    EXPECT_EQ(planTransportFold({10, 20, 30}, 59, 16), (std::vector<bool>{true, true, false}));
    EXPECT_EQ(planTransportFold({10, 20, 30}, 46, 16), (std::vector<bool>{true, true, false}));
    EXPECT_EQ(planTransportFold({10, 20, 30}, 0, 16), (std::vector<bool>{true, true, true}));
}

// Regression test for FRO3045: on a narrow bar controls were given empty bounds (gone, with no other way in) and the
// key field could be cut short.
TEST(TransportRowFoldTest, AtEveryWidthEveryControlIsWholeOnTheBarOrOfferedByMore) {
    FoldFixture f(1600);
    std::vector<int> whole;
    for (auto* c : f.foldable())
        whole.push_back(c->getWidth());
    EXPECT_FALSE(f.more().isVisible()) << "a wide bar folds nothing";

    for (int width = 1600; width >= 480; width -= 9) {
        f.panel.setSize(width, 400);
        std::vector<juce::Rectangle<int>> taken;
        int folded = 0;
        const auto controls = f.foldable();
        for (size_t i = 0; i < controls.size(); ++i) {
            if (!controls[i]->isVisible()) {
                ++folded;
                continue;
            }
            const auto area = f.panel.getLocalArea(controls[i], controls[i]->getLocalBounds());
            // The snap value, Snap and Sizing have a narrower whole form; everything else keeps one width.
            if (controls[i] != &f.panel.getSnapCombo() && controls[i] != &f.panel.getSnapToggleButton() &&
                controls[i] != &f.panel.getClipSizingButton())
                EXPECT_EQ(area.getWidth(), whole[i]) << width << " px, control " << i;
            else
                EXPECT_GE(area.getWidth(), 28) << width << " px, control " << i;
            EXPECT_TRUE(f.panel.getLocalBounds().contains(area)) << width << " px, control " << i;
            for (const auto& other : taken)
                EXPECT_FALSE(area.intersects(other)) << width << " px, control " << i;
            taken.push_back(area);
        }
        EXPECT_EQ(f.more().isVisible(), folded > 0) << width << " px";
        int rows = 0;
        const auto menu = f.more().buildMenu();
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            if (it.getItem().subMenu == nullptr) // a submenu's own row carries no action
                EXPECT_NE(it.getItem().itemID, 0) << width << " px: " << it.getItem().text;
            ++rows;
        }
        EXPECT_GE(rows, folded) << width << " px";
    }
}

TEST(TransportRowFoldTest, TheMenuDoesWhatTheFoldedControlsDid) {
    FoldFixture f(240); // narrow enough that Loop and Record have gone too
    auto& bar = f.panel.getTransportBar();
    ASSERT_FALSE(bar.getLoopButton().isVisible());
    int records = 0;
    bar.onRecordToggled = [&records](bool) { ++records; };
    const auto menu = f.more().buildMenu();

    const auto loop = findItem(menu, "Loop");
    ASSERT_TRUE(loop.has_value());
    loop->action();
    f.transport.tick(512);
    EXPECT_TRUE(f.transport.getPositionSnapshot().looping);

    const auto record = findItem(menu, "Record");
    ASSERT_TRUE(record.has_value());
    record->action();
    EXPECT_EQ(records, 1);

    int punches = 0;
    bar.onPunchToggled = [&punches] { ++punches; };
    ASSERT_FALSE(bar.getPunchButton().isVisible());
    const auto punch = findItem(menu, "Punch In/Out");
    ASSERT_TRUE(punch.has_value());
    punch->action();
    EXPECT_EQ(punches, 1);

    const auto erase = findItem(menu, "Erase Tool");
    ASSERT_TRUE(erase.has_value());
    erase->action();
    EXPECT_EQ(f.panel.getActiveTool(), synth::ui::EditTool::Erase);

    ASSERT_FALSE(bar.getTapButton().isVisible());
    double nowMs = 1000.0;
    bar.setTapClockForTest([&nowMs] { return nowMs; });
    const auto tap = findItem(menu, "Tap Tempo");
    ASSERT_TRUE(tap.has_value());
    tap->action();
    nowMs += 500.0;
    tap->action();
    EXPECT_TRUE(bar.isTapSeriesActive());

    const auto before = bar.getTimeDisplayMode();
    const auto position = findItem(menu, "Position");
    ASSERT_TRUE(position.has_value());
    position->action();
    EXPECT_NE(bar.getTimeDisplayMode(), before);
}

// The key picker has its own field to grow from; folded, it grows from More.
TEST(TransportRowFoldTest, TheFoldedKeyFieldStillOpensItsPickerFromMore) {
    FoldFixture f(480);
    auto& field = f.panel.getTransportBar().getSongKeyField();
    ASSERT_FALSE(field.isVisible());
    std::unique_ptr<juce::Component> picker;
    juce::Rectangle<int> anchor;
    field.pickerLauncher = [&](std::unique_ptr<juce::Component> p, juce::Rectangle<int> area) {
        picker = std::move(p);
        anchor = area;
    };
    const auto item = findItem(f.more().buildMenu(), "Song Key");
    ASSERT_TRUE(item.has_value());
    item->action();
    EXPECT_NE(picker, nullptr);
    EXPECT_EQ(anchor, f.more().getScreenBounds());
}

TEST(TransportRowFoldTest, TheKeyRingMovesToMoreWhenItsControlFoldsAndMoreIsAStop) {
    FoldFixture f(1600);
    auto& ring = f.panel.getTopBarKeysForTest();
    auto& loop = f.panel.getTransportBar().getLoopButton();
    ASSERT_TRUE(ring.enterAt(loop));
    f.panel.setSize(240, 400);
    EXPECT_EQ(ring.getRingedStop(), &f.more());
    const auto stops = ring.getStops();
    EXPECT_EQ(std::count(stops.begin(), stops.end(), &loop), 0);
    EXPECT_EQ(f.more().getTitle(), "More transport controls");
}

TEST(TransportRowFoldTest, AFoldingControlFadesOutAndTheMoreButtonFadesIn) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    {
        FoldFixture f(1600);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        auto& readout = f.panel.getTransportBar().getReadout();
        f.panel.setSize(480, 400);
        synth::ui::FadeVisibility::stepAllForTest(0.5f);
        EXPECT_TRUE(readout.isVisible());
        EXPECT_GT(readout.getAlpha(), 0.0f);
        EXPECT_LT(readout.getAlpha(), 1.0f);
        EXPECT_GT(f.more().getAlpha(), 0.0f);
        EXPECT_LT(f.more().getAlpha(), 1.0f);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        EXPECT_FALSE(readout.isVisible());
        EXPECT_TRUE(readout.getBounds().isEmpty());
    }
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

// Regression test for FRO3045: the controls that stayed jumped into place on top of the ones still fading out.
TEST(TransportRowFoldTest, NoControlIsDrawnOverAnotherWhileTheBarFoldsOrUnfolds) {
    const AnimatedBar animated;
    FoldFixture f(1600);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    // Narrowing the way a sliding side panel does it, then widening again, with fades caught part way.
    std::vector<int> widths;
    for (int w = 1100; w >= 300; w -= 14)
        widths.push_back(w);
    for (int w = 300; w <= 1100; w += 14)
        widths.push_back(w);
    for (size_t i = 0; i < widths.size(); ++i) {
        f.panel.setSize(widths[i], 400);
        expectNoOverlap(f, juce::String(widths[i]) + " px, fade starting");
        synth::ui::FadeVisibility::stepAllForTest(0.35f);
        expectNoOverlap(f, juce::String(widths[i]) + " px, fade part way");
        if (i % 3 == 2)
            synth::ui::FadeVisibility::stepAllForTest(1.0f);
    }
    // A reversal half way through a big fold.
    f.panel.setSize(360, 400);
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    expectNoOverlap(f, "big fold, half way");
    f.panel.setSize(1100, 400);
    for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        synth::ui::FadeVisibility::stepAllForTest(t);
        expectNoOverlap(f, "reversed, t=" + juce::String(t));
    }
}

// Regression test for FRO3045: a fold caught where a control had less than a pixel left emptied the whole row for a
// frame.
TEST(TransportRowFoldTest, TheStayingControlsNeverLeaveTheRowWhileAFoldRuns) {
    const AnimatedBar animated;
    FoldFixture f(1100);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    auto& bar = f.panel.getTransportBar();
    for (const int width : {700, 520, 1100, 600, 1100}) {
        f.panel.setSize(width, 400);
        for (int step = 1; step <= 200; ++step) {
            synth::ui::FadeVisibility::stepAllForTest((float)step / 200.0f);
            ASSERT_FALSE(bar.getPlayStopButton().getBounds().isEmpty()) << width << " px, step " << step;
            ASSERT_FALSE(bar.getBpmLabel().getBounds().isEmpty()) << width << " px, step " << step;
            ASSERT_FALSE(bar.getBounds().isEmpty()) << width << " px, step " << step;
        }
    }
}

// The controls that stay glide: starting a fold moves none of them further than the bar itself narrowed.
TEST(TransportRowFoldTest, StartingAFoldDoesNotMakeTheStayingControlsJump) {
    const AnimatedBar animated;
    FoldFixture f(1100);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    auto& play = f.panel.getTransportBar().getPlayStopButton();
    auto& tempo = f.panel.getTransportBar().getBpmLabel();
    const auto x = [&f](juce::Component& c) { return f.panel.getLocalArea(&c, c.getLocalBounds()).getX(); };
    for (int w = 1099; w >= 300; --w) {
        const int playWas = x(play);
        const int tempoWas = x(tempo);
        f.panel.setSize(w, 400);
        ASSERT_LE(std::abs(x(play) - playWas), 3) << w;
        ASSERT_LE(std::abs(x(tempo) - tempoWas), 3) << w;
        for (float t = 0.1f; t < 1.05f; t += 0.1f) {
            const int playBefore = x(play);
            const int tempoBefore = x(tempo);
            synth::ui::FadeVisibility::stepAllForTest(juce::jmin(t, 1.0f));
            ASSERT_LE(std::abs(x(play) - playBefore), 12) << w << " t=" << t;
            ASSERT_LE(std::abs(x(tempo) - tempoBefore), 24) << w << " t=" << t;
        }
    }
}

TEST(TransportRowFoldTest, UnderReduceMotionAFoldedControlGoesAtOnceAndNothingOverlaps) {
    const AnimatedBar animated;
    synth::ui::setReducedMotionForTest(true);
    FoldFixture f(1100);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    auto& readout = f.panel.getTransportBar().getReadout();
    f.panel.setSize(480, 400);
    EXPECT_FALSE(readout.isVisible());
    expectNoOverlap(f, "reduced, folding");
    f.panel.setSize(1100, 400);
    for (float t : {0.0f, 0.5f, 1.0f}) {
        synth::ui::FadeVisibility::stepAllForTest(t);
        expectNoOverlap(f, "reduced, unfolding t=" + juce::String(t));
    }
    EXPECT_TRUE(readout.isVisible());
    EXPECT_TRUE(readout.getTransform().isIdentity());
}
