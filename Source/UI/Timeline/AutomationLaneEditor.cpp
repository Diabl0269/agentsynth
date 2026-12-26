#include "AutomationLaneEditor.h"
#include "AppUndoManager.h"
#include "Timeline/AutomationKernel.h"
#include "Timeline/AutomationRecorder.h"
#include "Transport/TransportService.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"
#include "UI/Layout/PointEditing/PointStack.h"
#include "UI/Layout/PointEditing/SegmentBendDrag.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/AutomationHandleDensity.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneBipolarGuide.h"
#include "UI/Timeline/AutomationLanes/AutomationToolMapping.h"
#include "UI/Timeline/AutomationLanes/LaneMenuHook.h"
#include "UI/Timeline/AutomationLanes/LaneToolCursors.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace synth::ui {

//==============================================================================
AutomationLaneEditor::AutomationLaneEditor(TimelineViewState& viewState)
    : viewState_(viewState) {
    curveColourGlide_ = std::make_unique<RestoredColourGlide>(*this);
    setComponentID("automationLaneEditor");
    setInterceptsMouseClicks(true, false);
    setWantsKeyboardFocus(true);
    setTitle("Automation curve");
    // A short tip; the keys and mouse gestures are in the accessible description (describePoints).
    setTooltip("Automation: double-click adds, " + moveChordLabel() + " move a point (" + fineChordLabel() +
               ": finely)");
    toolCursors_ = std::make_unique<LaneToolCursors>();
    selection_.onChange = [this] { selectionChanged(); };
    keyHold_.speedFactor = [this](KeyAxis axis) { return keyDragSpeedFactor(axis); };
    keyHold_.onFrame = [this] { applyKeyDrag(false); };
    keyHold_.onEnd = [this] { endKeyDrag(); };
    pointTween_.onDirty = [this](juce::Rectangle<int>) {
        followKeyDragDot();
        repaint();
    };
    edgeScroll_ = std::make_unique<EdgeScrollTimer>(*this);
    edgeScroll_->onTick = [this] { edgeScrollTick(); };
    refreshDescription();
    // `cursor` is what the pointer shows here now ("arrow", "grab" or "tool"), `selectedPoints` the Select tool's
    // count, `cursorBeat` the keyboard cursor's beat (or `none`), `holding` whether a key hold is moving the selection
    // and `dragging` whether any drag is under way, `valueFieldOpen` whether the typed-value box is open, `drawChip`
    // the Draw box's live chip text (empty outside a stroke) and `laneRange` whether the Range tool's selection sits
    // here; `selectedInView` how many selected points the view shows, `holdSegments` and `jumpSegments` how many
    // segments are Hold and Jump; `dotsOutsideView` how many dots are drawn outside the lane; `firstBend` how the first
    // segment bends (`up`, `down`, `straight`, `step` (Hold) or `jump`) and `firstSegmentRows` its start and end rows;
    // `bendHold` and `bendJump` whether a segment bend drag is showing a Hold or a Jump now, `bendShape` what it draws
    // (`curve`, `hold`, `jump`, or `none` outside a bend drag) and `bendBubble` the bubble's text (empty when hidden);
    // `dots` each point's x,y in the lane; `bendTowardHold` and `bendTowardJump` how far the drawn shape has gone
    // toward each step (the tension and its negation, the step itself one past the limit), so a scenario can check
    // every row moves the line.
    testModeProbe_ = makeLaneStateProbe("automationLaneState", [this](juce::DynamicObject& into) {
        into.setProperty("cursor", laneCursorKind(getMouseCursor()));
        into.setProperty("selectedPoints", selection_.size());
        into.setProperty("cursorBeat", selection_.getCursor().has_value() ? juce::String(*selection_.getCursor(), 4)
                                                                          : juce::String("none"));
        into.setProperty("topBeat", topBeat_.has_value() ? juce::String(*topBeat_, 4) : juce::String("none"));
        into.setProperty("points", lanePoints() != nullptr ? (int)lanePoints()->size() : 0);
        into.setProperty("valueFieldOpen", valueField_.isOpen());
        into.setProperty("holding", keyHold_.active());
        into.setProperty("dragging", dragMode_ != DragMode::None);
        into.setProperty("drawChip", shapeGesture_.getChipText());
        into.setProperty("laneRange", shapeGesture_.rangeIsOnThisLane() && shapeGesture_.getLaneRange()->hasWidth());
        int inView = 0, holds = 0, jumps = 0;
        if (const auto* points = lanePoints()) {
            const double last = viewState_.xToBeat((double)getWidth());
            for (std::size_t i = 0; i < points->size(); ++i) {
                const auto& p = (*points)[i];
                inView +=
                    selection_.contains(p.beat) && p.beat >= viewState_.firstVisibleBeat && p.beat <= last ? 1 : 0;
                holds += i + 1 < points->size() && p.curve == static_cast<int>(synth::BreakpointCurve::Hold) ? 1 : 0;
                jumps += i + 1 < points->size() && p.curve == static_cast<int>(synth::BreakpointCurve::Jump) ? 1 : 0;
            }
        }
        juce::StringArray beats, dots;
        if (const auto* points = lanePoints())
            for (const auto& p : *points) {
                beats.add(juce::String(p.beat, 4));
                dots.add(juce::String((int)std::lround(viewState_.beatToX(p.beat))) + "," +
                         juce::String((int)std::lround(valueToY(p.value))));
            }
        into.setProperty("beats", beats.joinIntoString(" "));
        into.setProperty("dots", dots.joinIntoString(" "));
        into.setProperty("selectedInView", inView);
        into.setProperty("holdSegments", holds);
        into.setProperty("jumpSegments", jumps);
        into.setProperty("dotsOutsideView", dotsOutsideView());
        into.setProperty("firstBend", firstSegmentBend());
        into.setProperty("bendHold", dragMode_ == DragMode::TensionScrub && previewHold_);
        into.setProperty("bendJump", dragMode_ == DragMode::TensionScrub && previewJump_);
        into.setProperty("bendShape", dragMode_ != DragMode::TensionScrub ? "none"
                                      : previewHold_                      ? "hold"
                                      : previewJump_                      ? "jump"
                                                                          : "curve");
        into.setProperty("bendBubble", bubble_.isShown() ? bubble_.getText() : juce::String());
        const double towardHold = previewHold_   ? (double)synth::kMaxLaneTension + 1.0
                                  : previewJump_ ? -(double)synth::kMaxLaneTension - 1.0
                                                 : (double)previewTension_;
        into.setProperty("bendTowardHold", dragMode_ == DragMode::TensionScrub ? towardHold : 0.0);
        into.setProperty("bendTowardJump", dragMode_ == DragMode::TensionScrub ? -towardHold : 0.0);
        into.setProperty("firstSegmentRows", firstSegmentRows());
    });
    addChildComponent(*testModeProbe_);
    testModeProbe_->setVisible(true);
}

