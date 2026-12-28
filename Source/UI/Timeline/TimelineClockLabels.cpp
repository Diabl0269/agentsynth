#include "UI/Timeline/TimelineClockLabels.h"

#include "UI/Timeline/TimelineZoomDepth.h"
#include "UI/Timeline/TransportReadout.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kBeatCharWidth = 5.4f;
constexpr float kClockLabelPadPx = 3.0f; // from the line to its text, where a bar number starts
constexpr float kClockLabelGapPx = 6.0f; // least air between two labels
constexpr double kMinBarLabelSpacingPx = 40.0;

double beatOfBar(const synth::TempoMapData& map, double beatsPerBar, std::int64_t bar) {
    return map.hasMeterChanges() ? map.beatOfBar(bar) : (double)bar * beatsPerBar;
}

// The song's shortest bar and fastest tempo, so one spacing holds everywhere and nothing changes as the view scrolls.
struct Tightest {
    double beatsPerBar;
    double bpm = 1.0;
};
Tightest tightestOf(const synth::TempoMapData& map, double beatsPerBar) {
    Tightest tightest{beatsPerBar};
    for (int i = 0; i < map.segmentCount(); ++i) {
        const auto& segment = map.segment(i);
        tightest.bpm = std::max({tightest.bpm, segment.bpm, segment.endBpm});
        if (map.hasMeterChanges())
            tightest.beatsPerBar = std::min(tightest.beatsPerBar, segment.beatsPerBar());
    }
    return tightest;
}

// Room for a clock time of a view that shows the song up to `lastSeconds`.
double roomFor(double lastSeconds, int decimals) {
    const int length = formatClock(lastSeconds, decimals).length();
    return std::max(kMinBarLabelSpacingPx,
                    (double)((float)length * kRulerBarCharWidth + kClockLabelPadPx + kClockLabelGapPx));
}

// Which lines show their time at this zoom: every beat, or every `stride`-th bar.
struct ClockSpacing {
    bool onBeats = false;
    std::int64_t stride = 1;
};
ClockSpacing clockSpacingFor(const synth::TempoMapData& map, double pixelsPerBeat, double beatsPerBar,
                             double lastSeconds) {
    ClockSpacing spacing;
    spacing.onBeats = pixelsPerBeat >= roomFor(lastSeconds, 3);
    if (spacing.onBeats)
        return spacing;
    const auto tightest = tightestOf(map, beatsPerBar);
    const auto secondsApart = [&] { return tightest.beatsPerBar * (double)spacing.stride * 60.0 / tightest.bpm; };
    while (tightest.beatsPerBar * pixelsPerBeat * (double)spacing.stride <
           roomFor(lastSeconds, clockDecimalsFor(secondsApart())))
        spacing.stride *= 2;
    return spacing;
}

// Decimals for the time on the bar or beat line `line`, when every line shows its own.
int lineClockDecimals(const synth::TempoMapData& map, double beatsPerBar, const RulerLine& line) {
    const double here = map.secondsFromBeat(line.beat);
    double gap = map.secondsFromBeat(line.next) - here;
    if (line.beat > 1.0e-6)
        gap = std::min(gap, here - map.secondsFromBeat(rulerLineAtOrBefore(map, beatsPerBar, line.beat - 1.0e-6).beat));
    return clockDecimalsFor(gap);
}
} // namespace

int clockDecimalsFor(double gapSeconds) noexcept { return gapSeconds < 1.0 - 1.0e-9 ? 3 : 0; }

int barClockDecimals(const synth::TempoMapData& map, double beatsPerBar, std::int64_t bar, std::int64_t stride) {
    const auto secondsAt = [&](std::int64_t at) { return map.secondsFromBeat(beatOfBar(map, beatsPerBar, at)); };
    const double here = secondsAt(bar);
    double gap = secondsAt(bar + stride) - here;
    if (bar >= stride)
        gap = std::min(gap, here - secondsAt(bar - stride));
    return clockDecimalsFor(gap);
}

float barClockWidth(const synth::TempoMapData& map, double pixelsPerBeat, double beatsPerBar, std::int64_t bar) {
    const double beat = beatOfBar(map, beatsPerBar, bar);
    const double seconds = map.secondsFromBeat(beat);
    const auto spacing = clockSpacingFor(map, pixelsPerBeat, beatsPerBar, seconds);
    const int decimals = spacing.onBeats
                             ? lineClockDecimals(map, beatsPerBar, rulerLineAtOrBefore(map, beatsPerBar, beat))
                             : barClockDecimals(map, beatsPerBar, bar, spacing.stride);
    return (float)formatClock(seconds, decimals).length() * kRulerBarCharWidth;
}

std::vector<ClockLabel> layoutClockLabels(const synth::TempoMapData& map, double pixelsPerBeat, double beatsPerBar,
                                          double leftBeat, double widthPx,
                                          const std::vector<juce::Range<float>>& occupied) {
    std::vector<ClockLabel> labels;
    if (!(pixelsPerBeat > 0.0) || !(beatsPerBar > 0.0) || !(widthPx > 0.0))
        return labels;
    const double endBeat = leftBeat + widthPx / pixelsPerBeat;
    const double lastSeconds = map.secondsFromBeat(std::max(0.0, endBeat));
    const auto spacing = clockSpacingFor(map, pixelsPerBeat, beatsPerBar, lastSeconds);

    const auto add = [&](double beat, int decimals, bool bar, double next) {
        ClockLabel label;
        label.text = formatClock(map.secondsFromBeat(beat), decimals);
        label.beat = beat;
        label.x = (float)((beat - leftBeat) * pixelsPerBeat) + kClockLabelPadPx;
        label.width = (float)label.text.length() * (bar ? kRulerBarCharWidth : kBeatCharWidth);
        label.bar = bar;
        // A line close behind (the half beat of a 7/8 bar) leaves a beat no room; a bar keeps its time.
        const bool fits = bar || label.x + label.width <= (next - leftBeat) * pixelsPerBeat;
        const bool covered = std::any_of(occupied.begin(), occupied.end(), [&](const auto& span) {
            return span.getStart() < label.x + label.width && span.getEnd() > label.x;
        });
        if (fits && !covered && label.x + label.width > 0.0f && label.x < widthPx)
            labels.push_back(label);
    };
    // A label's own width before the left edge, so one that is scrolled half out still shows.
    const double startBeat = std::max(0.0, leftBeat - roomFor(lastSeconds, 3) / pixelsPerBeat);
    if (spacing.onBeats) {
        for (auto line = rulerLineAtOrBefore(map, beatsPerBar, startBeat); line.beat <= endBeat;
             line = rulerLineAtOrBefore(map, beatsPerBar, line.next))
            add(line.beat, lineClockDecimals(map, beatsPerBar, line), line.beatInBar == 0, line.next);
        return labels;
    }
    synth::forEachBar(&map, beatsPerBar, startBeat, endBeat, [&](std::int64_t bar, double barBeat, double) {
        if (bar >= 0 && bar % spacing.stride == 0)
            add(barBeat, barClockDecimals(map, beatsPerBar, bar, spacing.stride), true, barBeat);
    });
    return labels;
}

} // namespace synth::ui
