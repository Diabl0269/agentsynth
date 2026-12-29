#include "TimelineZoomDepth.h"

#include "TimelineViewState.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Wide enough apart for an offset label each, with air between them.
constexpr double kMinFineTickSpacingPx = 80.0;
// The same for a whole clock time, hours and all.
constexpr double kMinClockTickSpacingPx = 88.0;
// The ruler's small label size, estimated from the character count so layout is the same with every font.
constexpr float kCharWidth = 5.4f;
constexpr float kLabelPadPx = 4.0f;  // from a line, or the left edge, to its text
constexpr float kLabelGapPx = 4.0f;  // least air between two labels
constexpr float kFadePx = 16.0f;     // an offset label fades over this as it nears the pinned position
constexpr float kLineRoomPx = 30.0f; // after a line, past its own "2.3"
// Labels fade in over this many pixels per beat past the default ceiling, so zooming out does not pop them.
constexpr double kZoomFadePx = 64.0;
// The ceiling is measured over this many beats, so the sample rounding at each end does not show in it.
constexpr int kBeatsMeasured = 64;
constexpr double kMsSteps[] = {500.0, 200.0, 100.0, 50.0, 20.0, 10.0, 5.0, 2.0, 1.0, 0.5, 0.2, 0.1, 0.05, 0.02, 0.01};
constexpr double kTickSteps[] = {240.0, 120.0, 60.0, 30.0, 10.0, 5.0, 2.0, 1.0};
constexpr double kTicksPerBeat = 960.0; // as in the transport's BAR.BEAT.TICKS
constexpr double kLineEpsilon = 1.0e-9;
} // namespace

double timelineMaxPixelsPerBeat(const synth::TempoMap& tempo, double atBeat) noexcept {
    const double from = std::max(0.0, std::floor(atBeat));
    const auto samples = tempo.sampleFromBeat(from + kBeatsMeasured) - tempo.sampleFromBeat(from);
    const double samplesPerBeat = (double)samples / kBeatsMeasured;
    return std::max(TimelineViewState::kMaxPixelsPerBeat, samplesPerBeat * kTimelineMaxPixelsPerSample);
}

FineTickPlan fineTickPlanFor(TimeDisplayMode mode, double pixelsPerBeat, double bpm) noexcept {
    const bool time = mode == TimeDisplayMode::Time;
    FineTickPlan plan{0.0, time ? FineUnit::Milliseconds : FineUnit::Ticks};
    if (!(pixelsPerBeat > TimelineViewState::kMaxPixelsPerBeat) || !(bpm > 0.0))
        return plan;
    // Coarsest to finest; the finest step still far enough apart wins.
    if (time) {
        const double pixelsPerMs = pixelsPerBeat * bpm / 60000.0;
        for (const double ms : kMsSteps)
            if (ms * pixelsPerMs >= kMinClockTickSpacingPx)
                plan.step = ms;
    } else {
        for (const double ticks : kTickSteps)
            if (ticks / kTicksPerBeat * pixelsPerBeat >= kMinFineTickSpacingPx)
                plan.step = ticks;
    }
    return plan;
}

RulerLine rulerLineAtOrBefore(const synth::TempoMapData& map, double beatsPerBar, double beat) {
    RulerLine line;
    double barStart = 0.0, barLength = std::max(1.0e-3, beatsPerBar);
    if (map.hasMeterChanges()) {
        line.bar = map.barAtBeat(beat + kLineEpsilon);
        barStart = map.beatOfBar(line.bar);
        barLength = map.beatOfBar(line.bar + 1) - barStart;
    } else {
        line.bar = (std::int64_t)std::floor((beat + kLineEpsilon) / barLength);
        barStart = (double)line.bar * barLength;
    }
    line.beatInBar = (int)std::floor(beat - barStart + kLineEpsilon);
    line.beat = barStart + line.beatInBar;
    line.next = std::min(line.beat + 1.0, barStart + barLength);
    return line;
}

namespace {
using FineTickFn = std::function<void(const FineTick&, const FineTickPlan&)>;

// Both walks work each tick out as a whole number of steps, never by adding steps up, so none drifts.
void musicalTicksIn(const RulerLine& line, const FineTickPlan& plan, double from, double to, const FineTickFn& fn) {
    const double stepBeats = plan.step / kTicksPerBeat;
    for (auto k = std::max<std::int64_t>(1, (std::int64_t)std::ceil((from - line.beat) / stepBeats - 1.0e-6));; ++k) {
        const double beat = line.beat + (double)k * stepBeats;
        if (beat >= line.next - kLineEpsilon || beat > to)
            return;
        fn({beat, (double)k * plan.step, false}, plan);
    }
}

// Round clock times, wherever they fall in the beat; one that lands on the next line belongs to that line's walk.
void clockTicksIn(const synth::TempoMapData& map, const RulerLine& line, const FineTickPlan& plan, double pixelsPerBeat,
                  double from, double to, const FineTickFn& fn) {
    const double step = plan.step / 1000.0;
    const double end = map.secondsFromBeat(line.next) - step * 1.0e-6;
    const double start = map.secondsFromBeat(std::max(from, line.beat));
    for (auto k = (std::int64_t)std::ceil(start / step - 1.0e-6); (double)k * step < end; ++k) {
        const double beat = std::max(line.beat, map.beatFromSeconds((double)k * step));
        if (beat > to)
            return;
        fn({beat, (double)k * plan.step, (beat - line.beat) * pixelsPerBeat < 0.5}, plan);
    }
}
} // namespace