void AutomationLaneEditor::setActiveLane(synth::LaneId id) {
    cancelKeyDrag();
    stopEdgeScroll();
    pointTween_.clear();
    tensionTween_.clear();
    shapeTween_.clear();
    shapeFrom_.clear();
    laneId_ = id;
    dragMode_ = DragMode::None;
    hoveredBeat_.reset();
    bubble_.hide();
    valueField_.close(false);
    shapeGesture_.cancel();
    cancelStretch();
    selection_.cancelGesture();
    selection_.clear();
    selection_.setCursor(std::nullopt);
    topBeat_.reset();
    syncedRevision_ = -1;
    syncToDoc();
    glide_.reset(lanePoints() != nullptr ? *lanePoints() : std::vector<LaneBreakpoint>{});
    repaint();
}

void AutomationLaneEditor::setTool(Tool tool) {
    stopEdgeScroll();
    editTool_.reset();
    tool_ = tool;
    refreshStretchBox();
}

void AutomationLaneEditor::setEditTool(EditTool tool) {
    editTool_ = tool;
    tool_ = automationToolFor(tool, false, getDrawShape());
    refreshStretchBox();
}

void AutomationLaneEditor::setDrawShape(DrawShape shape) noexcept {
    shapeGesture_.setDrawShape(shape);
    if (editTool_.has_value())
        tool_ = automationToolFor(*editTool_, false, shape);
    updateMouseCursor(); // the pen's icon follows the shape at once, without a mouse move
}

void AutomationLaneEditor::setCurveColour(juce::Colour colour) {
    const bool restored =
        curveColourGlide_->takeRestore(); // every sync, so a changed colour is told apart from a restore
    if (curveColour_ == colour)
        return;
    noteTrackColour(*curveColourGlide_, 0, curveColour_.value_or(colour), colour, restored);
    curveColour_ = colour;
    repaint();
}

// The lane background paintGridBackdrop() fills, which the curve colour has to read against.
static juce::Colour laneBackground(const juce::Component& c) { return synth::theme::themeOf(c).colors.bg1; }

juce::Colour AutomationLaneEditor::getResolvedCurveColour() const {
    const juce::Colour colour =
        curveColourGlide_->drawn(0, curveColour_.value_or(synth::theme::themeOf(*this).colors.modWire));
    return readableOn(colour, laneBackground(*this));
}

// The tool's cursor, the same icon the clip lanes and the piano roll show: the pen for Draw (whether followed from
// the timeline, where Shift swaps the stroke for a line only at mouse-down, or picked directly as Pencil/Line; a
// periodic draw shape shows its own icon instead), the range cursor for Range and the eraser for Erase.
AutomationLaneEditor::~AutomationLaneEditor() = default;

juce::MouseCursor AutomationLaneEditor::getMouseCursor() {
    if (const auto resize = stretchCursor())
        return *resize;
    if (bubbleHover_)
        return juce::MouseCursor(juce::MouseCursor::PointingHandCursor);
    // The hand is for a drag that has started, never for hovering a point
    // (docs/layout/animation.md#drag-and-drop-cursor).
    if (dragMode_ == DragMode::MoveHandle || dragMode_ == DragMode::TensionScrub || dragMode_ == DragMode::LaneConstant)
        return dragGrabCursor();
    if (editTool_.has_value())
        return toolCursors_->get(*this, *editTool_, getDrawShape());
    if (tool_ == Tool::Pencil || tool_ == Tool::Line)
        return toolCursors_->get(*this, EditTool::Draw, getDrawShape());
    if (tool_ == Tool::Eraser)
        return toolCursors_->get(*this, EditTool::Erase);
    return juce::MouseCursor(juce::MouseCursor::NormalCursor);
}

