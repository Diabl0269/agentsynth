// Concern: the ruler's bar numbers and the optional clock time beside each (docs/timeline/transport.md).
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TransportReadout.h"

namespace synth::ui {

namespace {
constexpr double kClockFadeMs = 160.0;
constexpr double kMinLabelSpacingPx = 40.0; // never draw two bar labels closer than this
constexpr double kClockLabelRoomPx = 40.0;  // the extra room a bar's clock time takes beside its number
constexpr double kNumberWidthPerDigitPx = 6.5;
constexpr int kBarNumberWidth = 40;
constexpr int kClockWidth = 36;
constexpr int kClockTextWidth = 28; // what "00:00" covers
constexpr float kClockFontHeight = 9.0f;
constexpr float kClockAlpha = 0.65f;
} // namespace

// The times fade in and out; the numbers thinned out to make room for them fade the opposite way.
void TimelineRulerComponent::setShowClockLabels(bool show) {
    if (show == showClockLabels_)
        return;
    showClockLabels_ = show;
    const float from = clockAmount_;
    const float to = show ? 1.0f : 0.0f;
    clockAnim_.stop();
    if (!FadeVisibility::canAnimateIn(this)) {
        clockAmount_ = to;
        repaint();
        return;
    }
    clockAnim_.start(
        clockUpdater_, motionMs(kClockFadeMs, FadeVisibility::kReducedMs), easeOutCubic,
        [this, from, to](float t) {
            clockAmount_ = from + (to - from) * t;
            repaint();
        },
        [this, to] {
            clockAmount_ = to;
            repaint();
        });
}

// A tempo edit, its undo or a ramp moves no bar line, so nothing else repaints the times.
void TimelineRulerComponent::refreshClockLabels() {
    if (!showClockLabels_ || transport_ == nullptr)
        return;
    const auto doc = transport_->getDocumentState();
    if (clockDoc_.has_value() && clockDoc_->bpm == doc.bpm && clockDoc_->changes == doc.changes)
        return;
    clockDoc_ = doc;
    repaint();
}

// Powers of two until labelled bars are at least the minimum spacing apart, so labels never overlap at any zoom.
TimelineRulerComponent::LabelStride TimelineRulerComponent::labelStrideFor(double barWidthPx) const noexcept {
    const auto strideFor = [barWidthPx](double minSpacingPx) {
        juce::int64 stride = 1;
        while (barWidthPx > 0.0 && barWidthPx * (double)stride < minSpacingPx)
            stride *= 2;
        return stride;
    };
    return {strideFor(kMinLabelSpacingPx), strideFor(kMinLabelSpacingPx + kClockLabelRoomPx)};
}

// The time comes from the tempo map, so a tempo change or ramp moves every later bar's time with it.
void TimelineRulerComponent::paintBarLabel(juce::Graphics& g, juce::int64 bar, double barBeat, int x,
                                           int labelRowHeight, LabelStride stride, juce::Colour numberColour,
                                           const std::function<bool(int x, int width)>& covered) const {
    const bool plain = (bar % stride.plain) == 0;
    const bool kept = (bar % stride.withClock) == 0;
    const float alpha = kept ? 1.0f : 1.0f - clockAmount_;
    if (!plain || alpha <= 0.0f)
        return;
    g.setColour(numberColour.withMultipliedAlpha(alpha));
    g.drawText(juce::String(bar + 1), x, 0, kBarNumberWidth, labelRowHeight, juce::Justification::centredLeft, false);
    if (!kept || clockAmount_ <= 0.0f || transport_ == nullptr)
        return;
    const double seconds = transport_->getTempoMap().secondsFromBeat(std::max(0.0, barBeat));
    const int numberWidth = (int)std::llround((double)juce::String(bar + 1).length() * kNumberWidthPerDigitPx);
    // The time gives way (the number stays) to a tempo flag or the next beat's number.
    if (covered(x + numberWidth + 5, kClockTextWidth))
        return;
    const juce::Font numberFont = g.getCurrentFont();
    g.setFont(juce::Font(juce::FontOptions(kClockFontHeight)));
    g.setColour(numberColour.withAlpha(kClockAlpha * clockAmount_));
    g.drawText(formatClock(seconds, false), x + numberWidth + 5, 0, kClockWidth, labelRowHeight,
               juce::Justification::centredLeft, false);
    g.setFont(numberFont);
}

} // namespace synth::ui
