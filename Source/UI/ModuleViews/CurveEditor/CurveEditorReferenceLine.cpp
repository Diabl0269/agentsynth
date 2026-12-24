// CurveEditorReferenceLine.cpp -- the dashed line behind the edited curve (the blend that plays while one shape is
// edited), and the playhead's dot, which rides that line while it is there. The class is declared in
// CurveEditorComponent.h.
#include "CurveEditorComponent.h"

namespace synth::ui {

namespace {
constexpr double kFadeMs = 160.0;
constexpr int kStepsPerSegment = 24;
constexpr float kLineWidth = 1.5f;
constexpr float kLineAlpha = 0.7f;

bool sameCurve(const CurveModel& a, const CurveModel& b) {
    if (a.getNumNodes() != b.getNumNodes())
        return false;
    for (int i = 0; i < a.getNumNodes(); ++i)
        if (a.getNode(i).x != b.getNode(i).x || a.getNode(i).y != b.getNode(i).y)
            return false;
    for (int seg = 0; seg < a.getNumSegments(); ++seg)
        if (a.getBend(seg) != b.getBend(seg))
            return false;
    return true;
}
} // namespace

// The line that goes keeps its curve while it fades.
void CurveEditorComponent::setReferenceLine(std::optional<CurveModel> line) {
    const bool shown = line.has_value();
    if (shown && !(reference_.has_value() && sameCurve(*reference_, *line))) {
        reference_ = std::move(line);
        repaint();
    }
    if (shown == referenceShown_)
        return;
    referenceShown_ = shown;
    referenceFade_.fadeTo(shown ? 1.0f : 0.0f, kFadeMs, easeOutCubic);
}

void CurveEditorComponent::paintReferenceLine(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                              const ThemeColours& colours) const {
    const float alpha = referenceFade_.alpha();
    if (alpha <= 0.0f || !reference_.has_value() || reference_->getNumSegments() == 0)
        return;
    juce::Path line;
    for (int seg = 0; seg < reference_->getNumSegments(); ++seg)
        for (int step = 0; step <= kStepsPerSegment; ++step) {
            const float progress = (float)step / (float)kStepsPerSegment;
            const juce::Point<float> at(
                geometry.xForTime(reference_->getNode(seg).x + (double)progress * reference_->segmentDuration(seg)),
                geometry.yForLevel(reference_->valueAt(seg, progress)));
            if (line.isEmpty())
                line.startNewSubPath(at);
            else
                line.lineTo(at);
        }
    const float dashes[] = {5.0f, 4.0f};
    juce::Path dashed;
    juce::PathStrokeType(kLineWidth).createDashedStroke(dashed, line, dashes, 2);
    g.setColour(colours.markerDot.withMultipliedAlpha(kLineAlpha * alpha));
    g.fillPath(dashed);
}

// On the drawn curve while it glides, and eased onto the dashed line as that fades in: the dot always marks what plays.
juce::Point<float> CurveEditorComponent::markerDotAt(const CurveEditorGeometry& geometry) const {
    auto at = geometry.playheadPosition(*playhead_);
    at.y += rideOffsetAt(geometry, at.x);
    const float onReference = referenceFade_.alpha();
    if (onReference > 0.0f && reference_.has_value() && reference_->getNumSegments() > 0 &&
        playhead_->segment < model_.getNumSegments()) {
        const double x = model_.getNode(playhead_->segment).x +
                         (double)playhead_->progress * model_.segmentDuration(playhead_->segment);
        const auto on = reference_->playheadForX(x);
        at.y += (geometry.yForLevel(reference_->valueAt(on.segment, on.progress)) - at.y) * onReference;
    }
    return at;
}

std::optional<juce::Point<float>> CurveEditorComponent::getMarkerDotPosition() const {
    return playhead_.has_value() ? std::optional(markerDotAt(currentGeometry())) : std::nullopt;
}

} // namespace synth::ui
