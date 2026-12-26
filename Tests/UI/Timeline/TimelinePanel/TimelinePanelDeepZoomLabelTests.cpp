// TimelinePanelDeepZoomLabelTests.cpp
//
// The ruler's labels finer than a beat: a short offset on each tick, the full bar.beat and unit pinned at the left
// edge, and no two labels (or a label and a beat number or tempo flag) on top of each other at any zoom or scroll.

#include "Transport/TempoMap.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {
constexpr double kDeepest = 22050.0 * synth::ui::kTimelineMaxPixelsPerSample; // 120 BPM, 44.1 kHz
constexpr double kWidth = 1200.0;
const juce::String kDot = juce::String::fromUTF8(" \xc2\xb7 ");

std::vector<synth::ui::FineRulerLabel> layout(const synth::TempoMapData& map, double ppb, double leftBeat,
                                              const std::vector<juce::Range<float>>& flags = {}) {
    return synth::ui::layoutFineRulerLabels(map, ppb, 44100.0, 4.0, leftBeat, kWidth, flags);
}

synth::TempoMapData plainMap() { return synth::TempoMapData(120.0, 4, 4, {}); }

void expectNoOverlap(const std::vector<synth::ui::FineRulerLabel>& labels, const std::vector<juce::Range<float>>& flags,
                     const juce::String& where) {
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto& a = labels[i];
        for (std::size_t j = i + 1; j < labels.size(); ++j) {
            const auto& b = labels[j];
            EXPECT_TRUE(a.x + a.width <= b.x || b.x + b.width <= a.x)
                << where << ": '" << a.text << "' on '" << b.text << "'";
        }
        for (const auto& flag : flags)
            EXPECT_TRUE(a.x + a.width <= flag.getStart() || flag.getEnd() <= a.x) << where << ": " << a.text;
    }
}
} // namespace

TEST(TimelineDeepZoomLabels, ATickShowsOnlyItsOffsetAtEveryZoomStep) {
    for (const double ppb : {600.0, 2048.0, 8000.0, 30000.0, kDeepest}) {
        const auto plan = synth::ui::fineTickPlanFor(ppb, 120.0, 44100.0);
        const synth::ui::FineTick tick{9.0 + plan.stepBeats, 9, 1};
        const auto step = plan.stepAmount == std::round(plan.stepAmount) ? juce::String((int)plan.stepAmount)
                                                                         : juce::String(plan.stepAmount, 1);
        EXPECT_EQ(synth::ui::fineTickLabel(tick, plan, 4.0), "+" + step) << ppb;
    }
}

TEST(TimelineDeepZoomLabels, ThePositionAndUnitArePinnedAtTheLeftEdge) {
    const auto labels = layout(plainMap(), kDeepest, 2.1);
    ASSERT_GE(labels.size(), 2u);
    EXPECT_TRUE(labels.front().header);
    EXPECT_EQ(labels.front().text, "1.3" + kDot + "smp");
    EXPECT_FLOAT_EQ(labels.front().x, 3.0f);
    for (std::size_t i = 1; i < labels.size(); ++i) {
        EXPECT_FALSE(labels[i].header);
        EXPECT_TRUE(labels[i].text.startsWith("+")) << labels[i].text;
        EXPECT_FALSE(labels[i].text.containsAnyOf(" .")) << labels[i].text;
    }
    EXPECT_EQ(layout(plainMap(), 2048.0, 2.1).front().text, "1.3" + kDot + "ms");
}

TEST(TimelineDeepZoomLabels, AViewStartingOnABarStillNamesTheUnit) {
    for (const double left : {0.0, 4.0}) {
        const auto labels = layout(plainMap(), kDeepest, left);
        ASSERT_FALSE(labels.empty());
        EXPECT_EQ(labels.front().text, (left == 0.0 ? "1.1" : "2.1") + kDot + "smp");
        EXPECT_FLOAT_EQ(labels.front().x, 3.0f);
    }
}

TEST(TimelineDeepZoomLabels, TheIncomingLinePushesThePinnedPositionOut) {
    const double ppb = 4000.0;
    const auto labels = layout(plainMap(), ppb, 4.0 - 20.0 / ppb); // the bar line 20 px in
    ASSERT_GE(labels.size(), 2u);
    EXPECT_EQ(labels[0].text, "1.4" + kDot + "ms");
    EXPECT_LT(labels[0].x + labels[0].width, 20.0f); // pushed out ahead of the line
    EXPECT_EQ(labels[1].text, "2.1" + kDot + "ms");
    EXPECT_NEAR(labels[1].x, 23.0f, 0.01f);
}

