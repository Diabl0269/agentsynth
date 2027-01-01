// CurveEditorShown.cpp -- one editor showing one curve of several in turn (the shapes of a morph map and their blend):
// how one takes the other's place. The line and the colour glide, the old points shrink out and the new ones grow in,
// all riding the drawn line, on the shared 160 ms morph; Reduce Motion cross-fades the two curves instead. Also a
// shown curve that cannot be edited, and the dashed line of what plays behind an edited one. The class is declared in
// CurveEditorComponent.h.
#include "CurveEditorComponent.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/ColourPick.h"
#include "UI/Layout/KeyGlide/KeyedColourTween.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr double kSwitchMs = KeyedPointTween::kMs;

double playheadX(const CurveModel& model, const CurvePlayhead& at) {
    if (at.segment < 0 || at.segment >= model.getNumSegments())
        return model.getMaxX();
    return model.getNode(at.segment).x + (double)at.progress * model.segmentDuration(at.segment);
}

constexpr int kHintHoldMs = 2600;
constexpr float kHintLineHeight = 17.0f;

constexpr float kReferenceWidth = 1.5f;
constexpr float kReferenceAlpha = 0.7f;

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

void CurveEditorComponent::dropPointState() {
    if (gestureActive_) {
        endGesture(); // pair the gesture right here -- a mouseUp can no longer arrive
                      // meaningfully for the old points
        gestureActive_ = false;
    }
    if (positionField_ != nullptr && positionField_->isOpen())
        positionField_->close(false); // it was typed for a point that is gone
    dragKind_ = DragKind::None;
    dragIndex_ = -1;
    dragFrozenRange_.reset();
    if (zoom_ != nullptr)
        zoom_->endDrag();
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
    const bool dragged = ColourPick::draggedSince(colourDragSeen_); // taken on every show, changed colour or not
    if (const auto now = restingCurveColour(); now != restingBefore) {
        if (dragged)
            colourTween_->erase(0); // a colour dragged in the picker is followed, not trailed
        else
            colourTween_->retarget(0, TweenColour::from(colourBefore), TweenColour::from(now));
    }
    repaint();
    refreshAccessibilityValue();
}

void CurveEditorComponent::switchTo(CurveModel model) {
    draw_.cancel(); // a stroke in flight was drawn on the old curve
    keyHold_.end();
    auto before = drawnBeforeEdit();
    std::vector<LeavingDot> leaving;
    const auto drawn = getDrawnDotsForTest(); // none on a read-only curve
    const auto sizes = drawnDotSizes(currentGeometry());
    for (int i = 0; i < (int)drawn.size(); ++i)
        leaving.push_back({drawn[(size_t)i].pos, sizes[(size_t)i].radius, !model_.getNode(i).smooth});
    dropPointState();
    model_ = std::move(model);
    leavingDots_ = std::move(leaving);
    glideLineFrom(std::move(before), {false, -1, true});
    fitView();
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
        const float radius = dot.radius * (weight > 0.0f ? weight : 1.0f);
        if (corners_) {
            const juce::Point<float> at(dot.at.x, y);
            g.setColour(colours.background.withMultipliedAlpha(alpha));
            paintPoint(g, at, radius, dot.square, true);
            g.setColour(leavingColour_.withMultipliedAlpha(alpha));
            paintPoint(g, at, radius, dot.square, false);
            continue;
        }
        const juce::Rectangle<float> box(dot.at.x - radius, y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour(colours.background.withMultipliedAlpha(alpha));
        g.fillEllipse(box);
        g.setColour(leavingColour_.withMultipliedAlpha(alpha));
        g.drawEllipse(box, point_crowding::outlineFor(2.0f, radius, CurveEditorGeometry::kNodeRadiusPx));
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
    g.strokePath(line, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved)); // as paintCurve strokes it
}

void CurveEditorComponent::stepShownGlideForTest(double ms) {
    morphTween_.stepForTest(ms);
    pointTween_.stepForTest(ms);
    bendTween_.stepForTest(ms);
    handleTween_.stepForTest(ms);
    colourTween_->stepForTest(ms);
    readOnlyFade_.stepForTest(ms);
    referenceFade_.stepForTest(ms);
}

void CurveEditorComponent::forceShownGlideForTest(bool force) {
    morphTween_.forceAnimateForTest(force);
    pointTween_.forceAnimateForTest(force);
    bendTween_.forceAnimateForTest(force);
    handleTween_.forceAnimateForTest(force);
    colourTween_->forceAnimateForTest(force);
}

// ---- The read-only curve: it keeps its Tab stop and menu, and every try to edit it says why nothing happened ----

void CurveEditorComponent::pressReadOnly(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) {
        if (onContextMenu)
            onContextMenu(e, {});
        return;
    }
    showReadOnlyHint();
}

