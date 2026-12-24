// CurveEditorShown.cpp -- one editor showing one curve of several in turn (the shapes of a morph map and their blend):
// how one takes the other's place. The line and the colour glide, the old points shrink out and the new ones grow in,
// all riding the drawn line, on the shared 160 ms morph; Reduce Motion cross-fades the two curves instead. The class is
// declared in CurveEditorComponent.h.
#include "CurveEditorComponent.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr double kSwitchMs = KeyedPointTween::kMs;
constexpr float kDotRadius = CurveEditorGeometry::kNodeRadiusPx;

double playheadX(const CurveModel& model, const CurvePlayhead& at) {
    if (at.segment < 0 || at.segment >= model.getNumSegments())
        return model.getMaxX();
    return model.getNode(at.segment).x + (double)at.progress * model.segmentDuration(at.segment);
}
} // namespace

void CurveEditorComponent::dropPointState() {
    if (gestureActive_) {
        endGesture(); // pair the gesture right here -- a mouseUp can no longer arrive
                      // meaningfully for the old points
        gestureActive_ = false;
    }
    dragKind_ = DragKind::None;
    dragIndex_ = -1;
    dragFrozenRange_.reset();
    boxSelect_.cancel();
    hoveredKind_ = CurveHitKind::None;
    hoveredIndex_ = -1;
    selection_ = {};
    topNode_ = -1; // the indices name other points now
    pendingToggleIndex_ = -1;
    pendingCollapseIndex_ = -1;
}

// The playhead is kept at its place in time: it is a segment and a progress of the model, and the new model's segments
// are others.
void CurveEditorComponent::show(Shown shown, ShowHow how) {
    const auto colourBefore = getDrawnCurveColour();
    const auto restingBefore = restingCurveColour();
    const auto markerX = playhead_.has_value() ? std::optional(playheadX(model_, *playhead_)) : std::nullopt;
    curveColour_ = std::move(shown.colour);
    readOnlyHint_ = std::move(shown.readOnlyHint);

    if (how == ShowHow::switchShape) {
        leavingColour_ = colourBefore;
        switchTo(std::move(shown.model)); // reads the old readOnly_: a read-only curve leaves no points
    } else if (how == ShowHow::follow) {
        model_ = std::move(shown.model);
    } else {
        setModel(std::move(shown.model), how == ShowHow::restore);
    }

    if (readOnly_ != shown.readOnly) {
        readOnly_ = shown.readOnly;
        if (readOnly_)
            dropPointState();
        else
            hintFade_->setShown(false);
        if (how == ShowHow::switchShape)
            readOnlyFade_.fadeTo(readOnly_ ? 1.0f : 0.0f, kSwitchMs, easeOutCubic);
        else
            readOnlyFade_.jumpTo(readOnly_ ? 1.0f : 0.0f);
        updateMouseCursor();
    }
    if (markerX.has_value())
        playhead_ = model_.playheadForX(*markerX);
    if (const auto now = restingCurveColour(); now != restingBefore)
        colourTween_->retarget(0, TweenColour::from(colourBefore), TweenColour::from(now));
    repaint();
    refreshAccessibilityValue();
}

void CurveEditorComponent::switchTo(CurveModel model) {
    draw_.cancel(); // a stroke in flight was drawn on the old curve
    keyHold_.end();
    auto before = drawnBeforeEdit();
    std::vector<LeavingDot> leaving;
    const auto drawn = getDrawnDotsForTest(); // none on a read-only curve
    for (int i = 0; i < (int)drawn.size(); ++i)
        leaving.push_back({drawn[(size_t)i].pos, dotMorphScale(i)});
    dropPointState();
    model_ = std::move(model);
    leavingDots_ = std::move(leaving);
    glideLineFrom(std::move(before), {false, -1, true});
}

// ---------------------------------------------------------------------------------------------------------------
// Colour
// ---------------------------------------------------------------------------------------------------------------