void forEachFineTick(const synth::TempoMapData& map, TimeDisplayMode mode, double pixelsPerBeat, double beatsPerBar,
                     double startBeat, double endBeat, const FineTickFn& fn) {
    const double from = std::max(0.0, startBeat);
    if (!(pixelsPerBeat > TimelineViewState::kMaxPixelsPerBeat) || !(endBeat > from))
        return;
    for (auto line = rulerLineAtOrBefore(map, beatsPerBar, from); line.beat <= endBeat;
         line = rulerLineAtOrBefore(map, beatsPerBar, line.next)) {
        const double slowest = std::min(map.bpmAtBeat(line.beat), map.bpmAtBeat(line.next - kLineEpsilon));
        const auto plan = fineTickPlanFor(mode, pixelsPerBeat, slowest);
        if (!(plan.step > 0.0))
            continue;
        if (plan.unit == FineUnit::Ticks)
            musicalTicksIn(line, plan, from, endBeat, fn);
        else
            clockTicksIn(map, line, plan, pixelsPerBeat, from, endBeat, fn);
    }
}

namespace {

float labelWidth(const juce::String& text) { return (float)text.length() * kCharWidth + 2.0f; }

bool hits(const std::vector<juce::Range<float>>& occupied, float x, float width) {
    return std::any_of(occupied.begin(), occupied.end(),
                       [&](const auto& span) { return span.getStart() < x + width && span.getEnd() > x; });
}

// `x` moved right until the label clears every occupied span it would sit on.
float clearOf(const std::vector<juce::Range<float>>& occupied, float x, float width) {
    for (std::size_t pass = 0; pass < occupied.size(); ++pass)
        for (const auto& span : occupied)
            if (span.getStart() < x + width && span.getEnd() > x)
                x = span.getEnd() + kLabelGapPx;
    return x;
}

struct FineRulerView {
    const synth::TempoMapData& map;
    double pixelsPerBeat, beatsPerBar, leftBeat;

    float xOf(double beat) const { return (float)((beat - leftBeat) * pixelsPerBeat); }
    RulerLine lineAt(double beat) const { return rulerLineAtOrBefore(map, beatsPerBar, beat); }
};

// The full position, with its clock time after it for as much as `clockAmount` says.
struct Header {
    FineRulerLabel position, clock;
    float width = 0.0f;

