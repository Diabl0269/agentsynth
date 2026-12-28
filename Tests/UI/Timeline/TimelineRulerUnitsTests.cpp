// What the ruler reads in: bars, clock time or both, the same at every zoom, one choice with the transport readout, and
// one set of ticks with the lane grid.

#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelineClockLabels.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <cmath>
#include <gtest/gtest.h>
#include <set>

namespace {
using Mode = synth::ui::TimeDisplayMode;
constexpr double kWidth = 1200.0;
constexpr double kDeepest = 22050.0 * synth::ui::kTimelineMaxPixelsPerSample;

synth::TempoMapData plainMap(double bpm) { return synth::TempoMapData(bpm, 4, 4, {}); }

// A jump, a ramp, a bar of 7/8 and back.
synth::TempoMapData busyMap() {
    synth::TempoChangeList changes;
    changes.put({1, 50.0, 0, 0});
    changes.put({2, 0.0, 7, 8});
    synth::TempoChange ramp{4, 300.0, 4, 4};
    ramp.ramp = true;
    changes.put(ramp);
    return synth::TempoMapData(140.0, 4, 4, changes);
}

std::vector<synth::TempoMapData> maps() { return {plainMap(120.0), plainMap(37.0), plainMap(960.0), busyMap()}; }

struct PanelRig {
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;

