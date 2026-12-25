#include "TimelineZoomDepth.h"

#include "TimelineViewState.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Room for "12.4 +250 ms" at the ruler's small label size.
constexpr double kMinFineTickSpacingPx = 80.0;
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

juce::String fineTickLabel(const FineTick& tick, const FineTickPlan& plan, double beatsPerBar,
                           const synth::TempoMapData* meter) {
    const int perBar = std::max(1, (int)std::llround(beatsPerBar));
    auto bar = tick.wholeBeat / perBar;
    auto beatInBar = tick.wholeBeat % perBar;
    if (meter != nullptr && meter->hasMeterChanges()) {
        bar = meter->barAtBeat((double)tick.wholeBeat);
        beatInBar = tick.wholeBeat - (std::int64_t)std::floor(meter->beatOfBar(bar) + 1.0e-9);
    }
    const double amount = tick.step * plan.stepAmount;
    const bool whole = std::abs(amount - std::round(amount)) < 1e-6;
    return juce::String(bar + 1) + "." + juce::String((int)beatInBar + 1) + " +" +
           (whole ? juce::String((std::int64_t)std::llround(amount)) : juce::String(amount, 1)) +
           (plan.inSamples ? " smp" : " ms");
}

juce::Rectangle<int> paintableRect(juce::Rectangle<int> rect, juce::Rectangle<int> paintArea) noexcept {
    const int left = std::max(rect.getX(), paintArea.getX() - kPaintOverhangPx);
    const int right = std::min(rect.getRight(), paintArea.getRight() + kPaintOverhangPx);
    return rect.withX(left).withWidth(std::max(0, right - left));
}

} // namespace synth::ui