    void moveTo(float x) {
        position.x = x;
        clock.x = x + position.width + kLabelGapPx;
    }
};

Header headerFor(const FineRulerView& view, const RulerLine& at, float clockAmount) {
    const auto text = juce::String(at.bar + 1) + "." + juce::String(at.beatInBar + 1) +
                      juce::String::fromUTF8(" \xc2\xb7 ") + "ticks";
    Header header{{text, 0.0f, labelWidth(text), 1.0f, true, false}, {}, labelWidth(text)};
    if (clockAmount > 0.0f) {
        const auto time = formatClock(view.map.secondsFromBeat(at.beat), 3);
        header.clock = {time, 0.0f, labelWidth(time), clockAmount, true, true};
        header.width += (kLabelGapPx + header.clock.width) * clockAmount;
    }
    return header;
}

// The full position, pinned at the left edge until the next line pushes it out, as a sticky list heading is. While it
// is being pushed, the incoming line carries the full position, so the unit is never off screen.
std::vector<Header> fineRulerHeaders(const FineRulerView& view, const std::vector<juce::Range<float>>& occupied,
                                     float clockAmount) {
    std::vector<Header> headers;
    const auto line = view.lineAt(std::max(0.0, view.leftBeat));
    auto pinned = headerFor(view, line, clockAmount);
    const float rest = std::max(kLabelPadPx, view.xOf(line.beat) + kLabelPadPx);
    const float wanted = clearOf(occupied, rest, pinned.width);
    const float x = std::min(wanted, view.xOf(line.next) - pinned.width - kLabelGapPx);
    pinned.moveTo(x);
    if (x + pinned.width > 0.0f && !hits(occupied, x, pinned.width))
        headers.push_back(pinned);
    if (x < wanted) {
        const auto next = view.lineAt(line.next);
        auto incoming = headerFor(view, next, clockAmount);
        incoming.moveTo(clearOf(occupied, view.xOf(next.beat) + kLabelPadPx, incoming.width));
        headers.push_back(incoming);
    }
    return headers;
}

// How much of an offset label shows beside the headers: nothing where they would touch.
float alphaBesideHeaders(const std::vector<Header>& headers, float x, float width) {
    float alpha = 1.0f;
    for (const auto& header : headers) {
        if (x + width + kLabelGapPx <= header.position.x)
            continue;
        const float clear = x - (header.position.x + header.width + kLabelGapPx);
        alpha = std::min(alpha, juce::jlimit(0.0f, 1.0f, clear / kFadePx));
    }
    return alpha;
}

// Offsets beside the pinned position they count from.
void addMusicalLabels(std::vector<FineRulerLabel>& labels, const FineRulerView& view, TimeDisplayMode mode,
                      double endBeat, const std::vector<juce::Range<float>>& occupied, float clockAmount) {
    const auto headers = fineRulerHeaders(view, occupied, mode == TimeDisplayMode::Both ? clockAmount : 0.0f);
    for (const auto& header : headers) {
        labels.push_back(header.position);
        if (header.clock.alpha > 0.0f && header.clock.text.isNotEmpty())
            labels.push_back(header.clock);
    }
    float previousRight = -1.0e9f;
    forEachFineTick(view.map, mode, view.pixelsPerBeat, view.beatsPerBar, view.leftBeat, endBeat,
                    [&](const FineTick& tick, const FineTickPlan& plan) {
                        const auto line = view.lineAt(tick.beat);
                        const auto text = fineTickLabel(tick, plan);
                        const float x = view.xOf(tick.beat) + kLabelPadPx, width = labelWidth(text);
                        // Never over the line before it and its number, the line after it, a flag or the label to its
                        // left.
                        if (x - kLabelPadPx - view.xOf(line.beat) < kLineRoomPx || x + width > view.xOf(line.next) ||
                            x < previousRight + kLabelGapPx || hits(occupied, x, width))
                            return;
                        previousRight = x + width;
                        const float alpha = alphaBesideHeaders(headers, x, width);
                        if (alpha > 0.0f)
                            labels.push_back({text, x, width, alpha, false, false});
                    });
}

// Whole clock times; the walk starts a label's width before the left edge, so one slides out rather than vanishing.
void addClockLabels(std::vector<FineRulerLabel>& labels, const FineRulerView& view, double endBeat,
                    const std::vector<juce::Range<float>>& occupied) {
    const double startBeat = view.leftBeat - kMinClockTickSpacingPx / view.pixelsPerBeat;
    forEachFineTick(view.map, TimeDisplayMode::Time, view.pixelsPerBeat, view.beatsPerBar, startBeat, endBeat,
                    [&](const FineTick& tick, const FineTickPlan& plan) {
                        const auto text = fineTickLabel(tick, plan);
                        const float x = view.xOf(tick.beat) + kLabelPadPx, width = labelWidth(text);
                        if (x + width > 0.0f && !hits(occupied, x, width) &&
                            (labels.empty() || x >= labels.back().x + labels.back().width + kLabelGapPx))
                            labels.push_back({text, x, width, 1.0f, false, true});
                    });
}

} // namespace

juce::String fineTickLabel(const FineTick& tick, const FineTickPlan& plan) {
    if (plan.unit == FineUnit::Ticks)
        return "+" + juce::String((std::int64_t)std::llround(tick.amount));
    // As many decimals as the step needs to tell two neighbours apart, milliseconds at least.
    const int decimals = plan.step >= 1.0 ? 3 : plan.step >= 0.1 ? 4 : 5;
    return formatClock(tick.amount / 1000.0, decimals);
}

float fineLabelZoomAmount(double pixelsPerBeat) noexcept {
    return (float)juce::jlimit(0.0, 1.0, (pixelsPerBeat - TimelineViewState::kMaxPixelsPerBeat) / kZoomFadePx);
}

std::vector<FineRulerLabel> layoutFineRulerLabels(const synth::TempoMapData& map, TimeDisplayMode mode,
                                                  double pixelsPerBeat, double beatsPerBar, double leftBeat,
                                                  double widthPx, const std::vector<juce::Range<float>>& occupied,
                                                  float clockAmount) {
    std::vector<FineRulerLabel> labels;
    const float zoomAmount = fineLabelZoomAmount(pixelsPerBeat);
    if (!(zoomAmount > 0.0f) || !(widthPx > 0.0))
        return labels;
    const FineRulerView view{map, pixelsPerBeat, beatsPerBar, leftBeat};
    const double endBeat = leftBeat + widthPx / pixelsPerBeat;
    if (mode == TimeDisplayMode::Time)
        addClockLabels(labels, view, endBeat, occupied);
    else
        addMusicalLabels(labels, view, mode, endBeat, occupied, clockAmount);
    for (auto& label : labels)
        label.alpha *= zoomAmount;
    return labels;
}

juce::Rectangle<int> paintableRect(juce::Rectangle<int> rect, juce::Rectangle<int> paintArea) noexcept {
    const int left = std::max(rect.getX(), paintArea.getX() - kPaintOverhangPx);
    const int right = std::min(rect.getRight(), paintArea.getRight() + kPaintOverhangPx);
    return rect.withX(left).withWidth(std::max(0, right - left));
}

} // namespace synth::ui