juce::Colour CurveEditorComponent::restingCurveColour() const {
    return curveColour_ ? curveColour_() : resolveThemeColours().accent;
}

juce::Colour CurveEditorComponent::getDrawnCurveColour() const {
    return colourTween_->drawnAt(0, TweenColour::from(restingCurveColour())).toColour();
}

// ---------------------------------------------------------------------------------------------------------------
// Points on a gliding line
// ---------------------------------------------------------------------------------------------------------------

// How far the drawn line is from the new curve's own at `x`: 0 once the glide has landed.
float CurveEditorComponent::rideOffsetAt(const CurveEditorGeometry& geometry, float x) const {
    if (!editMorph_.switched || morphWeight() <= 0.0f)
        return 0.0f;
    return line_morph::lineYAt(drawnCurvePoints(geometry), x) - line_morph::lineYAt(modelCurvePoints(geometry), x);
}

std::vector<juce::Point<float>> CurveEditorComponent::dotRideOffsets(const CurveEditorGeometry& geometry) const {
    std::vector<juce::Point<float>> offsets;
    if (!editMorph_.switched || morphWeight() <= 0.0f)
        return offsets;
    const auto drawn = drawnCurvePoints(geometry);
    const auto own = modelCurvePoints(geometry);
    for (int i = 0; i < model_.getNumNodes(); ++i) {
        const float x = geometry.nodePosition(i).x;
        offsets.push_back({0.0f, line_morph::lineYAt(drawn, x) - line_morph::lineYAt(own, x)});
    }
    return offsets;
}

// Under Reduce Motion the line lands at once, so what left is drawn where it was, fading out as the new fades in.
void CurveEditorComponent::paintLeavingDots(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                            const ThemeColours& colours) const {
    if (!editMorph_.switched || leavingDots_.empty())
        return;
    const float weight = morphWeight();
    const float alpha = morphTween_.isFading() ? 1.0f - morphTween_.alphaFor(0) : weight;
    if (alpha <= 0.0f)
        return;
    const auto drawn = weight > 0.0f ? drawnCurvePoints(geometry) : std::vector<juce::Point<float>>();
    for (const auto& dot : leavingDots_) {
        float y = dot.at.y;
        if (!drawn.empty())
            y += line_morph::lineYAt(drawn, dot.at.x) - line_morph::lineYAt(morphFrom_, dot.at.x);
        const float radius = kDotRadius * dot.scale * (weight > 0.0f ? weight : 1.0f);
        const juce::Rectangle<float> box(dot.at.x - radius, y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour(colours.background.withMultipliedAlpha(alpha));
        g.fillEllipse(box);
        g.setColour(leavingColour_.withMultipliedAlpha(alpha));
        g.drawEllipse(box, 2.0f);
    }
}

void CurveEditorComponent::paintLeavingLine(juce::Graphics& g) const {
    if (!editMorph_.switched || !morphTween_.isFading() || morphFrom_.empty())
        return;
    juce::Path line;
    line.startNewSubPath(morphFrom_.front());
    for (size_t i = 1; i < morphFrom_.size(); ++i)
        line.lineTo(morphFrom_[i]);
    g.setColour(leavingColour_.withMultipliedAlpha(1.0f - morphTween_.alphaFor(0)));
    g.strokePath(line, juce::PathStrokeType(2.0f));
}

void CurveEditorComponent::stepShownGlideForTest(double ms) {
    morphTween_.stepForTest(ms);
    handleTween_.stepForTest(ms);
    colourTween_->stepForTest(ms);
    readOnlyFade_.stepForTest(ms);
    referenceFade_.stepForTest(ms);
}

void CurveEditorComponent::forceShownGlideForTest(bool force) {
    morphTween_.forceAnimateForTest(force);
    handleTween_.forceAnimateForTest(force);
    colourTween_->forceAnimateForTest(force);
}

} // namespace synth::ui
