// Concern: what the ruler reads in, bars, clock time or both, at every zoom (docs/timeline/ruler.md).
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineClockLabels.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include "UI/Timeline/TransportReadout.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kUnitFadeMs = 160.0;
constexpr double kMinLabelSpacingPx = 40.0; // never draw two bar labels closer than this
constexpr float kClockGapPx = 6.0f;         // from a bar's number to the time beside it
constexpr float kClockCharWidth = 5.6f;     // of the time beside a number
constexpr int kBarNumberWidth = 40;
constexpr float kClockFontHeight = 9.0f;
constexpr float kClockAlpha = 0.65f;
constexpr float kFineTickAlpha = 0.4f;
constexpr int kTextSlack = 8; // the estimated widths may be a little short of the drawn text

TimelineRulerComponent::UnitMix mixFor(TimeDisplayMode mode) {
    return {mode == TimeDisplayMode::Time ? 0.0f : 1.0f, mode == TimeDisplayMode::Both ? 1.0f : 0.0f};
}
} // namespace

// Each unit's own amount fades from wherever it is, so what two modes share never dims and a second change on the way
// turns round without a jump.
void TimelineRulerComponent::setTimeDisplayMode(TimeDisplayMode mode) {
    if (mode == displayMode_)
        return;
    displayMode_ = mode;
    const auto from = unitMix_;
    const auto to = mixFor(mode);
    const auto show = [this](UnitMix mix) {
        unitMix_ = mix;
        repaint();
        if (onFineTicksChanged)
            onFineTicksChanged();
    };
    unitAnim_.stop();
    if (!FadeVisibility::canAnimateIn(this)) {
        show(to);
        return;
    }
    unitAnim_.start(
        unitUpdater_, motionMs(kUnitFadeMs, FadeVisibility::kReducedMs), easeOutCubic,
        [show, from, to](float t) {
            show({from.musical + (to.musical - from.musical) * t, from.beside + (to.beside - from.beside) * t});
        },
        [show, to] { show(to); });
}

// A tempo edit, its undo or a ramp moves no bar line, so nothing else repaints the times and their ticks.
void TimelineRulerComponent::refreshClockLabels() {
    if (!timeDisplayShowsClock(displayMode_) || transport_ == nullptr)
        return;
    const auto doc = transport_->getDocumentState();
    if (clockDoc_.has_value() && clockDoc_->bpm == doc.bpm && clockDoc_->changes == doc.changes)
        return;
    clockDoc_ = doc;
    repaint();
    if (onFineTicksChanged)
        onFineTicksChanged();
}

// Powers of two until labelled bars are at least the minimum spacing apart, so labels never overlap at any zoom. A time
// beside the number needs its own width on top, with milliseconds once those bars are under a second apart.
TimelineRulerComponent::LabelStride TimelineRulerComponent::labelStrideFor(double beatsPerBar) const {
    const double barWidthPx = beatsPerBar * mapPixelsPerBeat();
    LabelStride stride;
    if (!(barWidthPx > 0.0))
        return stride;
    while (barWidthPx * (double)stride.plain < kMinLabelSpacingPx)
        stride.plain *= 2;
    stride.withClock = stride.plain;
    if (transport_ == nullptr)
        return stride;
    const auto& map = transport_->getTempoMap();
    double fastest = 1.0;
    for (int i = 0; i < map.segmentCount(); ++i)
        fastest = std::max({fastest, map.segment(i).bpm, map.segment(i).endBpm});
    const auto needed = [&] {
        const int decimals = clockDecimalsFor(beatsPerBar * (double)stride.withClock * 60.0 / fastest);
        return kMinLabelSpacingPx + (double)((float)formatClock(0.0, decimals).length() * kClockCharWidth) + 12.0;
    };
    while (barWidthPx * (double)stride.withClock < needed())
        stride.withClock *= 2;
    return stride;
}

// The time comes from the tempo map, so a tempo change or ramp moves every later bar's time with it.
void TimelineRulerComponent::paintBarLabel(juce::Graphics& g, juce::int64 bar, double barBeat, int x,
                                           int labelRowHeight, LabelStride stride, juce::Colour numberColour,
                                           const std::function<bool(int x, int width)>& covered) const {
    const bool plain = (bar % stride.plain) == 0;
    const bool kept = (bar % stride.withClock) == 0;
    const float alpha = unitMix_.musical * (kept ? 1.0f : 1.0f - unitMix_.beside);
    if (!plain || alpha <= 0.0f)
        return;
    g.setColour(numberColour.withMultipliedAlpha(alpha));
    g.drawText(juce::String(bar + 1), x, 0, kBarNumberWidth, labelRowHeight, juce::Justification::centredLeft, false);
    const float clockAmount = unitMix_.musical * unitMix_.beside;
    if (!kept || clockAmount <= 0.0f || transport_ == nullptr)
        return;
    const auto& map = transport_->getTempoMap();
    const int decimals = fineLabelZoomAmount(mapPixelsPerBeat()) > 0.0f
                             ? 3
                             : barClockDecimals(map, currentBeatsPerBar(), bar, stride.withClock);
    const auto text = formatClock(map.secondsFromBeat(std::max(0.0, barBeat)), decimals);
    const int clockX = x + (int)std::llround((float)juce::String(bar + 1).length() * kRulerBarCharWidth + kClockGapPx);
    const int width = (int)std::ceil((float)text.length() * kClockCharWidth);
    // The time gives way (the number stays) to a tempo flag or the next beat's number.
    if (covered(clockX, width))
        return;
    const juce::Font numberFont = g.getCurrentFont();
    g.setFont(juce::Font(juce::FontOptions(kClockFontHeight)));
    g.setColour(numberColour.withAlpha(kClockAlpha * clockAmount));
    g.drawText(text, clockX, 0, width + kTextSlack, labelRowHeight, juce::Justification::centredLeft, false);
    g.setFont(numberFont);
}

