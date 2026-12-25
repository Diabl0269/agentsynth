#include "TimelineZoomDepth.h"

#include "TimelineViewState.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Wide enough apart for an offset label each, with air between them.
constexpr double kMinFineTickSpacingPx = 80.0;
// The ruler's small label size, estimated from the character count so layout is the same with every font.
constexpr float kCharWidth = 5.4f;
constexpr float kLabelPadPx = 3.0f;  // from a line, or the left edge, to its text
constexpr float kLabelGapPx = 4.0f;  // least air between two labels
constexpr float kFadePx = 16.0f;     // an offset label fades over this as it nears the pinned position
constexpr float kLineRoomPx = 30.0f; // after a line, past its own "2.3"
// Labels fade in over this many pixels per beat past the default ceiling, so zooming out does not pop them.
constexpr double kZoomFadePx = 64.0;
// The ceiling is measured over this many beats, so the sample rounding at each end does not show in it.
constexpr int kBeatsMeasured = 64;
constexpr double kMsSteps[] = {500.0, 200.0, 100.0, 50.0, 20.0, 10.0, 5.0, 2.0, 1.0, 0.5, 0.2};
constexpr int kSampleSteps[] = {10, 5, 2, 1};
} // namespace

double timelineMaxPixelsPerBeat(const synth::TempoMap& tempo, double atBeat) noexcept {
    const double from = std::max(0.0, std::floor(atBeat));
    const auto samples = tempo.sampleFromBeat(from + kBeatsMeasured) - tempo.sampleFromBeat(from);
    const double samplesPerBeat = (double)samples / kBeatsMeasured;
    return std::max(TimelineViewState::kMaxPixelsPerBeat, samplesPerBeat * kTimelineMaxPixelsPerSample);
}

FineTickPlan fineTickPlanFor(double pixelsPerBeat, double bpm, double sampleRate) noexcept {
    FineTickPlan plan;
    if (!(pixelsPerBeat > TimelineViewState::kMaxPixelsPerBeat) || !(bpm > 0.0) || !(sampleRate > 0.0))
        return plan;
    const double msPerBeat = 60000.0 / bpm;
    const double samplesPerBeat = sampleRate * 60.0 / bpm;
    const auto fits = [&](double stepBeats) { return stepBeats * pixelsPerBeat >= kMinFineTickSpacingPx; };
    // Coarsest to finest; the finest step still far enough apart wins.
    for (const double ms : kMsSteps)
        if (fits(ms / msPerBeat))
            plan = {ms / msPerBeat, ms, false};
    for (const int samples : kSampleSteps)
        if (fits(samples / samplesPerBeat) && samples / samplesPerBeat < plan.stepBeats)
            plan = {samples / samplesPerBeat, (double)samples, true};
    return plan;
}

std::vector<FineTick> fineTicksIn(const FineTickPlan& plan, double startBeat, double endBeat) {
    std::vector<FineTick> ticks;
    if (!(plan.stepBeats > 0.0) || !(endBeat > startBeat))
        return ticks;
    const auto first = (std::int64_t)std::floor(std::max(0.0, startBeat));
    const auto last = (std::int64_t)std::floor(endBeat);
    for (auto beat = first; beat <= last; ++beat) {
        const int from = std::max(1, (int)std::ceil((startBeat - (double)beat) / plan.stepBeats));
        for (int step = from;; ++step) {
            const double offset = step * plan.stepBeats;
            if (offset >= 1.0 - 1e-9 || (double)beat + offset > endBeat)
                break;
            ticks.push_back({(double)beat + offset, beat, step});
        }
    }
    return ticks;
}

namespace {

// A bar or beat line as the ruler draws it: beats count from the bar's own start, which is not a whole beat after a
// bar of 7/8.
struct RulerLine {
    double beat = 0.0;
    double next = 1.0; // the line after it
    std::int64_t bar = 0;
    int beatInBar = 0;

    juce::String name() const { return juce::String(bar + 1) + "." + juce::String(beatInBar + 1); }
};

RulerLine lineAtOrBefore(double beat, double beatsPerBar, const synth::TempoMapData* meter) {
    RulerLine line;
    double barStart = 0.0, barLength = std::max(1.0e-3, beatsPerBar);
    if (meter != nullptr && meter->hasMeterChanges()) {
        line.bar = meter->barAtBeat(beat + 1.0e-9);
        barStart = meter->beatOfBar(line.bar);
        barLength = meter->beatOfBar(line.bar + 1) - barStart;
    } else {
        line.bar = (std::int64_t)std::floor((beat + 1.0e-9) / barLength);
        barStart = (double)line.bar * barLength;
    }
    line.beatInBar = (int)std::floor(beat - barStart + 1.0e-9);
    line.beat = barStart + line.beatInBar;
    line.next = std::min(line.beat + 1.0, barStart + barLength);
    return line;
}

const char* unitOf(const FineTickPlan& plan) { return plan.inSamples ? "smp" : "ms"; }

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
    double pixelsPerBeat, sampleRate, beatsPerBar, leftBeat, widthPx;

    float xOf(double beat) const { return (float)((beat - leftBeat) * pixelsPerBeat); }
    FineTickPlan planAt(double beat) const {
        return fineTickPlanFor(pixelsPerBeat, map.segmentAtBeat(std::max(0.0, beat)).bpm, sampleRate);
    }
};

struct Header {
    FineRulerLabel label;
    bool inSamples = false;
};