void AutomationLaneEditor::lookAndFeelChanged() {
    toolCursors_->invalidate(); // re-tinted icon -> different cursor image
    repaint();
}

void AutomationLaneEditor::focusGained(juce::Component::FocusChangeType) {
    repaint();
    if (onFocused)
        onFocused();
}

void AutomationLaneEditor::focusLost(juce::Component::FocusChangeType) {
    keyHold_.end();
    if (hoveredBeat_ == std::nullopt)
        bubble_.hide();
    repaint();
}

//==============================================================================
double AutomationLaneEditor::currentBeatsPerBar() const { return beatsPerBarFor(transport_); }

// A stroke that runs left of the timeline's start is drawn, and written, at beat 0.
double AutomationLaneEditor::beatOnTimeline(int x) const { return std::max(0.0, viewState_.xToBeat((double)x)); }

double AutomationLaneEditor::snappedBeatAt(double rawBeat) const {
    return viewState_.snapBeat(rawBeat, currentBeatsPerBar());
}

double AutomationLaneEditor::clampValue(double value) const {
    if (doc_ != nullptr && laneId_.isValid())
        if (const auto* lane = doc_->getLane(laneId_))
            return juce::jlimit((double)lane->range.minValue, (double)lane->range.maxValue, value);
    return value;
}

double AutomationLaneEditor::valueToY(double value) const {
    double minV = 0.0, maxV = 1.0;
    if (doc_ != nullptr && laneId_.isValid())
        if (const auto* lane = doc_->getLane(laneId_)) {
            minV = lane->range.minValue;
            maxV = lane->range.maxValue;
        }
    const double range = maxV - minV;
    const double t = range > 0.0 ? juce::jlimit(0.0, 1.0, (value - minV) / range) : 0.5;
    const double pad = plotPadPx();
    return pad + (1.0 - t) * ((double)getHeight() - 2.0 * pad);
}

// The lane's min and max sit this far inside its top and bottom edge, so a point or the line at either limit is
// drawn whole (never half or fully outside the lane); a very short lane gets a smaller margin.
double AutomationLaneEditor::plotPadPx() const {
    return std::min((double)kPlotPadPx, std::max(0.0, (double)getHeight() / 4.0));
}

double AutomationLaneEditor::yToValue(double y) const {
    double minV = 0.0, maxV = 1.0;
    if (doc_ != nullptr && laneId_.isValid())
        if (const auto* lane = doc_->getLane(laneId_)) {
            minV = lane->range.minValue;
            maxV = lane->range.maxValue;
        }
    const double pad = plotPadPx();
    const double h = (double)getHeight() - 2.0 * pad;
    const double t = h > 0.0 ? 1.0 - ((y - pad) / h) : 0.5;
    return minV + t * (maxV - minV);
}

//==============================================================================
std::optional<AutomationLaneEditor::HandleHit> AutomationLaneEditor::hitTestHandle(juce::Point<int> pos) const {
    if (doc_ == nullptr || !laneId_.isValid())
        return std::nullopt;
    const auto* lane = doc_->getLane(laneId_);
    if (lane == nullptr)
        return std::nullopt;

    const auto point = pos.toFloat();
    const auto screen = handleScreenPositions(*lane);
    const int hit = pickStacked(
        handleStackOrder(*lane), point, [&screen](int i) { return screen[(size_t)i]; },
        [](int) { return kHandleRadiusPx + 0.5f; },
        [point](int, juce::Point<float> centre) {
            return std::abs(point.x - centre.x) <= (float)kHandleHitRadiusPx &&
                   std::abs(point.y - centre.y) <= (float)kHandleHitRadiusPx;
        });
    if (hit < 0)
        return std::nullopt;
    const auto& bp = lane->points[(size_t)hit];
    return HandleHit{bp.beat, bp.value, bp.tension, bp.curve};
}

bool AutomationLaneEditor::onCurve(juce::Point<int> pos) const {
    const auto* lane = doc_ != nullptr && laneId_.isValid() ? doc_->getLane(laneId_) : nullptr;
    if (lane == nullptr || lane->points.size() < 2)
        return false;
    std::vector<TimelineSnapshot::Point> pts;
    pts.reserve(lane->points.size());
    for (const auto& bp : lane->points)
        pts.push_back({bp.beat, bp.value, bp.tension, bp.curve});
    AutomationCursor cursor{};
    const double value = AutomationKernel::evaluate(pts.data(), (int)pts.size(), viewState_.xToBeat((double)pos.x),
                                                    (double)lane->range.defaultValue, cursor);
    return std::abs(valueToY(value) - (double)pos.y) <= (double)kHandleHitRadiusPx;
}

std::optional<int> AutomationLaneEditor::hitTestSegmentLeftIndex(int x) const {
    if (doc_ == nullptr || !laneId_.isValid())
        return std::nullopt;
    const auto* lane = doc_->getLane(laneId_);
    if (lane == nullptr || lane->points.size() < 2)
        return std::nullopt;

    const double beat = viewState_.xToBeat((double)x);
    for (int i = 0; i + 1 < (int)lane->points.size(); ++i)
        if (beat >= lane->points[(size_t)i].beat && beat < lane->points[(size_t)(i + 1)].beat)
            return i;
    return std::nullopt;
}