std::vector<juce::Range<float>> TimelineRulerComponent::tempoChipSpans() const {
    std::vector<juce::Range<float>> spans;
    for (const auto& chip : drawnTempoChips())
        spans.push_back(chip.bounds.getHorizontalRange());
    return spans;
}

// Past the default zoom ceiling no beat line may be on screen at all, so the bar.beat the ticks count from is pinned at
// the left edge (layoutFineRulerLabels). Bars and Both share this one layout, the time beside it coming and going.
std::vector<FineRulerLabel> TimelineRulerComponent::musicalFineLabels(double beatsPerBar) const {
    if (transport_ == nullptr || unitMix_.musical <= 0.0f)
        return {};
    return layoutFineRulerLabels(transport_->getTempoMap(), TimeDisplayMode::Both, mapPixelsPerBeat(), beatsPerBar,
                                 mapXToBeat(0.0), (double)getWidth(), tempoChipSpans(), unitMix_.beside);
}

void TimelineRulerComponent::paintFineTicks(juce::Graphics& g, double beatsPerBar) const {
    if (transport_ == nullptr)
        return;
    const auto border = synth::theme::themeOf(*this).colors.border;
    const auto paintTicks = [&](TimeDisplayMode mode, float amount) {
        if (amount <= 0.0f)
            return;
        g.setColour(border.withAlpha(kFineTickAlpha * amount));
        forEachFineTick(transport_->getTempoMap(), mode, mapPixelsPerBeat(), beatsPerBar, mapFirstVisibleBeat(),
                        mapXToBeat((double)getWidth()), [&](const FineTick& tick, const FineTickPlan&) {
                            if (!tick.onLine)
                                g.drawVerticalLine((int)TimelineViewState::pixelOf(mapBeatToX(tick.beat)),
                                                   (float)getHeight() * 0.5f, (float)getHeight());
                        });
    };
    paintTicks(TimeDisplayMode::Bars, unitMix_.musical);
    paintTicks(TimeDisplayMode::Time, unitMix_.time());
}

void TimelineRulerComponent::paintFineLabels(juce::Graphics& g, const std::vector<FineRulerLabel>& labels, float amount,
                                             int labelRowHeight, const juce::Font& font,
                                             juce::Colour labelColour) const {
    const auto headerColour = synth::theme::themeOf(*this).colors.textMuted;
    g.setFont(font);
    for (const auto& label : labels) {
        const juce::Rectangle<float> row(label.x, 0.0f, label.width + (float)kTextSlack, (float)labelRowHeight);
        const auto colour = label.header && !label.clock ? headerColour : labelColour;
        g.setColour(colour.withMultipliedAlpha(label.alpha * amount));
        g.drawText(label.text, row, juce::Justification::centredLeft, false);
    }
}

// Clock times in place of the bar numbers. Past the default zoom ceiling the times move from the bar and beat lines to
// round milliseconds, one fading into the other over the first stretch of zoom.
void TimelineRulerComponent::paintClockLabels(juce::Graphics& g, double beatsPerBar, int labelRowHeight,
                                              const juce::Font& barFont, const juce::Font& beatFont,
                                              juce::Colour labelColour) const {
    if (transport_ == nullptr || unitMix_.time() <= 0.0f)
        return;
    const auto& map = transport_->getTempoMap();
    const auto flags = tempoChipSpans();
    const float onLines = unitMix_.time() * (1.0f - fineLabelZoomAmount(mapPixelsPerBeat()));
    if (onLines > 0.0f) {
        const auto barColour = synth::theme::themeOf(*this).colors.textMuted;
        for (const auto& label :
             layoutClockLabels(map, mapPixelsPerBeat(), beatsPerBar, mapXToBeat(0.0), (double)getWidth(), flags)) {
            g.setFont(label.bar ? barFont : beatFont);
            g.setColour((label.bar ? barColour : labelColour).withMultipliedAlpha(onLines));
            g.drawText(label.text,
                       juce::Rectangle<float>(label.x, 0.0f, label.width + (float)kTextSlack, (float)labelRowHeight),
                       juce::Justification::centredLeft, false);
        }
    }
    paintFineLabels(g,
                    layoutFineRulerLabels(map, TimeDisplayMode::Time, mapPixelsPerBeat(), beatsPerBar, mapXToBeat(0.0),
                                          (double)getWidth(), flags),
                    unitMix_.time(), labelRowHeight, beatFont, labelColour);
}

} // namespace synth::ui