// The full position, pinned at the left edge until the next line pushes it out, as a sticky list heading is. While it
// is being pushed, the incoming line carries the full position, so the unit is never off screen.
std::vector<Header> fineRulerHeaders(const FineRulerView& view, const std::vector<juce::Range<float>>& occupied) {
    std::vector<Header> headers;
    const auto line = lineAtOrBefore(std::max(0.0, view.leftBeat), view.beatsPerBar, &view.map);
    const auto make = [&](const RulerLine& at, double planBeat) {
        const auto plan = view.planAt(planBeat);
        const auto text = at.name() + juce::String::fromUTF8(" \xc2\xb7 ") + unitOf(plan);
        return Header{{text, 0.0f, labelWidth(text), 1.0f, true}, plan.inSamples};
    };
    auto pinned = make(line, std::max(line.beat, view.leftBeat));
    const float rest = std::max(kLabelPadPx, view.xOf(line.beat) + kLabelPadPx);
    const float wanted = clearOf(occupied, rest, pinned.label.width);
    pinned.label.x = std::min(wanted, view.xOf(line.next) - pinned.label.width - kLabelGapPx);
    const bool pushed = pinned.label.x < wanted;
    if (pinned.label.x + pinned.label.width > 0.0f && !hits(occupied, pinned.label.x, pinned.label.width))
        headers.push_back(pinned);
    if (pushed) {
        const auto next = lineAtOrBefore(line.next, view.beatsPerBar, &view.map);
        auto incoming = make(next, next.beat);
        incoming.label.x = clearOf(occupied, view.xOf(next.beat) + kLabelPadPx, incoming.label.width);
        headers.push_back(incoming);
    }
    return headers;
}

// How much of an offset label shows beside the headers: nothing where they would touch.
float alphaBesideHeaders(const std::vector<Header>& headers, float x, float width) {
    float alpha = 1.0f;
    for (const auto& header : headers) {
        if (x + width + kLabelGapPx <= header.label.x)
            continue;
        const float clear = x - (header.label.x + header.label.width + kLabelGapPx);
        alpha = std::min(alpha, juce::jlimit(0.0f, 1.0f, clear / kFadePx));
    }
    return alpha;
}

} // namespace

juce::String fineTickLabel(const FineTick& tick, const FineTickPlan& plan, double beatsPerBar,
                           const synth::TempoMapData* meter, bool withUnit) {
    const auto line = lineAtOrBefore(tick.beat, beatsPerBar, meter);
    const double amount = (tick.beat - line.beat) / plan.stepBeats * plan.stepAmount;
    const bool whole = std::abs(amount - std::round(amount)) < 1e-6;
    return "+" + (whole ? juce::String((std::int64_t)std::llround(amount)) : juce::String(amount, 1)) +
           (withUnit ? juce::String(" ") + unitOf(plan) : juce::String());
}

std::vector<FineRulerLabel> layoutFineRulerLabels(const synth::TempoMapData& map, double pixelsPerBeat,
                                                  double sampleRate, double beatsPerBar, double leftBeat,
                                                  double widthPx, const std::vector<juce::Range<float>>& occupied) {
    std::vector<FineRulerLabel> labels;
    const FineRulerView view{map, pixelsPerBeat, sampleRate, beatsPerBar, leftBeat, widthPx};
    if (!(view.planAt(leftBeat).stepBeats > 0.0) || !(widthPx > 0.0))
        return labels;
    const float zoomAlpha =
        (float)juce::jlimit(0.0, 1.0, (pixelsPerBeat - TimelineViewState::kMaxPixelsPerBeat) / kZoomFadePx);
    const auto headers = fineRulerHeaders(view, occupied);
    for (const auto& header : headers) {
        labels.push_back(header.label);
        labels.back().alpha = zoomAlpha;
    }
    float previousRight = -1.0e9f;
    const auto add = [&](const FineTick& tick, const FineTickPlan& plan) {
        const auto line = lineAtOrBefore(tick.beat, beatsPerBar, &map);
        const float x = view.xOf(tick.beat) + kLabelPadPx;
        bool unitShown = !headers.empty() && headers.front().inSamples == plan.inSamples;
        for (const auto& header : headers)
            if (header.label.x < x)
                unitShown = header.inSamples == plan.inSamples;
        const auto text = fineTickLabel(tick, plan, beatsPerBar, &map, !unitShown);
        const float width = labelWidth(text);
        // Never over the line before it and its number, the line after it, a flag or the label to its left.
        if (x - kLabelPadPx - view.xOf(line.beat) < kLineRoomPx || x + width > view.xOf(line.next) ||
            x < previousRight + kLabelGapPx || hits(occupied, x, width))
            return;
        previousRight = x + width;
        const float alpha = zoomAlpha * alphaBesideHeaders(headers, x, width);
        if (alpha > 0.0f)
            labels.push_back({text, x, width, alpha, false});
    };
    forEachFineTick(map, pixelsPerBeat, sampleRate, std::max(0.0, leftBeat), leftBeat + widthPx / pixelsPerBeat, add);
    return labels;
}

juce::Rectangle<int> paintableRect(juce::Rectangle<int> rect, juce::Rectangle<int> paintArea) noexcept {
    const int left = std::max(rect.getX(), paintArea.getX() - kPaintOverhangPx);
    const int right = std::min(rect.getRight(), paintArea.getRight() + kPaintOverhangPx);
    return rect.withX(left).withWidth(std::max(0, right - left));
}

} // namespace synth::ui