juce::Rectangle<int> AutomationLaneEditor::getHandleRectForTest(double beat) const {
    if (doc_ == nullptr || !laneId_.isValid())
        return {};
    const auto* lane = doc_->getLane(laneId_);
    if (lane == nullptr)
        return {};
    for (const auto& bp : lane->points) {
        if (bp.beat != beat)
            continue;
        const int x = (int)std::llround(viewState_.beatToX(bp.beat));
        const int y = (int)std::llround(valueToY(bp.value));
        const int r = (int)kHandleRadiusPx;
        return {x - r, y - r, r * 2, r * 2};
    }
    return {};
}

//==============================================================================
std::vector<double> AutomationLaneEditor::collectBeatsInSpan(double loBeat, double hiBeat) const {
    std::vector<double> beats;
    if (doc_ == nullptr || !laneId_.isValid())
        return beats;
    const auto* lane = doc_->getLane(laneId_);
    if (lane == nullptr)
        return beats;

    for (const auto& bp : lane->points)
        if (bp.beat >= loBeat && bp.beat <= hiBeat)
            beats.push_back(bp.beat);
    return beats;
}

//==============================================================================
// ---- Painting ----

void AutomationLaneEditor::paint(juce::Graphics& g) {
    syncToDoc();
    paintGridBackdrop(g);
    if (doc_ == nullptr || !laneId_.isValid())
        return;
    const auto* lane = doc_->getLane(laneId_);
    if (lane == nullptr)
        return;

    paintBipolarGuide(g, *this, lane->range.minValue, lane->range.maxValue, (float)valueToY(0.0));
    shapeGesture_.paintUnderCurve(g);
    paintCommittedCurve(g, *lane);
    paintToolPreview(g);
    paintHandles(g, *lane);
    shapeGesture_.paintOverCurve(g);
    selection_.paintMarquee(g);
    paintStretchBox(g);
    if (const auto grabbed = grabbedPointDrawnAt())
        bubble_.moveAnchor(*grabbed); // on the dot as drawn, so a step's ease carries the value with it
    bubble_.paint(g);
    paintKeyboardCursorRing(g);
}

void AutomationLaneEditor::paintGridBackdrop(juce::Graphics& g) {
    using namespace synth::theme;
    juce::Colour bg, border;
    if (auto* lf = dynamic_cast<AppLookAndFeel*>(&getLookAndFeel())) {
        const auto& c = lf->getTheme().colors;
        bg = c.bg1;
        border = c.border;
    } else {
        bg = juce::Colours::darkgrey.darker(0.6f);
        border = juce::Colours::grey;
    }

    g.fillAll(bg);
    g.setColour(border.withAlpha(0.4f));
    g.drawHorizontalLine(0, 0.0f, (float)getWidth());
    g.drawHorizontalLine(getHeight() / 2, 0.0f, (float)getWidth());
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());
}

void AutomationLaneEditor::paintCommittedCurve(juce::Graphics& g, const synth::AutomationLane& lane) {
    // MoveHandle/TensionScrub previews are cheap to re-evaluate through the SAME kernel real
    // playback uses, so the curve shown while dragging is exactly what will play — Pencil/Line/
    // Eraser previews are drawn as separate overlays instead (paintToolPreview), since they don't
    // yet describe a committed breakpoint run.
    const bool previewing = dragMode_ == DragMode::MoveHandle || dragMode_ == DragMode::TensionScrub ||
                            dragMode_ == DragMode::LaneConstant || dragMode_ == DragMode::Stretch;
    const auto pts = shownPoints(lane);

    const juce::Colour curveColour = getResolvedCurveColour();
    if (glide_.isRunning() && !previewing) {
        if (glide_.isMelting()) {
            paintMeltedCurve(g, pts, lane, curveColour);
            return;
        }
        paintGlidingCurve(g, pts, lane, curveColour);
        return;
    }
    g.setColour(previewing ? curveColour.brighter(0.4f) : curveColour);
    g.strokePath(drawnCurvePath(pts), juce::PathStrokeType(previewing ? 2.0f : 1.5f));
}

void AutomationLaneEditor::strokeCurve(juce::Graphics& g, const std::vector<LaneBreakpoint>& points,
                                       const synth::AutomationLane& lane, juce::Colour colour, float thickness) const {
    g.setColour(colour);
    g.strokePath(curvePath(points, lane), juce::PathStrokeType(thickness));
}

void AutomationLaneEditor::paintToolPreview(juce::Graphics& g) {
    juce::Colour accent;
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        accent = lf->getTheme().colors.accent;
    else
        accent = juce::Colours::yellow;

    if (dragMode_ == DragMode::Pencil && pencilSamples_.size() >= 2) {
        juce::Path path;
        path.startNewSubPath((float)viewState_.beatToX(pencilSamples_.front().beat),
                             (float)valueToY(pencilSamples_.front().value));
        for (size_t i = 1; i < pencilSamples_.size(); ++i)
            path.lineTo((float)viewState_.beatToX(pencilSamples_[i].beat), (float)valueToY(pencilSamples_[i].value));
        g.setColour(accent);
        g.strokePath(path, juce::PathStrokeType(2.0f));
    } else if (dragMode_ == DragMode::Line) {
        const float x0 = (float)viewState_.beatToX(snappedBeatAt(lineStartBeat_));
        const float y0 = (float)valueToY(lineStartValue_);
        const float x1 = (float)viewState_.beatToX(snappedBeatAt(lineEndBeat_));
        const float y1 = (float)valueToY(lineEndValue_);
        g.setColour(accent);
        g.drawLine(x0, y0, x1, y1, 2.0f);
    }
}