// Every key the shared map gives a point editor is used up here, so Delete on a focused curve never reaches the canvas
// behind it and removes the module. Escape and the keys an editable curve leaves alone still go to the app.
bool CurveEditorComponent::refuseKeyWhenReadOnly(const juce::KeyPress& key) {
    using Kind = PointKeyAction::Kind;
    const auto action = pointKeyAction(key);
    if (corners_ && key == juce::KeyPress('c')) {
        showReadOnlyHint();
        return true;
    }
    const bool appliesPen = key == juce::KeyPress::returnKey && onPenApply && draw_.getPen().has_value();
    if (!appliesPen && (action.kind == Kind::none || action.kind == Kind::clear))
        return false;
    if (action.kind == Kind::value && action.size != PointKeyAction::Size::normal)
        return false;
    showReadOnlyHint();
    return true;
}

float CurveEditorComponent::getReadOnlyHintAlpha() const noexcept { return hintFade_->value(); }

// A later press keeps the hint up for its own full time: only the newest delayed hide acts.
void CurveEditorComponent::showReadOnlyHint() {
    if (!readOnly_ || readOnlyHint_.isEmpty())
        return;
    hintFade_->setShown(true);
    const int token = ++hintToken_;
    juce::Component::SafePointer<CurveEditorComponent> safe(this);
    juce::Timer::callAfterDelay(kHintHoldMs, [safe, token] {
        if (safe != nullptr && safe->hintToken_ == token)
            safe->hintFade_->setShown(false);
    });
    juce::AccessibilityHandler::postAnnouncement(readOnlyHint_,
                                                 juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void CurveEditorComponent::paintReadOnlyHint(juce::Graphics& g) const {
    const float alpha = hintFade_->value();
    if (alpha <= 0.0f || readOnlyHint_.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const juce::Font font{juce::FontOptions(13.0f)};
    const auto plot = plotBounds();
    const float room = plot.getWidth() - 32.0f;
    const float oneLine = juce::GlyphArrangement::getStringWidth(font, readOnlyHint_) + 2.0f;
    const int lines = oneLine > room ? 2 : 1;
    const float width = lines == 1 ? oneLine : room;
    const auto pill =
        juce::Rectangle<float>(width + 16.0f, kHintLineHeight * (float)lines + 8.0f).withCentre(plot.getCentre());
    g.setColour(theme.colors.surfaceHi.withMultipliedAlpha(0.95f * alpha));
    g.fillRoundedRectangle(pill, theme.metrics.cornerRadiusSmall);
    g.setColour(theme.colors.border.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(pill.reduced(0.5f), theme.metrics.cornerRadiusSmall, 1.0f);
    g.setColour(theme.colors.textPrimary.withMultipliedAlpha(alpha));
    g.setFont(font);
    g.drawFittedText(readOnlyHint_, pill.reduced(8.0f, 4.0f).toNearestInt(), juce::Justification::centred, lines, 1.0f);
}

// ---- The dashed line of what plays, and the playhead's dot, which rides it ----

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
    referenceFade_.fadeTo(shown ? 1.0f : 0.0f, kSwitchMs, easeOutCubic);
}

void CurveEditorComponent::paintReferenceLine(juce::Graphics& g, const CurveEditorGeometry& geometry,
                                              const ThemeColours& colours) const {
    const float alpha = referenceFade_.alpha();
    if (alpha <= 0.0f || !reference_.has_value() || reference_->getNumSegments() == 0)
        return;
    const float dashes[] = {5.0f, 4.0f};
    juce::Path line;
    bool started = false;
    float length = 0.0f; // along the line up to the segment, so the dashes stay put when its start is out of view
    for (int seg = 0; seg < reference_->getNumSegments(); ++seg) { // a table: straight between its points
        const auto at = [&](float progress) {
            return juce::Point<float>(
                geometry.xForTime(reference_->getNode(seg).x + (double)progress * reference_->segmentDuration(seg)),
                geometry.yForLevel(reference_->valueAt(seg, progress)));
        };
        const auto from = at(0.0f), to = at(1.0f);
        const float segLength = from.getDistanceFrom(to);
        const bool shows = geometry.isOnScreen((from.x + to.x) * 0.5f, std::abs(to.x - from.x) * 0.5f + 12.0f);
        if (!started && shows) {
            const float period = dashes[0] + dashes[1];
            const float lead = std::ceil(length / period) * period - length;
            if (lead <= segLength) {
                line.startNewSubPath(segLength > 0.0f ? from + (to - from) * (lead / segLength) : from);
                started = true;
            }
        }
        length += segLength;
        if (started && !shows)
            break;
        if (started)
            line.lineTo(to);
    }
    if (!started)
        return;
    juce::Path dashed;
    juce::PathStrokeType(kReferenceWidth).createDashedStroke(dashed, line, dashes, 2);
    g.setColour(colours.markerDot.withMultipliedAlpha(kReferenceAlpha * alpha));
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