    PanelRig() {
        transport.prepare(44100.0, 512);
        panel.setSize(1200, 260);
        panel.setTransport(&transport);
    }
    juce::Image paint() {
        juce::Image image(juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        panel.paintEntireComponent(g, false);
        return image;
    }
};

std::vector<std::pair<juce::String, bool>> unitRows(juce::PopupMenu& menu) {
    std::vector<std::pair<juce::String, bool>> rows;
    juce::PopupMenu::MenuItemIterator it(menu);
    bool inUnits = false;
    while (it.next()) {
        const auto& item = it.getItem();
        if (item.isSectionHeader)
            inUnits = item.text == "Ruler shows";
        else if (inUnits)
            rows.emplace_back(item.text, item.isTicked);
    }
    return rows;
}

bool pick(juce::PopupMenu& menu, const juce::String& text) {
    juce::PopupMenu::MenuItemIterator it(menu);
    while (it.next())
        if (it.getItem().text == text && it.getItem().action) {
            it.getItem().action();
            return true;
        }
    return false;
}
} // namespace

// Zooming never changes the unit: no samples anywhere, no milliseconds in Bars, only clock times in Time.
TEST(TimelineRulerUnits, TheUnitNeverChangesWithTheZoom) {
    for (const auto& map : maps()) {
        for (double ppb = 513.0; ppb <= kDeepest * 4.0; ppb *= 1.7) {
            for (const double left : {0.0, 3.9, 7.4, 11.2, 13.0, 30.0}) {
                const auto labels = [&](Mode mode) {
                    return synth::ui::layoutFineRulerLabels(map, mode, ppb, 4.0, left, kWidth);
                };
                for (const auto mode : {Mode::Bars, Mode::Time, Mode::Both}) {
                    const auto all = labels(mode);
                    EXPECT_FALSE(all.empty()) << ppb << " at " << left;
                    int clocks = 0;
                    for (const auto& label : all) {
                        EXPECT_FALSE(label.text.contains("smp") || label.text.contains("ms")) << label.text;
                        EXPECT_EQ(label.clock, label.text.contains(":")) << label.text;
                        if (!label.clock)
                            EXPECT_TRUE(label.header ? label.text.endsWith("ticks") : label.text.startsWith("+"))
                                << label.text;
                        clocks += label.clock ? 1 : 0;
                    }
                    EXPECT_EQ(clocks, mode == Mode::Time ? (int)all.size() : mode == Mode::Both ? clocks : 0);
                    if (mode == Mode::Both)
                        EXPECT_GT(clocks, 0) << "the pinned position has its time";
                }
            }
        }
    }
}

TEST(TimelineRulerUnits, TheBothPositionCarriesTheTimeOfTheLineItCountsFrom) {
    const auto labels = synth::ui::layoutFineRulerLabels(plainMap(120.0), Mode::Both, 4000.0, 4.0, 5.1, kWidth);
    ASSERT_GE(labels.size(), 3u);
    EXPECT_EQ(labels[0].text, juce::String::fromUTF8("2.2 \xc2\xb7 ticks"));
    EXPECT_EQ(labels[1].text, "00:02.500");
    EXPECT_TRUE(labels[1].header);
    EXPECT_GE(labels[1].x, labels[0].x + labels[0].width);
}

// No two clock times on screen read the same, none overlap, and each says where it is.
TEST(TimelineRulerUnits, NoClockTimeRepeatsAtAnyZoom) {
    for (const auto& map : maps()) {
        for (double ppb = 2.0; ppb <= kDeepest; ppb *= 1.31) {
            for (const double left : {0.0, 3.7, 9.6, 14.2, 640.3}) {
                const auto where = juce::String(ppb) + " at " + juce::String(left);
                std::set<juce::String> seen;
                float right = -1.0e9f;
                for (const auto& label : synth::ui::layoutClockLabels(map, ppb, 4.0, left, kWidth)) {
                    EXPECT_TRUE(seen.insert(label.text).second) << label.text << " twice, " << where;
                    EXPECT_GE(label.x, right) << label.text << " overlaps, " << where;
                    right = label.x + label.width;
                    EXPECT_NEAR(label.x, (label.beat - left) * ppb + 3.0, 0.1) << where;
                }
                if (ppb < 512.0) // closer in, no line may be on screen: the fine labels take over
                    EXPECT_FALSE(seen.empty()) << where;
                seen.clear();
                for (const auto& label : synth::ui::layoutFineRulerLabels(map, Mode::Time, ppb, 4.0, left, kWidth))
                    EXPECT_TRUE(seen.insert(label.text).second) << label.text << " twice, " << where;
            }
        }
    }
}

TEST(TimelineRulerUnits, ClockTimesShowMillisecondsOnlyUnderASecondApart) {
    const auto far = synth::ui::layoutClockLabels(plainMap(120.0), 24.0, 4.0, 0.0, kWidth);
    ASSERT_GE(far.size(), 2u);
    EXPECT_EQ(far[0].text, "00:00");
    EXPECT_EQ(far[1].text, "00:02");
    const auto beats = synth::ui::layoutClockLabels(plainMap(120.0), 100.0, 4.0, 0.0, kWidth);
    ASSERT_GE(beats.size(), 2u);
    EXPECT_EQ(beats[1].text, "00:00.500");
    EXPECT_FALSE(beats[1].bar);
    // At 60 a beat is a whole second: nothing to add.
    EXPECT_EQ(synth::ui::layoutClockLabels(plainMap(60.0), 100.0, 4.0, 0.0, kWidth)[1].text, "00:01");
}

// The same labelled bars whatever the scroll position, so none flickers on and off while scrolling.
TEST(TimelineRulerUnits, ScrollingNeverChangesWhichLinesShowTheirTime) {
    const auto map = busyMap();
    for (const double ppb : {6.0, 24.0, 70.0, 130.0}) {
        std::set<double> known;
        for (const auto& label : synth::ui::layoutClockLabels(map, ppb, 4.0, 0.0, 6000.0))
            known.insert(std::round(label.beat * 1000.0));
        for (double left = 0.0; left < 12.0; left += 0.37)
            for (const auto& label : synth::ui::layoutClockLabels(map, ppb, 4.0, left, 400.0))
                EXPECT_EQ(known.count(std::round(label.beat * 1000.0)), 1u) << label.text << " at " << ppb;
    }
}

TEST(TimelineRulerUnits, TheMenuTicksTheReadoutsModeAndAPickSetsIt) {
    PanelRig rig;
    auto& ruler = rig.panel.getRuler();
    auto& bar = rig.panel.getTransportBar();
    for (const auto mode : {Mode::Time, Mode::Both, Mode::Bars}) {
        auto menu = ruler.buildRulerMenu(0);
        ASSERT_TRUE(pick(menu, synth::ui::timeDisplayModeName(mode)));
        EXPECT_EQ(bar.getTimeDisplayMode(), mode);
        EXPECT_EQ(ruler.getTimeDisplayMode(), mode);
        auto after = ruler.buildRulerMenu(0);
        const auto rows = unitRows(after);
        ASSERT_EQ(rows.size(), 3u);
        for (const auto& [text, ticked] : rows)
            EXPECT_EQ(ticked, text == synth::ui::timeDisplayModeName(mode)) << text;
    }
    bar.cycleTimeDisplayMode(); // the readout's click and the shortcut
    EXPECT_EQ(ruler.getTimeDisplayMode(), Mode::Time);
}

// The strip and the lanes under it: every tick of the chosen unit is drawn in both, at the same place.
TEST(TimelineRulerUnits, TheLaneGridDrawsTheRulersTicksInEveryMode) {
    PanelRig rig;
    auto& view = rig.panel.getViewState();
    auto& ruler = rig.panel.getRuler();
    view.maxPixelsPerBeat = kDeepest;
    view.pixelsPerBeat = 3000.0;
    view.firstVisibleBeat = 1.3;
    view.snap = synth::ui::TimelineViewState::Snap::Bar; // no snap lines among the ticks
    for (const auto mode : {Mode::Bars, Mode::Time, Mode::Both}) {
        rig.panel.getTransportBar().setTimeDisplayMode(mode);
        const auto image = rig.paint();
        const int rulerY = ruler.getY() + ruler.getHeight() * 5 / 8;
        const int laneY = rig.panel.getLanesBounds().getBottom() - 12;
        const auto columns = [&](int y) {
            std::set<int> lit;
            for (int x = ruler.getX() + 2; x < ruler.getRight() - 2; ++x)
                if (image.getPixelAt(x, y) != image.getPixelAt(x - 1, y) &&
                    image.getPixelAt(x, y) != image.getPixelAt(x + 1, y))
                    lit.insert(x - ruler.getX());
            return lit;
        };
        std::set<int> expected;
        synth::ui::forEachFineTick(rig.transport.getTempoMap(), mode, view.pixelsPerBeat, 4.0, view.firstVisibleBeat,
                                   view.xToBeat((double)ruler.getWidth()), [&](const auto& tick, const auto&) {
                                       const int x =
                                           (int)synth::ui::TimelineViewState::pixelOf(view.beatToX(tick.beat));
                                       if (x > 2 && x < ruler.getWidth() - 3)
                                           expected.insert(x);
                                   });
        ASSERT_GE(expected.size(), 5u);
        const auto inRuler = columns(rulerY), inLanes = columns(laneY);
        for (const int x : expected) {
            EXPECT_EQ(inRuler.count(x), 1u) << "ruler, mode " << (int)mode << " x " << x;
            EXPECT_TRUE(inLanes.count(x) + inLanes.count(x - 1) == 1u) << "lanes, mode " << (int)mode << " x " << x;
        }
    }
}

// A change of mode fades, a second one turns round where the first got to, and what two modes share never dims.
TEST(TimelineRulerUnits, AModeChangeCrossFadesAndTurnsRoundWithoutAJump) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    {
        synth::TransportService transport;
        transport.prepare(44100.0, 512);
        synth::ui::TimelineViewState view;
        synth::ui::TimelineRulerComponent ruler(view);
        ruler.setSize(1200, 30);
        ruler.setTransport(&transport);
        int gridFrames = 0;
        ruler.onFineTicksChanged = [&] { ++gridFrames; };

        ruler.setTimeDisplayMode(Mode::Both);
        ASSERT_TRUE(ruler.isUnitFadingForTest());
        ruler.stepUnitFadeForTest(0.0);
        ruler.stepUnitFadeForTest(60.0);
        EXPECT_FLOAT_EQ(ruler.getUnitMix().musical, 1.0f) << "the bar numbers stay";
        const float beside = ruler.getUnitMix().beside;
        EXPECT_GT(beside, 0.0f);
        EXPECT_LT(beside, 1.0f);
        EXPECT_GT(gridFrames, 0);

        ruler.setTimeDisplayMode(Mode::Time);
        EXPECT_FLOAT_EQ(ruler.getUnitMix().beside, beside) << "it starts from where the fade was";
        ruler.completeUnitFadeForTest();
        EXPECT_FLOAT_EQ(ruler.getUnitMix().time(), 1.0f);
        EXPECT_FLOAT_EQ(ruler.getUnitMix().beside, 0.0f);
        EXPECT_FALSE(ruler.isUnitFadingForTest());
    }
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

// In Time a tempo flag stands after its bar's time instead of on it.
TEST(TimelineRulerUnits, ATempoFlagLeavesRoomForItsBarsTime) {
    PanelRig rig;
    synth::TempoChangeList changes;
    changes.put({1, 60.0, 0, 0});
    ASSERT_TRUE(rig.transport.setTempoChanges(changes));
    auto& ruler = rig.panel.getRuler();
    ruler.syncTempoChips();
    for (const double ppb : {24.0, 120.0}) {
        rig.panel.getViewState().pixelsPerBeat = ppb;
        rig.panel.getTransportBar().setTimeDisplayMode(Mode::Time);
        const auto chips = ruler.buildTempoChips();
        ASSERT_EQ(chips.size(), 1u);
        bool shown = false;
        for (const auto& label :
             synth::ui::layoutClockLabels(rig.transport.getTempoMap(), ppb, 4.0, 0.0, (double)ruler.getWidth(),
                                          {chips.front().bounds.getHorizontalRange()}))
            shown = shown || label.beat == 4.0;
        EXPECT_TRUE(shown) << ppb;
    }
}