void AutomationLaneEditor::paintHandles(juce::Graphics& g, const synth::AutomationLane& lane) {
    using namespace synth::theme;
    // Points are the curve's own colour (the owning track's), outlined in the lane background so they
    // stay distinct where they sit on the line; a selected point is a filled accent dot.
    const juce::Colour normal = getResolvedCurveColour();
    const juce::Colour outline = laneBackground(*this);
    juce::Colour accent, erase;
    if (auto* lf = dynamic_cast<AppLookAndFeel*>(&getLookAndFeel())) {
        const auto& c = lf->getTheme().colors;
        accent = c.accent;
        erase = c.error;
    } else {
        accent = juce::Colours::yellow;
        erase = juce::Colours::red;
    }

    const auto moved = movedPointsByRestingBeat();
    // A dot coming or going grows or shrinks with its fade; under Reduce Motion it only fades.
    const auto drawDot = [&](float x, float y, juce::Colour fill, float presence, float size) {
        const float r = kHandleRadiusPx * (0.5f + 0.5f * (glide_.fadesOnly() ? 1.0f : size));
        g.setColour(fill.withMultipliedAlpha(presence));
        g.fillEllipse(x - r, y - r, r * 2.0f, r * 2.0f);
        g.setColour(outline.withMultipliedAlpha(presence));
        g.drawEllipse(x - r, y - r, r * 2.0f, r * 2.0f, 1.0f);
    };
    // A point far off screen at full zoom is past what the rasteriser takes, and none of it would show.
    const auto offScreen = [this](float x) { return x < -(float)getWidth() || x > 2.0f * (float)getWidth(); };

    // Crowded handles are left out (visibleHandleMask) so a dense run reads as its curve; the one being
    // dragged, scrubbed, erased, hovered or selected is always drawn.
    const auto visible = visibleHandleMask(handleScreenPositions(lane), kHandleRadiusPx * 4.0f);
    for (const int index : handleStackOrder(lane)) {
        const auto i = (std::size_t)index;
        const auto& bp = lane.points[i];
        const bool active =
            moved.count(bp.beat) > 0 || (dragMode_ == DragMode::TensionScrub && bp.beat == tensionSegLeftBeat_);

        const bool erased = dragMode_ == DragMode::Eraser && erasedBeats_.count(bp.beat) > 0;
        const bool hovered = hoveredBeat_ == bp.beat;
        const bool selected = selection_.contains(bp.beat);
        const bool touched = topBeat_ == bp.beat; // stays drawn, so a crowd never buries it
        if (!visible[i] && !active && !erased && !hovered && !selected && !touched)
            continue;
        const auto at = drawnPointPosition(bp, moved);
        if (offScreen(at.x))
            continue;
        const float presence = glide_.presence(bp.beat);
        drawDot(at.x, at.y, erased ? erase : (active || selected ? accent : normal),
                presence * pointTween_.alphaFor(lane_key::tweenKey(bp.beat)), presence);
    }
    for (const auto& gone : glide_.leaving()) { // removed points shrink and fade out where they were
        const float presence = glide_.presence(gone.beat);
        if (const auto x = (float)viewState_.beatToX(gone.beat); !offScreen(x))
            drawDot(x, (float)valueToY(gone.value), normal, presence, presence);
    }
}

std::vector<juce::Point<float>> AutomationLaneEditor::handleScreenPositions(const synth::AutomationLane& lane) const {
    std::vector<juce::Point<float>> screen;
    screen.reserve(lane.points.size());
    for (const auto& bp : lane.points)
        screen.push_back({(float)viewState_.beatToX(bp.beat), (float)valueToY(bp.value)});
    return screen;
}

int AutomationLaneEditor::visibleHandleCountForTest() const {
    const auto* lane = doc_ != nullptr ? doc_->getLane(laneId_) : nullptr;
    if (lane == nullptr)
        return 0;
    const auto mask = visibleHandleMask(handleScreenPositions(*lane), kHandleRadiusPx * 4.0f);
    return (int)std::count(mask.begin(), mask.end(), true);
}

// A hidden handle under the pointer is drawn, so the point about to be grabbed is always visible.
void AutomationLaneEditor::updateHover(juce::Point<int> pos) {
    trackStretchHover(pos);
    std::optional<double> hovered;
    std::optional<HandleHit> hit = hoverHandle_ == StretchHandle::None ? hitTestHandle(pos) : std::nullopt;
    if (hit)
        hovered = hit->beat;
    if (hit) {
        setBubbleHover(false);
        showBubbleAt(hit->beat, hit->value);
    } else if (overBubbleZone(pos)) {
        hovered = bubbleBeat_; // on the way to the label, or on it: the point stays lit and its value stays up
        setBubbleHover(bubble_.getBounds().contains(pos));
    } else {
        bubble_.hide();
        setBubbleHover(false);
    }
    if (hovered != hoveredBeat_) {
        hoveredBeat_ = hovered;
        updateMouseCursor();
        repaint();
    }
}

void AutomationLaneEditor::showBubbleAt(double beat, double value) {
    if (valueField_.isOpen())
        return;
    bubbleBeat_ = beat;
    bubble_.show({(float)viewState_.beatToX(beat), (float)valueToY(value)}, valueText(value));
}

