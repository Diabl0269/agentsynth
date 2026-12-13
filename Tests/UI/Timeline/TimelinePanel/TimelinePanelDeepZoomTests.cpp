// TimelinePanelDeepZoomTests.cpp
//
// The timeline's own zoom ceiling (a number of pixels per sample, so single samples show), reached through the real
// Cmd+wheel path, and the ruler ticks finer than a beat that keep the strip readable there. The piano roll and drum
// machine keep the shared default.

#include "TimelinePanelTestEvents.h"
#include "Transport/TempoMap.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <gtest/gtest.h>

namespace {
using View = synth::ui::TimelineViewState;
constexpr double kDeepest = 22050.0 * synth::ui::kTimelineMaxPixelsPerSample; // 120 BPM, 44.1 kHz

void cmdWheel(synth::ui::TimelinePanelComponent& panel, float x, float deltaY, int times) {
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = deltaY;
    for (int i = 0; i < times; ++i)
        panel.mouseWheelMove(
            makeClickEvent(panel, {x, 100.0f}, juce::ModifierKeys(juce::ModifierKeys::commandModifier)), wheel);
}
} // namespace

TEST(TimelineDeepZoom, CeilingIsEightPixelsPerSampleAtTheTempoAndRate) {
    EXPECT_DOUBLE_EQ(synth::ui::timelineMaxPixelsPerBeat(synth::ConstantTempoMap(120.0, 44100.0), 0.0), kDeepest);
    EXPECT_DOUBLE_EQ(synth::ui::timelineMaxPixelsPerBeat(synth::ConstantTempoMap(60.0, 48000.0), 12.0), 384000.0);
    // A rate so low that the default already shows samples keeps the default.
    EXPECT_DOUBLE_EQ(synth::ui::timelineMaxPixelsPerBeat(synth::ConstantTempoMap(990.0, 100.0), 0.0),
                     View::kMaxPixelsPerBeat);
}

TEST(TimelineDeepZoom, CmdWheelReachesTheSampleZoomAndHoldsTheBeatUnderThePointer) {
    synth::ui::TimelinePanelComponent panel;
    panel.setSize(1200, 220);
    auto& state = panel.getViewState();
    state.firstVisibleBeat = 8.0;
    const float x = 700.0f;
    const double anchorX = (double)x - (double)panel.getRuler().getX();
    const double beat = state.xToBeat(anchorX);

    cmdWheel(panel, x, 0.5f, 60); // wheel up zooms in
    EXPECT_DOUBLE_EQ(state.pixelsPerBeat, kDeepest);
    EXPECT_NEAR(state.xToBeat(anchorX), beat, 1e-6);

    cmdWheel(panel, x, -0.5f, 80);
    EXPECT_DOUBLE_EQ(state.pixelsPerBeat, View::kMinPixelsPerBeat);
}

TEST(TimelineDeepZoom, PinchReachesTheSampleZoomToo) {
    synth::ui::TimelinePanelComponent panel;
    panel.setSize(1200, 220);
    const juce::ModifierKeys timeOnly(juce::ModifierKeys::commandModifier);
    for (int i = 0; i < 40; ++i)
        panel.mouseMagnify(makeClickEvent(panel, {700.0f, 100.0f}, timeOnly), 1.5f);
    EXPECT_DOUBLE_EQ(panel.getViewState().pixelsPerBeat, kDeepest);
}

TEST(TimelineDeepZoom, TheKeyboardZoomReachesTheSampleZoomWithoutAWheelFirst) {
    synth::ui::TimelinePanelComponent panel;
    panel.setSize(1200, 220);
    for (int i = 0; i < 60; ++i)
        panel.zoomTimelineHorizontal(1.25); // what the zoom-in shortcut calls
    EXPECT_DOUBLE_EQ(panel.getViewState().pixelsPerBeat, kDeepest);
}

TEST(TimelineDeepZoom, OtherViewsKeepTheDefaultCeiling) {
    View other;
    other.zoomAroundX(1.0e9, 100.0);
    EXPECT_DOUBLE_EQ(other.pixelsPerBeat, View::kMaxPixelsPerBeat);
}

TEST(TimelineDeepZoom, FineRulerTicksAppearOnlyPastTheDefaultCeiling) {
    EXPECT_EQ(synth::ui::fineTickPlanFor(View::kMaxPixelsPerBeat, 120.0, 44100.0).stepBeats, 0.0);

    for (double ppb : {600.0, 4000.0, 30000.0, kDeepest}) {
        const auto plan = synth::ui::fineTickPlanFor(ppb, 120.0, 44100.0);
        ASSERT_GT(plan.stepBeats, 0.0) << ppb;
        EXPECT_GE(plan.stepBeats * ppb, 80.0) << "room for a label at " << ppb;
        const double start = 9.0 + 100.0 / ppb;
        EXPECT_FALSE(synth::ui::fineTicksIn(plan, start, start + 1000.0 / ppb).empty())
            << "a view inside one beat still has ticks at " << ppb;
    }
}

TEST(TimelineDeepZoom, FineTickLabelsNameTheBarBeatAndTheOffset) {
    const auto deepest = synth::ui::fineTickPlanFor(kDeepest, 120.0, 44100.0);
    ASSERT_TRUE(deepest.inSamples);
    const auto ticks = synth::ui::fineTicksIn(deepest, 9.0, 9.0 + 1000.0 / kDeepest);
    ASSERT_FALSE(ticks.empty());
    EXPECT_EQ(synth::ui::fineTickLabel(ticks.front(), deepest, 4.0),
              "3.2 +" + juce::String((int)deepest.stepAmount) + " smp");

    const auto coarse = synth::ui::fineTickPlanFor(1024.0, 120.0, 44100.0);
    ASSERT_FALSE(coarse.inSamples);
    EXPECT_EQ(synth::ui::fineTickLabel({0.2, 0, 2}, coarse, 4.0), "1.1 +100 ms");
}

// The bar.beat a fine tick names follows the song's meter changes, not only the first bar's signature.
TEST(TimelineDeepZoom, TickLabelCountsBarsThroughATimeSignatureChange) {
    synth::TempoChangeList changes;
    changes.put({1, 0.0, 3, 4}); // bar 2 on is 3/4
    const synth::TempoMapData meter(120.0, 4, 4, changes);
    const synth::ui::FineTickPlan plan{0.25, 125.0, false};
    EXPECT_EQ(synth::ui::fineTickLabel({7.25, 7, 1}, plan, 4.0, &meter), juce::String("3.1 +125 ms"));
    EXPECT_EQ(synth::ui::fineTickLabel({7.25, 7, 1}, plan, 4.0), juce::String("2.4 +125 ms"));
}

// Across a tempo change each side's ticks count its own milliseconds.
TEST(TimelineDeepZoom, FineTicksFollowTheTempoOnEachSideOfAChange) {
    synth::TempoChangeList changes;
    changes.put({1, 60.0, 0, 0}); // 60 bpm from beat 4
    const synth::TempoMapData map(120.0, 4, 4, changes);
    int before = 0, after = 0;
    synth::ui::forEachFineTick(map, 2048.0, 44100.0, 3.0, 5.0, [&](const auto& tick, const auto& plan) {
        const double msPerBeat = tick.beat < 4.0 ? 500.0 : 1000.0;
        (tick.beat < 4.0 ? before : after) += 1;
        EXPECT_NEAR(tick.step * plan.stepAmount, (tick.beat - (double)tick.wholeBeat) * msPerBeat, 1.0e-6);
    });
    EXPECT_GT(before, 0);
    EXPECT_GT(after, 0);
}