TEST(TimelineDeepZoomLabels, NothingBelowTheDefaultCeiling) {
    EXPECT_TRUE(layout(plainMap(), 512.0, 2.1).empty());
    EXPECT_LT(layout(plainMap(), 520.0, 2.1).front().alpha, 0.2f); // fades in, so zooming out does not pop
}

// After a bar of 7/8 the lines sit on half beats, and offsets count from the line that is drawn.
TEST(TimelineDeepZoomLabels, OffsetsCountFromTheDrawnLineAfterAMeterChange) {
    synth::TempoChangeList changes;
    changes.put({1, 0.0, 7, 8});
    changes.put({2, 0.0, 4, 4});
    const synth::TempoMapData meter(120.0, 4, 4, changes);
    const synth::ui::FineTickPlan plan{0.25, 125.0, false};
    EXPECT_EQ(synth::ui::fineTickLabel({7.75, 7, 3}, plan, 4.0, &meter), juce::String("+125"));
    EXPECT_EQ(layout(meter, 2048.0, 7.6).front().text, "3.1" + kDot + "ms");
}

// One side of a tempo change counts milliseconds and the other samples: the odd side says so itself.
TEST(TimelineDeepZoomLabels, AUnitThatDiffersFromThePinnedOneIsWritten) {
    synth::TempoChangeList changes;
    changes.put({1, 30.0, 0, 0});
    const synth::TempoMapData map(960.0, 4, 4, changes);
    const double ppb = 50000.0;
    const auto before = synth::ui::fineTickPlanFor(ppb, 960.0, 44100.0);
    const auto after = synth::ui::fineTickPlanFor(ppb, 30.0, 44100.0);
    ASSERT_NE(before.inSamples, after.inSamples);
    for (const auto& label : layout(map, ppb, 4.0 - 600.0 / ppb))
        if (!label.header && label.x > 600.0f)
            EXPECT_TRUE(label.text.endsWith(after.inSamples ? "smp" : "ms")) << label.text;
}

TEST(TimelineDeepZoomLabels, NoLabelOverlapsAtAnyZoomOrScroll) {
    synth::TempoChangeList changes;
    changes.put({1, 0.0, 3, 4});
    changes.put({2, 70.0, 7, 8});
    const synth::TempoMapData map(120.0, 4, 4, changes);
    for (const double ppb : {513.0, 700.0, 2048.0, 9000.0, 30000.0, kDeepest}) {
        for (const double around : {0.0, 2.0, 4.0, 7.0, 10.5}) {
            for (double px = -400.0; px <= 400.0; px += 3.0) {
                const double left = around + px / ppb;
                if (left < 0.0)
                    continue;
                // A flag after each changed bar's number, as the ruler places them.
                std::vector<juce::Range<float>> flags;
                for (const double bar : {4.0, 7.0}) {
                    const float x = (float)((bar - left) * ppb) + 13.5f;
                    flags.push_back({x, x + 60.0f});
                }
                const auto labels = layout(map, ppb, left, flags);
                const auto where = "ppb " + juce::String(ppb) + " left " + juce::String(left, 6);
                expectNoOverlap(labels, flags, where);
                bool unit = false;
                for (const auto& label : labels)
                    unit = unit || label.text.endsWith("ms") || label.text.endsWith("smp");
                EXPECT_TRUE(labels.empty() || unit) << where;
            }
        }
    }
}

TEST(TimelineDeepZoomLabels, OffsetLabelsFadeAsTheyNearThePinnedPosition) {
    const double ppb = 4000.0;
    float last = -1.0f;
    double lastLeft = 0.0;
    for (double px = 0.0; px < 100.0; px += 1.0) {
        const double left = 2.0 + px / ppb;
        for (const auto& label : layout(plainMap(), ppb, left)) {
            const double beat = left + (label.x - 3.0f) / ppb;
            if (label.header || std::abs(beat - lastLeft) > 1e-6)
                continue;
            EXPECT_LE(std::abs(label.alpha - last), 0.1f) << px;
            last = label.alpha;
        }
        if (lastLeft == 0.0) {
            const auto labels = layout(plainMap(), ppb, left);
            ASSERT_GE(labels.size(), 2u);
            lastLeft = left + (labels[1].x - 3.0f) / ppb;
            last = labels[1].alpha;
        }
    }
    EXPECT_LT(last, 0.1f);
}