juce::String AutomationLaneEditor::valueText(double value) const {
    if (valueToText)
        if (auto text = valueToText(value); text.isNotEmpty())
            return text;
    return juce::String(value, 2);
}

bool AutomationLaneEditor::onFlatLine(juce::Point<int> pos) const {
    const auto* lane = doc_ != nullptr && laneId_.isValid() ? doc_->getLane(laneId_) : nullptr;
    return lane != nullptr && lane->points.empty() &&
           std::abs((double)pos.y - valueToY((double)lane->range.defaultValue)) <= (double)kHandleHitRadiusPx;
}

void AutomationLaneEditor::mouseMove(const juce::MouseEvent& e) { updateHover(e.getPosition()); }

// A drag in progress keeps the bubble: JUCE delivers the exit only after the release.
void AutomationLaneEditor::mouseExit(const juce::MouseEvent&) {
    if (dragMode_ != DragMode::None)
        return;
    bubble_.hide();
    setBubbleHover(false);
    trackStretchHover({-1000, -1000});
    if (hoveredBeat_.has_value()) {
        hoveredBeat_.reset();
        updateMouseCursor();
        repaint();
    }
}

//==============================================================================
// ---- Mouse ----

void AutomationLaneEditor::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    edgeScroll_->press(e.getPosition());
    syncToDoc();
    dragMode_ = DragMode::None;
    pendingCollapseBeat_.reset();
    dragPasses_ = e.mods.isAltDown();
    selection_.cancelGesture();

    if (doc_ == nullptr || !laneId_.isValid() || doc_->getLane(laneId_) == nullptr)
        return;

    const auto pos = e.getPosition();

    if (e.mods.isPopupMenu()) {
        handlePopupClick(e);
        return;
    }

    if (!e.mods.isLeftButtonDown() || pressBubble(e))
        return;
    if (shapeGesture_.mouseDown(e, editTool_)) {
        repaint();
        return;
    }

    // Shift is read here rather than when the tool was picked: the Draw tool draws a line only
    // while Shift is held as the gesture starts.
    if (editTool_.has_value())
        tool_ = automationToolFor(*editTool_, e.mods.isShiftDown(), getDrawShape());
    mouseDownPos_ = pos;
    if (tool_ == Tool::Pointer && beginStretchAt(pos)) {
        repaint();
        return;
    }

    switch (tool_) {
    case Tool::Pointer: {
        if (auto hit = hitTestHandle(pos)) {
            if (e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown()) {
                // A modifier-click edits the selection; it never begins a drag.
                selection_.toggle(hit->beat);
                selection_.setCursor(hit->beat);
                hoveredBeat_ = hit->beat;
                showBubbleAt(hit->beat, hit->value);
            } else {
                grabPoint(*hit);
            }
        } else if (beginBoxMove(pos)) {
            // dragging inside the stretch box moves the whole selection
        } else if (onFlatLine(pos)) {
            dragMode_ = DragMode::LaneConstant;
            dragOriginalValue_ = (double)doc_->getLane(laneId_)->range.defaultValue;
            previewValue_ = dragOriginalValue_;
            showBubbleAt(viewState_.xToBeat((double)pos.x), previewValue_);
        } else if (auto segIdx = onCurve(pos) ? hitTestSegmentLeftIndex(pos.x) : std::nullopt) {
            beginBendDrag(*segIdx, pos);
        } else {
            selection_.pressEmpty(pos, e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown());
            boxAnchorBeat_ = viewState_.xToBeat((double)pos.x);
        }
        break;
    }
    case Tool::Pencil:
        dragMode_ = DragMode::Pencil;
        pencilSamples_.clear();
        pencilSamples_.push_back({beatOnTimeline(pos.x), clampValue(yToValue(pos.y))});
        break;
    case Tool::Line:
        dragMode_ = DragMode::Line;
        lineStartBeat_ = beatOnTimeline(pos.x);
        lineStartValue_ = clampValue(yToValue(pos.y));
        lineEndBeat_ = lineStartBeat_;
        lineEndValue_ = lineStartValue_;
        break;
    case Tool::Eraser:
        dragMode_ = DragMode::Eraser;
        erasedBeats_.clear();
        if (auto hit = hitTestHandle(pos))
            erasedBeats_.insert(hit->beat);
        break;
    }

    updateMouseCursor();
    repaint();
}

