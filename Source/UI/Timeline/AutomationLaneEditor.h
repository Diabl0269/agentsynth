#pragma once

#include "AutomationLanes/LaneShapes/AutomationLaneShapeGesture.h"
#include "EditTool.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "TimelineViewState.h"
#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/KeyGlide/KeyHold.h"
#include "UI/Layout/KeyGlide/KeyedPointTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueBubble.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LanePointEdits.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LanePointGlide.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LanePointSelection.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LanePointStretch.h"
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class AppUndoManager; // Forward declaration (Source/AppUndoManager.h)

namespace synth {
class TransportService; // Forward declaration (Source/Transport/TransportService.h)
}

// AutomationLaneEditor — the curve canvas of one automation lane row (folded out under its track in
// the timeline panel), editing ONE synth::AutomationLane at a time.
//
// X is the SHARED TimelineViewState (absolute beats) — the exact same beatToX/xToBeat the clip
// lanes and the piano roll use, so the canvas lines up with the playhead pixel-for-pixel. Y maps
// the lane's own RangeSnapshot [min..max] linearly onto the component's height, top = max
// (valueToY/yToValue).
//
// Non-owning TimelineDoc* / AppUndoManager* / TransportService* setters, null-safe. Every gesture
// previews locally (a handful of `preview*_` members, read back in paint()) and commits to the doc
// exactly ONCE on mouse-up, through AppUndoManager::recordTimelineChange — never during mouseDrag:
// one gesture, one doc mutation, one listener fire, one republish. Escape clears in-flight tool-drag
// state and returns true; returns false when idle so the key falls through to the panel.
//
// Four tools (member `tool_`), normally chosen by the timeline's edit tool (setEditTool): Pointer (drag a handle to
// move it; drag a segment to scrub its left point's tension; the second press of a double-click on empty
// space adds a point and holds it), Pencil (freehand drag, thinned via synth::AutomationRecorder's RDP helper on
// mouse-up), Line (drag previews a straight line, commits as its two snapped endpoints), Eraser (drag deletes every
// handle touched, in one mutation). Pointer tool: the point under the pointer, or being dragged, shows a value bubble
// above it (text from valueToText); the grab cursor shows only while a drag is under way (a point, the selection, the
// curve, an empty lane's line); pressing the flat line of a lane with NO points and dragging vertically sets the lane's
// constant value, committed once on mouse-up. Points select like clips and notes (LanePointSelection): click selects,
// Shift/Cmd-click toggles, a plain drag on empty space draws a box, Escape clears; dragging a selected point moves the
// whole selection, Delete/Backspace removes it, each one undo step. Keys follow docs/control/point-editing.md:
// Left/Right step the keyboard cursor point, Alt+arrows move the selection, Up/Down change its value, Ctrl+T inserts a
// point halfway to the next one. Cmd+A/C/X/V reach it as the app's edit commands (MainComponent routes them to the
// focused lane editor). With two or more points selected a stretch box with four edge handles (LanePointStretch)
// surrounds them: the side handles scale the selection's beats about the opposite edge (the edge pushes the next
// unselected points along), the top and bottom ones scale its values; Alt+Shift+Left/Right/Up/Down do the same from the
// keyboard. The drag previews and commits once on mouse-up, Escape cancels. Return with the keyboard cursor on a point
// opens a PointValueField beside it: type a value, Return sets that one point's value (clamped to the lane's range, one
// undo step), Escape cancels. Right-click a segment shows its curve (Hold/Jump/Linear; inside a selected stretch, every
// segment of it) via the headless applySegmentCurveChoice() hook (menus don't run in tests); right-click a handle shows
// Delete point; right-click anywhere else (and Shift+F10) asks for the lane's own menu through onLaneMenuRequested. A
// right-click inside the lane's selected range also offers Create custom LFO (addRangeMenuItems): on empty space it is
// the whole menu, on a handle or segment it follows that menu's items.
namespace synth::ui {

class DoubleClickPress;
class LaneBendDrag;

struct PointDot;
class PointDotSizes;
struct PointKeyAction;

class LaneToolCursors; // Source/UI/Timeline/AutomationLanes/LaneToolCursors.h
class EdgeScrollTimer; // Source/UI/Timeline/EdgeScrollTimer.h

class RestoredColourGlide;

// The breakpoints' beats, the keys a point selection holds. Defined once: a copy per source file clashes when the
// Windows unity build merges two of them.
inline std::vector<double> beatsOf(const std::vector<LaneBreakpoint>& points) {
    std::vector<double> beats;
    beats.reserve(points.size());
    for (const auto& p : points)
        beats.push_back(p.beat);
    return beats;
}

class AutomationLaneEditor
    : public juce::Component
    , public juce::SettableTooltipClient
    , public KeyboardContextMenuProvider {
public:
    enum class Tool { Pointer, Pencil, Line, Eraser };

    explicit AutomationLaneEditor(TimelineViewState& viewState);
    ~AutomationLaneEditor() override;

    void paint(juce::Graphics& g) override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(juce::Component::FocusChangeType cause) override;
    void focusLost(juce::Component::FocusChangeType cause) override;
    bool keyStateChanged(bool isKeyDown) override;

    /** Text for a lane value in the parameter's own units ("-6.0 dB"); may be null or return empty, which falls
     *  back to the plain number. */
    std::function<juce::String(double)> valueToText;

    /** The lane value a typed text stands for, in the lane's own units, or nullopt when it is not a value; may be
     *  null, which parses a plain number. */
    std::function<std::optional<double>(const juce::String&)> textToValue;
    /** The lane's parameter name for the value field's accessible title; may be null or return empty. */
    std::function<juce::String()> laneLabel;

    /** Asked to show the lane's menu with the given placement (the pointer for a right-click on empty lane space,
     *  the editor's top-left for Shift+F10); may be null, which leaves a right-click on empty space unhandled. */
    std::function<void(const juce::PopupMenu::Options&)> onLaneMenuRequested;

    /** Adds the items for a right-click inside the lane's selected range (Create custom LFO); may be null, which gives
     *  the range no menu of its own. */
    std::function<void(juce::PopupMenu&)> addRangeMenuItems;

    /** With points or a range selected, opens the selection's menu (its curve, then the range's items); else the
     * lane's. */
    bool showContextMenuForKeyboardFocus() override;

    /** Move Lane Up/Down for the whole lane: offered a key first, or after the points when any is selected (both
     *  default to Alt+Up/Down); true when used. May be null. */
    std::function<bool(const juce::KeyPress&)> onLaneKey;

    /** Fired when this editor takes keyboard focus; may be null. */
    std::function<void()> onFocused;

    /** Fired after a drag or a key hold scrolled the shared view to keep what it moves in sight; the owner repaints
     *  the ruler and the other lanes and stops following the playhead. May be null. */
    std::function<void()> onViewScrolledByDrag;

    /** The point on beat 0 never moves in time, alone or in a group; its value still does. */
    void setFirstPointFixed(bool fixed) noexcept { firstPointFixed_ = fixed; }

    // Non-owning setters; same null-safety contract as every other timeline sub-component.
    void setTimelineDoc(synth::TimelineDoc* doc) noexcept {
        doc_ = doc;
        syncedRevision_ = -1;
    }
    synth::TimelineDoc* getTimelineDoc() const noexcept { return doc_; }
    void setUndoManager(AppUndoManager* undoManager);
    RestoredColourGlide& curveColourGlide() noexcept { return *curveColourGlide_; }
    AppUndoManager* getUndoManager() const noexcept { return undoManager_; }
    /** For an editor over a scratch document with no undo of its own: whose undo and redo to glide with. */
    void setRestoreSource(const AppUndoManager* source) noexcept { restoreSource_ = source; }
    void setTransport(synth::TransportService* transport) noexcept { transport_ = transport; }
    synth::TransportService* getTransport() const noexcept { return transport_; }

    // Which lane this canvas shows/edits. Invalid (default-constructed) means "nothing to show" —
    // paint() then draws only the grid backdrop. Resets any in-flight drag.
    void setActiveLane(synth::LaneId id);
    synth::LaneId getActiveLane() const noexcept { return laneId_; }

    // Picks the tool directly and stops following the timeline's edit tool.
    void setTool(Tool tool);
    Tool getTool() const noexcept { return tool_; }
    // Follows the timeline's edit tool (automationToolFor), re-read at every mouse-down for Shift.
    void setEditTool(EditTool tool);
    // What the Draw tool puts down (AutomationLaneShapeGesture): the pen, a line, or a stamped shape.
    void setDrawShape(DrawShape shape) noexcept;
    void setNoiseSmooth(double smooth) noexcept { shapeGesture_.setNoiseSmooth(smooth); }
    void setFormulaWave(const FormulaWave& wave) { shapeGesture_.setFormulaWave(wave); }
    DrawShape getDrawShape() const noexcept { return shapeGesture_.getDrawShape(); }
    // The shared lane range (non-owning, may be null) and this lane's shape/range gestures.
    void setLaneRange(LaneRangeSelection* range) noexcept { shapeGesture_.setLaneRange(range); }
    AutomationLaneShapeGesture& getShapeGesture() noexcept { return shapeGesture_; }
    /** The next change of this lane's points animates as the old curve melting into the new one inside [startBeat,
     *  endBeat]; call before the edit, and disarmMelt() after it in case the edit changed nothing. */
    void meltRangeNext(double startBeat, double endBeat);
    void disarmMelt() noexcept { glide_.disarmMelt(); }
    /** Tests: animate as if the editor were on screen. */
    void forceGlideAnimateForTest(bool force) noexcept {
        glide_.forceAnimateForTest(force);
        pointTween_.forceAnimateForTest(force);
        tensionTween_.forceAnimateForTest(force);
        shapeTween_.forceAnimateForTest(force);
    }
    bool isMeltingForTest() const noexcept { return glide_.isMelting(); }
    /** Tests: the held-arrow drag (inject host.nowMs/isArrowDown/modifiers, then tick() per frame) and the eased
     *  drawn points. */
    KeyHold& getKeyHoldForTest() noexcept { return keyHold_; }
    KeyedPointTween& getPointTweenForTest() noexcept { return pointTween_; }
    /** Tests: the restore glide of segment shapes (tensions, and Hold/Jump/Linear changes). */
    KeyedPointTween& getTensionTweenForTest() noexcept { return tensionTween_; }
    KeyedPointTween& getShapeTweenForTest() noexcept { return shapeTween_; }
    juce::Path getDrawnCurvePathForTest() const;
    /** Tests: the line as drawn now (left to right, in pixels) and the glide of points coming or going. */
    std::vector<juce::Point<float>> getDrawnLineForTest() const;
    LanePointGlide& getPointGlideForTest() noexcept { return glide_; }
    // The points the lane shows, with one a press is still adding.
    const std::vector<LaneBreakpoint>& getPointsForTest() const { return *lanePoints(); }
    /** The beat and value the keyboard drag has the grabbed point at (the committed point's when idle). */
    double getPreviewBeatForTest() const noexcept { return previewBeat_; }
    bool isBendPreviewHoldForTest() const noexcept { return previewHold_; }
    bool isBendPreviewJumpForTest() const noexcept { return previewJump_; }
    // The lane's points as the bend preview draws them.
    std::vector<LaneBreakpoint> getBendPreviewPointsForTest() const;
    float getBendPreviewTensionForTest() const noexcept { return previewTension_; }
    double getPreviewValueForTest() const noexcept { return previewValue_; }
    std::vector<LaneBreakpoint> getDragMovedPointsForTest() const { return dragMovedPoints(); }
    std::optional<juce::Point<float>> getGrabbedPointDrawnAtForTest() const { return grabbedPointDrawnAt(); }
    juce::Rectangle<float> getDrawnSelectionBoundsForTest() const { return drawnSelectionBounds(); }
    // The curve's and points' colour; unset = the theme's modWire. Drawn pushed to a readable contrast on the lane
    // background.
    void setCurveColour(juce::Colour colour);
    // The colour the curve and points are painted in right now (see setCurveColour).
    juce::Colour getResolvedCurveColour() const;

    // The grab hand while a point, the selection, the curve or an empty lane's line is being dragged (never on hover),
    // the pen while the Draw tool is the active tool (the plain arrow otherwise), like the piano roll's velocity strip.
    juce::MouseCursor getMouseCursor() override;
    void lookAndFeelChanged() override;
    // The stretch handles' hint while the pointer is over one, the editor's own hint elsewhere.
    juce::String getTooltip() override;

    // ---- Point selection (AutomationLaneEditorPoints.cpp) ----
    LanePointSelection& getPointSelection() noexcept { return selection_; }
    const LanePointSelection& getPointSelection() const noexcept { return selection_; }
    // The stretch the Select tool's selected points cover: first to last selected beat, once two or more are selected
    // (a single point is no stretch). What "Create custom LFO" reads when no Range tool selection sits on the lane.
    std::optional<std::pair<double, double>> pointSelectionSpan() const;
    // Fired after the selection or the keyboard cursor changed; may be null.
    std::function<void()> onSelectionChanged;
    // Re-reads the lane after any doc change: drops selected points that are gone and glides removals/additions.
    void laneDocChanged();
    // The clipboard Cmd+C/X/V use (non-owning, may be null); the lane pool owns it so it outlives this editor.
    void setClipboard(LanePointClipboard* clipboard) noexcept { clipboard_ = clipboard; }
    // The app's edit commands, each false when it had nothing to act on.
    bool selectAllPoints();
    bool copySelectedPoints();
    bool cutSelectedPoints();
    // Copies the selected points where the Duplicate points preference puts them (one undo step) and selects them.
    bool duplicateSelectedPoints();
    bool canPastePoints() const;
    // Pastes at the transport position (snapped), or at `beat` (snapped); the pasted points become the selection.
    bool pasteAtPlayhead();
    bool pasteAtBeat(double beat);
    bool deleteSelectedPoints();

    // ---- Stretch box (AutomationLaneEditorStretch.cpp) ----
    // The padded box around the selection (empty unless two or more points are selected under the Pointer tool).
    juce::Rectangle<float> getStretchBoxForTest() const { return stretchBox(); }
    juce::Rectangle<float> getStretchHandleRectForTest(StretchHandle handle) const;
    const LanePointStretch& getStretchForTest() const noexcept { return stretch_; }
    LanePointStretch& getStretchForTest() noexcept { return stretch_; }
    /** The box as drawn now, with what is left of its ease. */
    juce::Rectangle<float> getShownStretchBoxForTest() const { return stretch_.shownBox(stretchBox()); }

    // ---- Headless hooks (juce::PopupMenu::showMenuAsync doesn't run headlessly) ----

    // Sets the segment whose LEFT point sits at `leftBeat` to `curve` (a BreakpointCurve value), one undo step. A no-op
    // if `leftBeat` doesn't resolve to a real point in the active lane or already has that curve.
    void applySegmentCurveChoice(double leftBeat, int curve);
    // The segment menu's header: what its Hold, Jump and Linear items act on.
    static constexpr const char* kSegmentCurveHeader = "Curve of this segment";
    static constexpr const char* kSelectionCurveHeader = "Curve of the selection";

    // ---- Test hooks ----

    // The typed-value field beside a point.
    PointValueField& getValueFieldForTest() noexcept { return valueField_; }
    /** A typed edit of the points at `beats` (ascending), for a value box outside the editor; nullopt when one of them
     *  is not on the lane. The editor must outlive the box's use of it. */
    std::optional<LaneTypedEdit> beginTypedEdit(std::vector<double> beats);

    // The value bubble over the hovered or dragged point.
    PointValueBubble& getPointBubbleForTest() noexcept { return bubble_; }

    // The handle's on-screen rect for a live breakpoint at `beat`, or an empty rect if it doesn't
    // resolve — what a test uses to compute where to synthesize a mouse event, mirroring
    // TimelineClipLaneArea::getClipRect / PianoRollComponent::getNoteRect.
    juce::Rectangle<int> getHandleRectForTest(double beat) const;
    // The radius each dot is drawn with now, in beat order, and the glide of a size that jumped.
    std::vector<float> drawnDotRadiiForTest() const;
    PointDotSizes& getDotSizesForTest() noexcept { return *dotSizes_; }
    bool isDragActiveForTest() const noexcept { return dragMode_ != DragMode::None || shapeGesture_.isActive(); }
    // The edge scroll's timer: one tick as the timer runs it, and whether it is running.
    void tickEdgeScrollForTest();
    bool isEdgeScrollRunningForTest() const noexcept;

    // Pure value<->y mapping for the active lane's current range (no drag state involved) — what a
    // test uses to place a synthetic mouse event at a target value.
    double valueToY(double value) const;
    double yToValue(double y) const;

private:
    enum class DragMode { None, MoveHandle, TensionScrub, Pencil, Line, Eraser, LaneConstant, Stretch };

    struct HandleHit {
        double beat = 0.0;
        double value = 0.0;
        float tension = 0.0f;
        int curve = 0;
    };

    // One raw (beat, value) sample captured by the Pencil tool's freehand drag. A local type
    // (rather than reusing synth::AutomationRecorder::CapturedPoint) so this header stays free of
    // an AutomationRecorder include; the .cpp converts before calling its thinPoints().
    struct PencilSample {
        double beat = 0.0;
        double value = 0.0;
    };

    static constexpr float kHandleRadiusPx = 5.0f;
    static constexpr float kHandleHitRadiusPx = 7.0f;
    static constexpr float kPlotPadPx = kHandleRadiusPx + 3.0f; // the lane's min/max sit this far inside its edges

    double plotPadPx() const;

    // Point indices bottom to top, painted and grabbed in this order: crowded (undrawn), drawn, selected, then the
    // point the selection cursor was last on.
    std::vector<int> handleStackOrder(const synth::AutomationLane& lane) const;
    std::optional<HandleHit> hitTestHandle(juce::Point<int> pos) const;
    // True when `pos` is within a handle radius of the curve itself (where a press scrubs a segment's tension).
    bool onCurve(juce::Point<int> pos) const;
    // The index of the LEFT point of the segment whose beat range contains the beat under pixel
    // column `x`, or nullopt if there is no such segment (fewer than 2 points, or `x` lands
    // outside the lane's span altogether).
    std::optional<int> hitTestSegmentLeftIndex(int x) const;

    double currentBeatsPerBar() const;
    double snappedBeatAt(double rawBeat) const;
    double beatOnTimeline(int x) const; // never before beat 0, where no point can be written
    double clampValue(double value) const;

    // The beats of every EXISTING breakpoint in [loBeat, hiBeat] (inclusive) — a pure read, handed
    // to TimelineDoc::editBreakpoints' removeBeats list so "replace a span" costs exactly one doc
    // mutation (one revision bump), whatever the span contains.
    std::vector<double> collectBeatsInSpan(double loBeat, double hiBeat) const;

    void paintGridBackdrop(juce::Graphics& g);
    void paintCommittedCurve(juce::Graphics& g, const synth::AutomationLane& lane);
    void paintMeltedCurve(juce::Graphics& g, const std::vector<LaneBreakpoint>& now, const synth::AutomationLane& lane,
                          juce::Colour colour);
    juce::Rectangle<int> meltRect() const;
    void paintToolPreview(juce::Graphics& g);
    void paintHandles(juce::Graphics& g, const synth::AutomationLane& lane);

    // ---- Where points are drawn (AutomationLaneEditorDrawnPoints.cpp) ----
    // The points a drag or stretch is moving, where it has put them, by the beat they rest at.
    std::map<double, LaneBreakpoint> movedPointsByRestingBeat() const;
    // Where the point a move grabbed (by mouse or keys) is drawn now; none outside such a move.
    std::optional<juce::Point<float>> grabbedPointDrawnAt() const;
    // Where `point` (as the document has it) is drawn: its preview place, plus its eased offset.
    juce::Point<float> drawnPointPosition(const LaneBreakpoint& point,
                                          const std::map<double, LaneBreakpoint>& moved) const;
    juce::Rectangle<float> drawnSelectionBounds() const;
    void paintKeyboardCursorRing(juce::Graphics& g);
    juce::Path curvePath(const std::vector<LaneBreakpoint>& points, const synth::AutomationLane& lane) const;
    // The vertices curvePath draws through, left to right.
    std::vector<juce::Point<float>> curveLine(const std::vector<LaneBreakpoint>& points,
                                              const synth::AutomationLane& lane) const;
    // The line as drawn now through `points` (eased by the point tween and any line glide); empty with no lane.
    std::vector<juce::Point<float>> lineDrawnFor(const std::vector<LaneBreakpoint>& points) const;
    void paintGlidingCurve(juce::Graphics& g, const std::vector<LaneBreakpoint>& now, const synth::AutomationLane& lane,
                           juce::Colour colour);
    std::vector<LaneBreakpoint> tweenedPoints(const std::vector<LaneBreakpoint>& points) const;
    void strokeCurve(juce::Graphics& g, const std::vector<LaneBreakpoint>& points, const synth::AutomationLane& lane,
                     juce::Colour colour, float thickness) const;
    // ---- Dot sizes (AutomationLaneEditorDrawnPoints.cpp) ----
    std::vector<juce::Point<float>> handleScreenPositions(const synth::AutomationLane& lane) const;
    bool isPointActive(double beat, const std::map<double, LaneBreakpoint>& moved) const;
    std::vector<PointDot> dotsAtRest() const;
    void glideDotSizes();

    // Hover/bubble: follows the point under `pos` (none = hidden), and floats over (beat, value) with its text.
    void updateHover(juce::Point<int> pos);
    void showBubbleAt(double beat, double value);
    // ---- Segment bend drag (AutomationLaneEditorBendDrag.cpp) ----
    void beginBendDrag(int segLeftIndex, juce::Point<int> pos);
    void dragBend(const juce::MouseEvent& e);
    void commitBend();
    juce::String firstSegmentBend() const;
    // The first segment's start and end rows, "startY endY" rounded to pixels (empty with no segment).
    juce::String firstSegmentRows() const;
    // The segment being bent, as the preview draws it (the same shape commitBend writes).
    void applyBendPreview(std::vector<LaneBreakpoint>& pts) const;
    // The bubble naming the step a bend drag is on ("Hold" or "Jump"), hidden on a curve.
    void showBendStepBubble();
    juce::String valueText(double value) const;
    // True when `pos` is on the flat line of the active lane while it has no points.
    bool onFlatLine(juce::Point<int> pos) const;

    // ---- Selection glue (AutomationLaneEditorPoints.cpp) ----
    const std::vector<LaneBreakpoint>* lanePoints() const;
    LanePointMapper pointMapper() const;
    LaneEditTarget editTarget() const;
    void grabPoint(const HandleHit& hit);
    void collapsePendingToPoint();

    // ---- The add on the second press of a double-click (AutomationLaneEditorPressAdd.cpp) ----
    bool beginPressAdd(const juce::MouseEvent& e);
    void mergeHeldAdd();
    std::optional<synth::AutomationLane> laneWithHeldAdd(const synth::AutomationLane& lane) const;
    void landHeldAdd(const LaneBreakpoint& at);
    void dropHeldAdd();
    std::unique_ptr<DoubleClickPress> doubleClick_;
    std::optional<LaneBreakpoint> heldAdd_;     // where the press put it; the document has it only after the release
    std::vector<LaneBreakpoint> pointsWithAdd_; // what lanePoints() answers while heldAdd_ is set
    // A plain press on one point of a group has not chosen between a click and a drag yet: a click on release picks
    // just that point, a drag (past the jitter threshold) moves the group. The pressed point's beat while it waits.
    std::optional<double> pendingCollapseBeat_;
    // A press inside the stretch box (not on a handle or a point) drags the whole selection.
    bool beginBoxMove(juce::Point<int> pos);
    std::vector<LaneBreakpoint> dragMovedPoints() const;
    // movePoints within the lane's range, with the point on beat 0 held in time when it is fixed.
    std::vector<LaneBreakpoint> shiftPoints(const std::vector<LaneBreakpoint>& points, double beatDelta,
                                            double valueDelta) const;
    bool firstPointFixed_ = false;
    // The beat delta that moves `moving` by `delta` without landing on another point (settleBeatDelta).
    // It stops one tick short of a point it would otherwise pass, unless a pass gesture is held.
    double settledBeatDelta(const std::vector<LaneBreakpoint>& moving, double delta) const;
    bool dragPasses_ = false; // Option held in a mouse drag: the moved points may pass their neighbours
    bool keyPass_ = false;    // Option+Shift+arrows: the keyed move may pass its neighbour
    void commitPointMove();
    // The release of a dot drag: the dot lands on a grid line with snap on, also when the drag pinned it on the view's
    // edge, and glides there from where it was drawn.
    void commitPointDrop();
    double gridStepBeats() const;
    // One keyboard step in time: a grid step, or four pixels at the current zoom with snap off.
    double keyStepBeats() const;
    // Normal: a grid step / 1% of the range; Coarse (Shift+Up/Down): 10%; Fine (Ctrl+Shift): a quarter of Normal.
    enum class NudgeSize { Normal, Coarse, Fine };
    bool nudgePoints(int keyCode, double beatDirection, double valueDirection, NudgeSize size);

    // ---- Keyboard drag (AutomationLaneEditorKeyGlide.cpp) ----
    bool beginKeyDrag(int keyCode, const std::vector<LaneBreakpoint>& picked, NudgeSize size);
    void applyKeyDrag(bool tapStep);
    void endKeyDrag();
    void cancelKeyDrag();
    double keyDragSpeedFactor(KeyAxis axis) const;
    bool restoreSinceLastSync();
    void glideRestoredPoints(const std::vector<LaneBreakpoint>& before, const std::vector<LaneBreakpoint>& now);
    // Undo and redo keep the selection and its view (AutomationLaneEditorRestoreGlide.cpp).
    void carrySelectionThroughRestore(const std::vector<LaneBreakpoint>& before,
                                      const std::vector<LaneBreakpoint>& now);
    void meltRestoredCurves(const std::vector<LaneBreakpoint>& before, const std::vector<LaneBreakpoint>& now);
    void glideRestoredShapes(const std::vector<LaneBreakpoint>& before, const std::vector<LaneBreakpoint>& now);
    bool restoreGlideRunning() const;
    float shapeWeight() const;
    juce::Path drawnCurvePath(const std::vector<LaneBreakpoint>& points) const;
    std::vector<LaneBreakpoint> shownPoints(const synth::AutomationLane& lane) const;
    std::vector<juce::Point<float>> restoringLine(const std::vector<LaneBreakpoint>& points,
                                                  const synth::AutomationLane& lane) const;
    void followRestoredSelection(const std::vector<LaneBreakpoint>& before, const std::vector<LaneBreakpoint>& now);
    void easeMovedPoints(const std::vector<LaneBreakpoint>& from, const std::vector<LaneBreakpoint>& to,
                         const std::vector<double>& keysFrom, const std::vector<double>& keysTo,
                         double durationMs = KeyedPointTween::kMs);
    juce::Point<float> pointPosition(const LaneBreakpoint& point) const;
    bool insertAfterCursor();
    bool stepCursor(int direction);
    bool extendSelection(int direction);
    void showBubbleOnCursor(std::optional<double> beat);
    bool handleSelectionKey(const juce::KeyPress& key);
    bool handleEditorKey(const juce::KeyPress& key);
    void selectionChanged();
    struct OwnEditScope {
        explicit OwnEditScope(AutomationLaneEditor& editor)
            : editor_(editor) {
            ++editor_.ownEdits_;
        }
        ~OwnEditScope() { --editor_.ownEdits_; }
        AutomationLaneEditor& editor_;
    };
    void syncToDoc();
    void selectOnly(const LaneBreakpoint& point);
    juce::String describePoints() const;
    void refreshDescription();

    // ---- Stretch (AutomationLaneEditorStretch.cpp) ----
    bool stretchBoxVisible() const;
    juce::Rectangle<float> stretchBox() const;
    StretchHandle stretchHandleAt(juce::Point<int> pos) const;
    bool beginStretchAt(juce::Point<int> pos);
    void dragStretch(juce::Point<int> pos);
    void commitStretch();
    void cancelStretch();
    bool stretchKey(const juce::KeyPress& key);
    bool scaleKey(const PointKeyAction& action);
    void commitStretchResult(const std::vector<LaneBreakpoint>& original, const StretchResult& result);
    void paintStretchBox(juce::Graphics& g);
    void trackStretchHover(juce::Point<int> pos);
    void refreshStretchBox();
    bool stretchBoxFollows() const;
    juce::Rectangle<float> movedPointsBounds() const;
    std::optional<juce::MouseCursor> stretchCursor() const;
    double pushGapBeats() const;

    // ---- Typed value (AutomationLaneEditorValueField.cpp) ----
    bool openValueField(double beat, std::optional<juce::Point<int>> centre = std::nullopt);
    bool openValueFieldOnCursor();
    std::optional<double> parseTypedValue(const juce::String& text) const;
    std::optional<double> typedDelta(const juce::String& text) const;
    std::vector<LaneBreakpoint> typedPoints(const std::vector<double>& beats) const;
    void commitTypedText(const std::vector<double>& beats, const juce::String& text);
    void closeValueFieldIfPointGone();

    // ---- The hover value label, clickable (AutomationLaneEditorPointMenu.cpp) ----
    bool labelTakesPress() const;
    bool overBubbleZone(juce::Point<int> pos) const;
    void setBubbleHover(bool hover);
    bool pressBubble(const juce::MouseEvent& e);
    bool showCursorPointMenu();
    std::optional<double> bubbleBeat_; // the point the shown bubble names
    bool bubbleHover_ = false;         // the pointer is on the bubble itself

    void handlePopupClick(const juce::MouseEvent& e);
    void showContextMenu(juce::PopupMenu menu, juce::Point<int> at);
    bool isInSelectedRange(juce::Point<int> pos) const; // the Range selection, else the selected points' span
    void showHandleContextMenu(double beat, juce::Point<int> pos);
    void showSegmentContextMenu(int leftIndex, juce::Point<int> pos);
    // Segment shapes (AutomationLaneEditorCurvePath.cpp).
    std::optional<std::pair<double, double>> selectedStretch() const;
    std::vector<double> segmentLeftBeatsIn(double startBeat, double endBeat) const;
    void applySegmentCurves(const std::vector<double>& leftBeats, int curve);

    TimelineViewState& viewState_;
    synth::TimelineDoc* doc_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    const AppUndoManager* restoreSource_ = nullptr;
    synth::TransportService* transport_ = nullptr;

    synth::LaneId laneId_;
    Tool tool_ = Tool::Pointer;
    std::optional<EditTool> editTool_; // set = tool_ follows it (see setEditTool)
    std::optional<juce::Colour> curveColour_;
    std::unique_ptr<RestoredColourGlide> curveColourGlide_; // the curve and points ease to a restored colour
    std::unique_ptr<LaneToolCursors> toolCursors_;
    std::unique_ptr<juce::Component> testModeProbe_; // answers getState: the cursor and the selection

    DragMode dragMode_ = DragMode::None;
    juce::Point<int> mouseDownPos_;

    // ---- MoveHandle preview: the grabbed point's beat/value, and every selected point as it was when grabbed ----
    std::vector<LaneBreakpoint> dragPoints_;
    double dragOriginalBeat_ = 0.0;
    double dragOriginalValue_ = 0.0;
    double previewBeat_ = 0.0;
    double previewValue_ = 0.0;

    // ---- TensionScrub preview (AutomationLaneEditorBendDrag.cpp) ----
    double tensionSegLeftBeat_ = 0.0;
    float tensionOriginal_ = 0.0f;
    float previewTension_ = 0.0f;
    int bendOriginalCurve_ = 0;
    bool previewHold_ = false;
    bool previewJump_ = false;
    std::unique_ptr<LaneBendDrag> bendDrag_;

    // ---- Pencil preview ----
    std::vector<PencilSample> pencilSamples_;

    // ---- Line preview ----
    double lineStartBeat_ = 0.0;
    double lineStartValue_ = 0.0;
    double lineEndBeat_ = 0.0;
    double lineEndValue_ = 0.0;

    // ---- Eraser preview (beats of the handles touched so far this drag) ----
    std::set<double> erasedBeats_;
    std::optional<double> hoveredBeat_; // the handle under the pointer, always full size

    AutomationLaneShapeGesture shapeGesture_{*this, viewState_};
    PointValueBubble bubble_{*this};
    PointValueField valueField_{*this};
    std::optional<double> valueFieldBeat_; // the point the field is editing
    LanePointSelection selection_{*this};
    std::optional<double> topBeat_; // the last cursor point: it stays on top after a deselect
    // Edge scroll (AutomationLaneEditorEdgeScroll.cpp).
    bool dragFollowsView() const noexcept;
    void previewDragAt(juce::Point<int> pos);
    // `pos` with x held inside the lane; a drag keeps arriving from beyond its edges.
    juce::Point<int> insideLane(juce::Point<int> pos) const noexcept;
    // `rawBeat` snapped, then kept inside [low, high] on the grid (the last line inside, not the nearest one).
    double snappedBeatWithin(double rawBeat, double low, double high) const;
    // How many dots are drawn outside the lane's width now (a dot being dragged counts at its preview place).
    int dotsOutsideView() const;
    // The beats a dot's centre may take while its whole dot is drawn inside the lane.
    std::pair<double, double> visibleDotBeats() const;
    void updateEdgeScrollArming();
    void edgeScrollTick();
    void stopEdgeScroll();
    void followKeyDragDot();
    void viewScrolledByDrag();
    std::unique_ptr<EdgeScrollTimer> edgeScroll_;
    juce::Point<int> lastDragPointer_;
    // The beat a selection box was pressed at, which its corner follows when the view scrolls.
    double boxAnchorBeat_ = 0.0;
    LanePointStretch stretch_{*this};
    StretchHandle hoverHandle_ = StretchHandle::None;
    double stretchGrabBeat_ = 0.0;
    double stretchGrabValue_ = 0.0;
    LanePointGlide glide_{*this};
    std::vector<juce::Point<float>> morphFrom_; // the line a glide of points coming or going started from
    KeyedPointTween pointTween_{*this};
    std::unique_ptr<PointDotSizes> dotSizes_;
    KeyedPointTween tensionTween_{*this};
    KeyedPointTween shapeTween_{*this};
    std::map<KeyedPointTween::Key, int> shapeFrom_;
    KeyHold keyHold_{*this};
    struct KeyDrag {
        double unit = 0.0; // beats of one step in time (the tap, and the snapped quantum)
        bool snapped = false;
        bool cancelled = false;
        double lastStepMs = 0.0; // the hold clock at the last snapped step (or the press)
    } keyDrag_;
    // The grabbed dot of a key move, whose DRAWN place the view follows: through the hold, and after the key goes up
    // until its ease has landed.
    struct KeyFollow {
        bool active = false;
        double restBeat = 0.0; // where the dot rests
        KeyedPointTween::Key key = 0;
        int direction = 0; // the way it is carried: -1 left, +1 right, 0 none
    } keyFollow_;
    LanePointClipboard* clipboard_ = nullptr;
    std::int64_t syncedRevision_ = -1;
    RestoreWatch restoreWatch_;
    // > 0 while this editor commits its own move: the notification must not prune the selection, whose new beats are
    // set right after.
    int ownEdits_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AutomationLaneEditor)
};

} // namespace synth::ui
