// TimelinePanelDeepZoomTests.cpp
//
// The timeline's own zoom ceiling (a number of pixels per sample, so single samples show), reached through the real
// Cmd+wheel path, and the ruler ticks finer than a beat that keep the strip readable there. The piano roll and drum
// machine keep the shared default.

#include "TimelinePanelTestEvents.h"
#include "Transport/TempoMap.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {
using View = synth::ui::TimelineViewState;
using Mode = synth::ui::TimeDisplayMode;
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
    const synth::TempoMapData map(120.0, 4, 4, {});
    for (const auto mode : {Mode::Bars, Mode::Time, Mode::Both}) {
        EXPECT_EQ(synth::ui::fineTickPlanFor(mode, View::kMaxPixelsPerBeat, 120.0).step, 0.0);
        for (double ppb : {600.0, 4000.0, 30000.0, kDeepest}) {
            const double start = 9.0 + 100.0 / ppb, end = start + 1000.0 / ppb;
            std::vector<double> beats;
            synth::ui::forEachFineTick(map, mode, ppb, 4.0, start, end,
                                       [&](const auto& tick, const auto&) { beats.push_back(tick.beat); });
            const bool pastOneTick = mode != Mode::Time && ppb == kDeepest; // 183 px each: they only spread out
            EXPECT_GE(beats.size(), pastOneTick ? 4u : 2u) << "a view inside one beat still has ticks at " << ppb;
            for (std::size_t i = 1; i < beats.size(); ++i)
                EXPECT_GE((beats[i] - beats[i - 1]) * ppb, 79.0) << "room for a label at " << ppb;
        }
    }
}

// Clock ticks sit on round times on both sides of a tempo change and along a ramp.
TEST(TimelineDeepZoom, ClockTicksAreRoundTimesAcrossAChangeAndARamp) {
    synth::TempoChangeList changes;
    changes.put({1, 60.0, 0, 0}); // 60 bpm from beat 4
    synth::TempoChange ramp{3, 240.0, 0, 0};
    ramp.ramp = true;
    changes.put(ramp);
    const synth::TempoMapData map(120.0, 4, 4, changes);
    for (const double ppb : {600.0, 2048.0, 20000.0}) {
        for (const double from : {3.0, 5.0, 7.5, 9.0, 11.5}) {
            int seen = 0;
            double last = -1.0, lastStep = 0.0;
            synth::ui::forEachFineTick(
                map, Mode::Time, ppb, 4.0, from, from + 1.5, [&](const auto& tick, const auto& plan) {
                    ++seen;
                    EXPECT_NEAR(map.secondsFromBeat(tick.beat) * 1000.0, tick.amount, 1.0e-6);
                    EXPECT_NEAR(std::remainder(tick.amount, plan.step), 0.0, 1.0e-6);
                    EXPECT_GT(tick.beat, last);
                    if (plan.step == lastStep) // two steps may meet closer where the tempo changes
                        EXPECT_GE((tick.beat - last) * ppb, 79.0);
                    last = tick.beat;
                    lastStep = plan.step;
                });
            EXPECT_GT(seen, 0) << ppb << " from " << from;
        }
    }
}