void AutomationLaneEditor::mouseDrag(const juce::MouseEvent& e) {
    if (doc_ == nullptr || !laneId_.isValid() || shapeGesture_.mouseDrag(e))
        return;
    const auto pos = e.getPosition();

    switch (dragMode_) {
    case DragMode::MoveHandle:
    case DragMode::Stretch:
        // A press on one of a group is still a click until the pointer has travelled the drag threshold (a hand
        // wobbles a pixel or two): no move starts and the release can still pick that point alone.
        if (pendingCollapseBeat_.has_value()) {
            if (!e.mouseWasDraggedSinceMouseDown())
                return;
            pendingCollapseBeat_.reset();
        }
        // A dot (or the selection with it) and the stretch box follow the view past either edge.
        lastDragPointer_ = pos;
        dragPasses_ = e.mods.isAltDown();
        updateEdgeScrollArming(); // armed first: a dot past the edge is pinned there from the first event
        previewDragAt(pos);
        break;
    case DragMode::LaneConstant:
        previewValue_ = clampValue(dragOriginalValue_ + yToValue(pos.y) - yToValue(mouseDownPos_.y));
        showBubbleAt(viewState_.xToBeat((double)pos.x), previewValue_);
        break;
    case DragMode::TensionScrub:
        dragBend(e);
        break;
    case DragMode::Pencil:
        pencilSamples_.push_back({beatOnTimeline(pos.x), clampValue(yToValue(pos.y))});
        break;
    case DragMode::Line:
        lineEndBeat_ = beatOnTimeline(pos.x);
        lineEndValue_ = clampValue(yToValue(pos.y));
        break;
    case DragMode::Eraser:
        if (auto hit = hitTestHandle(pos))
            erasedBeats_.insert(hit->beat);
        break;
    case DragMode::None:
        // A selection box follows the view past either edge too, its pressed corner staying on its beat.
        previewDragAt(pos);
        lastDragPointer_ = pos;
        updateEdgeScrollArming();
        return;
    }

    repaint();
}

void AutomationLaneEditor::mouseUp(const juce::MouseEvent& e) {
    stopEdgeScroll();
    dragPasses_ = false;
    if (shapeGesture_.mouseUp(e))
        return;
    if (doc_ == nullptr || !laneId_.isValid()) {
        dragMode_ = DragMode::None;
        selection_.cancelGesture();
        return;
    }
    const auto laneId = laneId_;
    if (dragMode_ == DragMode::None)
        selection_.release();

    switch (dragMode_) {
    case DragMode::MoveHandle:
        if (pendingCollapseBeat_.has_value())
            collapsePendingToPoint();
        else
            commitPointDrop();
        break;
    case DragMode::Stretch:
        commitStretch();
        break;
    case DragMode::LaneConstant: {
        const double value = previewValue_;
        if (std::abs(value - dragOriginalValue_) > 1e-9) {
            auto mutate = [this, laneId, value] { doc_->setLaneConstantValue(laneId, value); };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
        }
        break;
    }
    case DragMode::TensionScrub:
        commitBend();
        break;
    case DragMode::Pencil: {
        if (pencilSamples_.size() >= 2) {
            double lo = pencilSamples_.front().beat;
            double hi = pencilSamples_.front().beat;
            for (const auto& s : pencilSamples_) {
                lo = std::min(lo, s.beat);
                hi = std::max(hi, s.beat);
            }

            double rangeSpan = 1.0;
            if (const auto* lane = doc_->getLane(laneId_))
                rangeSpan = std::abs((double)(lane->range.maxValue - lane->range.minValue));
            const double epsilon = synth::AutomationRecorder::kThinningEpsilonFraction * rangeSpan;

            std::vector<synth::AutomationRecorder::CapturedPoint> raw;
            raw.reserve(pencilSamples_.size());
            for (const auto& s : pencilSamples_)
                raw.push_back({s.beat, s.value});
            const auto thinned = synth::AutomationRecorder::thinPoints(raw, epsilon);

            const auto removeBeats = collectBeatsInSpan(lo, hi);
            std::vector<synth::AutomationLane::Breakpoint> addPoints;
            addPoints.reserve(thinned.size());
            for (const auto& p : thinned)
                addPoints.push_back({p.beat, p.value, 0.0f, static_cast<int>(synth::BreakpointCurve::Linear)});

            auto mutate = [this, laneId, removeBeats, addPoints] {
                doc_->editBreakpoints(laneId, removeBeats, addPoints);
            };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
        }
        pencilSamples_.clear();
        break;
    }
    case DragMode::Line: {
        const double b0 = snappedBeatAt(lineStartBeat_);
        const double b1 = snappedBeatAt(lineEndBeat_);
        if (std::abs(b1 - b0) > 1e-9) {
            const double lo = std::min(b0, b1);
            const double hi = std::max(b0, b1);
            const auto removeBeats = collectBeatsInSpan(lo, hi);
            const std::vector<synth::AutomationLane::Breakpoint> addPoints{
                {b0, lineStartValue_, 0.0f, static_cast<int>(synth::BreakpointCurve::Linear)},
                {b1, lineEndValue_, 0.0f, static_cast<int>(synth::BreakpointCurve::Linear)}};
            auto mutate = [this, laneId, removeBeats, addPoints] {
                doc_->editBreakpoints(laneId, removeBeats, addPoints);
            };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
        }
        break;
    }
    case DragMode::Eraser: {
        if (!erasedBeats_.empty()) {
            const std::vector<double> removeBeats(erasedBeats_.begin(), erasedBeats_.end());
            auto mutate = [this, laneId, removeBeats] { doc_->editBreakpoints(laneId, removeBeats, {}); };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
        }
        erasedBeats_.clear();
        break;
    }
    case DragMode::None:
        break;
    }

    dragMode_ = DragMode::None;
    updateMouseCursor();
    updateHover(e.getPosition());
    repaint();
}

void AutomationLaneEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    if (doc_ == nullptr || !laneId_.isValid() || doc_->getLane(laneId_) == nullptr)
        return;
    const auto pos = e.getPosition();
    if (const auto hit = hitTestHandle(pos)) {
        if (tool_ == Tool::Pointer) {
            // A double-click on a point deletes just that point (as Delete does: one undo step, the next point takes
            // the selection); it never adds one. Return types its value instead.
            selection_.setSelection({hit->beat});
            selection_.setCursor(hit->beat);
            deleteSelectedPoints();
            repaint();
        }
        return;
    }

    const double beat = std::max(0.0, snappedBeatAt(viewState_.xToBeat((double)pos.x)));
    const double value = clampValue(yToValue(pos.y));
    const auto laneId = laneId_;
    auto mutate = [this, laneId, beat, value] { doc_->addBreakpoint(laneId, beat, value); };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    repaint();
}

//==============================================================================
// Move Lane Up/Down and the point move share Alt+Up/Down by default: with points selected the points take the key
// first (and the lane gets it only if they leave it), with none selected the lane does.
bool AutomationLaneEditor::keyPressed(const juce::KeyPress& key) {
    const bool pointsFirst = !selection_.isEmpty();
    if (!pointsFirst && onLaneKey && onLaneKey(key))
        return true;
    if (handleEditorKey(key))
        return true;
    return pointsFirst && onLaneKey && onLaneKey(key);
}

bool AutomationLaneEditor::handleEditorKey(const juce::KeyPress& key) {
    syncToDoc();
    if (shapeGesture_.keyPressed(key, editTool_))
        return true;
    if (key == juce::KeyPress::escapeKey) {
        if (keyHold_.active()) {
            cancelKeyDrag();
            return true;
        }
        if (dragMode_ != DragMode::None || selection_.isBoxActive()) {
            stopEdgeScroll();
            dragMode_ = DragMode::None;
            pendingCollapseBeat_.reset();
            cancelStretch();
            selection_.cancelGesture();
            pencilSamples_.clear();
            erasedBeats_.clear();
            bubble_.hide();
            hoveredBeat_.reset();
            updateMouseCursor();
            repaint();
            return true;
        }
        return handleSelectionKey(key); // clears a selection; idle otherwise — the key belongs to the panel
    }
    if (key == juce::KeyPress::returnKey && tool_ == Tool::Pointer && openValueFieldOnCursor())
        return true;
    return handleSelectionKey(key);
}

// A handle has its own menu, and so has the curve between two points; anywhere else on the lane is the lane's
// own menu, which only the owner of the lane can build (the parameter, the track, the host).
void AutomationLaneEditor::handlePopupClick(const juce::MouseEvent& e) {
    const auto pos = e.getPosition();
    if (auto hit = hitTestHandle(pos)) {
        if (!selection_.contains(hit->beat))
            selection_.setSelection({hit->beat});
        selection_.setCursor(hit->beat);
        repaint();
        showHandleContextMenu(hit->beat, pos);
    } else if (auto segIdx = onCurve(pos) ? hitTestSegmentLeftIndex(pos.x) : std::nullopt)
        showSegmentContextMenu(*segIdx, pos);
    else if (isInSelectedRange(pos) && addRangeMenuItems)
        showContextMenu({}, pos);
    else if (onLaneMenuRequested)
        onLaneMenuRequested(synth::ui::contextMenuOptionsAtPoint(e.getScreenPosition()));
}

bool AutomationLaneEditor::isInSelectedRange(juce::Point<int> pos) const {
    const double beat = viewState_.xToBeat((double)pos.x);
    const auto span = selectedStretch();
    return span.has_value() && beat >= span->first && beat <= span->second;
}

// With a selected stretch the keyboard item is the selection, so the menu is the one a right-click inside it opens
// (its segments' curve, then the range's items), anchored on the curve in the middle of the stretch.
bool AutomationLaneEditor::showContextMenuForKeyboardFocus() {
    if (doc_ == nullptr || doc_->getLane(laneId_) == nullptr)
        return false;
    if (const auto stretch = selectedStretch()) {
        const auto lefts = segmentLeftBeatsIn(stretch->first, stretch->second);
        const auto* points = lanePoints();
        for (std::size_t i = 0; points != nullptr && !lefts.empty() && i < points->size(); ++i) {
            if ((*points)[i].beat != lefts.front())
                continue;
            const auto x = viewState_.beatToX((stretch->first + stretch->second) / 2.0);
            showSegmentContextMenu((int)i, {(int)std::lround(x), getHeight() / 2});
            return true;
        }
    }
    if (showCursorPointMenu())
        return true;
    if (!onLaneMenuRequested)
        return false;
    onLaneMenuRequested(synth::ui::contextMenuOptionsAtPoint(getScreenBounds().getPosition()));
    return true;
}

// The handle and segment menus go through the shared test hook too, so a test can tell which menu a click opened. A
// click inside the selected range adds the range's items, set off from the menu's own by a separator.
void AutomationLaneEditor::showContextMenu(juce::PopupMenu menu, juce::Point<int> at) {
    if (addRangeMenuItems && isInSelectedRange(at)) {
        if (menu.getNumItems() > 0)
            menu.addSeparator();
        addRangeMenuItems(menu);
    }
    const auto options = synth::ui::contextMenuOptionsAtPoint(localPointToGlobal(at));
    if (auto& hook = synth::ui::test_hooks::laneMenuHookForTest()) {
        hook(menu, options);
        return;
    }
    menu.showMenuAsync(options);
}

void AutomationLaneEditor::setUndoManager(AppUndoManager* undoManager) {
    undoManager_ = undoManager;
    curveColourGlide_->setUndoManager(undoManager);
}

} // namespace synth::ui
