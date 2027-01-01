#pragma once

#include "CurveDrawGesture.h"
#include "CurveEditorGeometry.h"
#include "CurveGrid.h"
#include "CurveMarkerStyle.h"
#include "CurveModel.h"
#include "UI/Layout/KeyGlide/KeyHold.h"
#include "UI/Layout/KeyGlide/KeyedPointTween.h"
#include "UI/Layout/PointEditing/PointBoxSelect.h"
#include "UI/Layout/PointEditing/PointClipboard.h"
#include "UI/Layout/PointEditing/PointSelectionModel.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {
class DoubleClickPress;
class FadeAmount;
class LaneToolCursors;
struct PointDot;
class PointDotSizes;
class PointValueField;
class PointZoomView;
struct TweenColour;
} // namespace synth::ui

namespace synth {
struct LfoCustomWave;
}
class ShortcutManager;

namespace synth::ui {

/** Reusable breakpoint-curve editor: draws a curve through a `CurveModel`'s nodes, each segment
 *  shaped by `EnvelopeGenerator::shape` (via the model), and lets the user drag nodes and bend
 *  handles (both modes) or add/remove points by double-click (`CurveMode::Free` only).
 *
 *  Used by the envelope card (`CurveMode::Fixed`, a fixed origin/attack/hold/decay/release
 *  topology) and by the LFO custom-wave editor and the modulation curve box (`CurveMode::Free`,
 *  add/remove/reorder points) — see docs/layout/visualizers.md.
 *
 *  Mouse handlers are thin wrappers over public primitives (`dragNodeTo`, `dragBendBy`,
 *  `addPointAt`, `removeNode`), mirroring `EQCurveComponent`, so interaction is unit-testable
 *  without synthesising `juce::MouseEvent`s (though the real mouse path is exercised too — see
 *  Tests/UI/ModuleViews/CurveEditor/CurveEditorInteractionTests.cpp).
 *
 *  Keyboard (the shared point-editor key map, docs/control/point-editing.md; a Tab stop with the accent focus ring):
 * Left/Right select the previous/next movable point (clamped at the ends), Shift+Left/Right extend or shrink the
 * selection toward that side, Alt+Left/Right move every selected point in time and Alt+Up/Down in level (one grid cell
 * while snap-to-grid is on, else a small step; Shift: a fifth of the step, unsnapped), plain Up/Down move the level
 * like Alt+Up/Down, Ctrl+T inserts a point halfway between the cursor point and the next, Delete/Backspace remove them
 * in Free mode. Cmd+A selects every movable point, Cmd+C copies the selection, and in Free mode Cmd+V pastes it after
 * the cursor point and Cmd+D duplicates it. Every press is one gesture bracket, so one undo step, and runs the same
 * callbacks a drag does. A screen reader reads the cursor point, e.g. "Point 3 of 5, time 0.25, level 0.80", led by "3
 * points selected" when several are.
 *
 *  Mouse selection: Shift- or Cmd-click toggles a point; dragging a selected point moves the whole selection.
 *
 *  No `juce::Timer` — repaints only when state actually changes; the playhead is a plain setter
 *  (`setPlayhead`), not an animation. A later change adds a gated animation driving it during
 *  playback (see the "No unconditional per-tick repaint" rule in Source/UI/CLAUDE.md).
 */
class CurveEditorComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , private CurveMarkerStyleListener {
public:
    CurveEditorComponent();
    ~CurveEditorComponent() override;

    /** With `glideMoved` (an undo or redo), nodes of a same-shaped curve (same count and mode) are drawn gliding from
     *  where they were, and a curve with a different number of points or mode is drawn morphing from the old line into
     *  the new one; without it the curve lands at once. */
    void setModel(CurveModel model, bool glideMoved = false);

    // ---------- one curve of several (CurveEditorShown.cpp)
    /** One of the curves an owner swaps through this editor (a shape of a list, or their blend). */
    struct Shown {
        CurveModel model;
        /** Asked at each paint, so it follows the theme. Unset draws the accent. */
        std::function<juce::Colour()> colour;
        /** No points, a paler fill and no edits; the curve stays focusable. */
        bool readOnly = false;
        /** Shown over the plot when the user tries to edit a read-only curve. */
        juce::String readOnlyHint;
    };
    enum class ShowHow {
        land,        ///< at once
        restore,     ///< an undo or redo of this same curve: as setModel(model, true)
        switchShape, ///< another curve takes the place: line and colour glide, points shrink out and grow in
        follow       ///< the same read-only curve a moment later; a running glide goes on
    };
    void show(Shown shown, ShowHow how);
    bool isReadOnly() const noexcept { return readOnly_; }
    /** Shows the read-only hint for a moment and announces it. Does nothing on an editable curve. */
    void showReadOnlyHint();
    float getReadOnlyHintAlpha() const noexcept;
    /** A dashed line behind the curve, over the same x range, straight between its points (bends are not drawn);
     *  `nullopt` fades it out. The playhead's dot rides it. */
    void setReferenceLine(std::optional<CurveModel> line);
    bool hasReferenceLine() const noexcept { return referenceShown_; }
    float getReferenceLineAlpha() const noexcept { return referenceFade_.alpha(); }
    const std::optional<CurveModel>& getReferenceLine() const noexcept { return reference_; }
    /** False when the shown curve is not what plays: the marker is then its line alone, whatever its style. */
    void setMarkerDotAllowed(bool allowed);
    bool isMarkerDotAllowed() const noexcept { return markerDotAllowed_; }
    /** The colour the curve is drawn in now (gliding after a switch). */
    juce::Colour getDrawnCurveColour() const;

    /** True only while the mouse drags a point or a bend, or a pen stroke runs: never a click, a key or a preset. */
    bool isPointerEditInProgress() const noexcept { return dragKind_ != DragKind::None || draw_.isActive(); }
    CurveModel& getModel() noexcept { return model_; }
    const CurveModel& getModel() const noexcept { return model_; }

    /** Geometry tuning — see `CurveGeometryConfig`. Repaints. */
    void setVisibleRangeOverride(std::optional<double> range);
    std::optional<double> getVisibleRangeOverride() const noexcept { return geometryConfig_.explicitVisibleRange; }
    /** Pixel width a zero-duration segment occupies — see `CurveGeometryConfig::zeroSegmentPx`. */
    void setZeroSegmentPx(float px);

    /** Overrides the default "0"/"250ms"/"1s" tick-label formatter (e.g. for an LFO's phase
     *  units, which aren't seconds). */
    void setTimeLabelFormatter(std::function<juce::String(double)> formatter);

    using GridLine = curvegrid::GridLine;
    using CurveGrid = curvegrid::CurveGrid;
    using AxisGuide = curvegrid::AxisGuide;
    using AxisGuides = curvegrid::AxisGuides;
    /** Below this many pixels apart, the fainter of two lines is not drawn (it still snaps). */
    static constexpr float kMinLineGapPx = 5.0f;
    /** `nullopt` (the default) draws today's nice-tick time grid instead -- an ordinary envelope
     *  card never calls this. */
    void setGrid(std::optional<CurveGrid> grid);
    /** When enabled, a point add/drag snaps x to the nearest `1/xDivisions` of the model's visible
     *  range and y to the nearest `1/yDivisions`, unless the gesture's own bypass flag (Shift) is
     *  set. Never affects a bend drag. Off by default. */
    void setSnapToGrid(bool enabled);
    bool isSnapToGrid() const noexcept { return snapToGrid_; }

    /** Draws or hides the labelled guide lines (setAxisGuides) and their labels; the grid's own snap lines stay. On
     *  by default. */
    void setGuidesVisible(bool visible);
    bool areGuidesVisible() const noexcept { return guidesVisible_; }

    /** The line the pointer is on (or the dragged point snapped to), as the name it shows: empty when none. */
    juce::String getHighlightedLineName() const;

    /** Draws exactly these guides, with their labels, in place of the even grid or the time grid (for an axis that
     *  is not linear, such as frequency). `nullopt` (the default) restores the grid. */
    void setAxisGuides(std::optional<AxisGuides> guides);

    /** Baseline level `paintCurve` fills its area down (or up) to -- 0 by default. The LFO card
     *  sets 0.5 for a bipolar wave (so the fill reads from the zero line, not the bottom) and 0
     *  for unipolar. */
    void setFillBaselineLevel(float level);

    /** Paints behind the grid and the curve (a live spectrum under a response). Unset (the default) paints nothing,
     *  so the editor looks as it did. The caller repaints the editor when what it draws changes. */
    using BackdropPainter = std::function<void(juce::Graphics&, const CurveEditorGeometry&)>;
    void setBackdropPainter(BackdropPainter painter);

    /** `nullopt` hides the playhead marker. Repaints only if the value actually changed. */
    void setPlayhead(std::optional<CurvePlayhead> playhead);
    std::optional<CurvePlayhead> getPlayhead() const noexcept { return playhead_; }
    juce::Rectangle<int> playheadMarkerBounds(const CurvePlayhead& playhead) const; ///< Strip the marker draws in.
    /** How opaque the marker's dot and line are drawn now (the app-wide style, cross-fading after a change). */
    float getMarkerDotAlpha() const noexcept { return markerDotFade_.alpha(); }
    float getMarkerLineAlpha() const noexcept { return markerLineFade_.alpha(); }
    /** Tests: advance a running switch (line, points, colour, fill, dashed line) to `ms` after it started. */
    void stepShownGlideForTest(double ms);
    /** Tests: whether a switch animates although the editor is not on screen. */
    void forceShownGlideForTest(bool force);
    /** Tests: where the marker's dot is drawn now. */
    std::optional<juce::Point<float>> getMarkerDotPosition() const;
    /** Tests: advance the running marker fades to `ms` after they started. */
    void stepMarkerFadeForTest(double ms) {
        markerDotFade_.stepForTest(ms);
        markerLineFade_.stepForTest(ms);
    }

    /** Bracket every parameter-changing gesture so the host can capture one undo step per drag
     *  (or per atomic add/remove/reset). Both optional; unset, gestures still work, just without
     *  undo entries.
     */
    std::function<void()> onGestureStart;
    std::function<void()> onGestureEnd;
    std::function<void(int)> onNodeChanged;
    std::function<void(int)> onBendChanged;
    std::function<void()> onPointsChanged;
    /** Set: a Ctrl+T press that cannot insert is used up and reports why here. Unset: it is left to the app. */
    std::function<void(const juce::String& why)> onInsertRefused;

    /** Right-click hook (Free mode's context menu, e.g. the LFO card's Shapes/Tools/Grid menu).
     *  `hitTest(e.position)` has already run; the result is handed in so the caller doesn't redo
     *  it. Unset (the default): a right-click starts no drag and is otherwise a no-op. */
    std::function<void(const juce::MouseEvent&, CurveHitResult)> onContextMenu;

    /** Free mode: a double-click on empty space (not a node or a bend handle) that the owner acts on, once both clicks
     *  are done; returns whether it did. Set takesEmptyDoubleClick with it. */
    std::function<bool(const juce::MouseEvent&)> onEmptyDoubleClick;
    /** Asked at the second press, before onEmptyDoubleClick: true keeps that press from adding a point. It must only
     *  answer, never act. Unset (the default): the second press adds a point. */
    std::function<bool(const juce::MouseEvent&)> takesEmptyDoubleClick;

    // ---------- interaction primitives (public so tests can drive them directly) ----------

    CurveHitResult hitTest(juce::Point<float> point) const;

    /** Drags node `index` to `point`, honouring its `xMovable`/`yMovable` constraints. When
     *  snap-to-grid is enabled, the target x/y is rounded to the grid first unless `bypassSnap`
     *  (Shift) is set. Returns the node's index afterwards (Free mode may have reordered it past
     *  a neighbour). Without `pass` (Option held) the node stops at its neighbour's x instead. */
    int dragNodeTo(int index, juce::Point<float> point, bool bypassSnap = false, bool pass = false);

    /** Applies an incremental vertical pixel delta to `segment`'s bend (full [-1, 1] range over
     *  `kBendSensitivityPx`), sign chosen so dragging toward the side the curve already bulges
     *  increases the bulge, for both rising and falling segments. No-op on a non-bendable or
     *  flat (start == end level) segment. */
    void dragBendBy(int segment, float deltaPixelsY);

    /** Resets `segment`'s bend to 0 (double-click on its handle). */
    void resetBend(int segment);

    /** Free mode only. Snaps like `dragNodeTo` (same `bypassSnap` meaning). Returns the new
     *  node's index, or -1 outside Free mode or when the curve is at CurveModel::kMaxNodes. */
    int addPointAt(juce::Point<float> point, bool bypassSnap = false);

    /** Free mode only. Returns false if refused (pinned node, or would drop below 2 nodes) or
     *  outside Free mode. */
    bool removeNode(int index);

    /** Moves every selected point by `dx` model units in time and `dy` in level as one gesture, through
     *  the same path as a drag (snapping included unless `bypassSnap`). With several selected the move is
     *  rigid: the delta is clamped so no point leaves the range or crosses an unselected neighbour, and a
     *  pinned axis stays put. False when no point is selected or the move changes nothing. */
    bool nudgeSelectedNode(double dx, float dy, bool bypassSnap = false);

    /** Selects the previous (-1) or next (+1) movable point, collapsing the selection to it; the first
     *  one when none is selected. Returns the cursor index, or -1 when no point can be selected. */
    int selectNodeRelative(int delta);

    /** Moves the cursor one movable point toward `delta`'s side and selects every movable point between
     *  it and the anchor (the point the selection started from). Returns the cursor index. */
    int extendSelectionRelative(int delta);

    /** Adds `index` to the selection and makes it the cursor, or removes it when already selected. False
     *  for a pinned or out-of-range node. */
    bool toggleSelected(int index);

    /** Selects every movable point. False when there is none. */
    bool selectAllMovable();

    /** Free mode only: removes every selected point that can go (one gesture), then puts the cursor on the
     *  next remaining movable point. False when nothing was removed. */
    bool removeSelectedNodes();

    /** Copies the selected points (spacing relative to the first, level, bend) to a process-wide clipboard
     *  shared by all curve editors. False when nothing is selected. */
    bool copySelection();

    /** Free mode only: pastes the clipboard so the group starts just after the cursor point, clamped to the
     *  curve's range and the room left; the pasted points become the selection. One gesture. False when the
     *  clipboard is empty, the curve is full, or the mode is not Free. */
    bool pasteAtCursor();

    /** Free mode only: pastes a copy of the selection just after its last point without touching the
     *  clipboard. False when nothing is selected. */
    bool duplicateSelection();

    /** Free mode only: inserts a point halfway (in time and level) between the cursor point and the next one, or
     *  halfway to the end of the range when the cursor is the last point; the new point becomes the selection.
     *  One gesture. False when there is no cursor, the curve is full, or there is no room between the points. */
    bool insertAfterCursor();

    /** Why insertAfterCursor() would do nothing, as a sentence for the user; empty when it would insert. */
    juce::String insertRefusal() const;

    /** The cursor point: where Left/Right continue from and what a screen reader reads. -1 when none. */
    int getSelectedIndex() const noexcept { return cursorIndex(); }
    /** The node indices bottom to top: unselected, selected, then the cursor (or the point last under it) above all. */
    std::vector<int> stackOrder() const;
    /** Every selected point, ascending. */
    const std::vector<int>& getSelectedIndices() const noexcept { return selection_.selected(); }
    /** Selects no point: for an owner that now shows another curve, whose points none were picked. */
    void clearSelection() { setSelectedIndex(-1); }

    /** The selected point as spoken, e.g. "Point 3 of 5, time 0.25, level 0.80"; a summary when none is. */
    juce::String getAccessibilityValueText() const;

    static constexpr float kBendSensitivityPx = 150.0f;
    /** How near the pointer must be to a line for it to light up. */
    static constexpr float kHoverLinePx = 6.0f;

    // ---------- the pen (CurveEditorDraw.cpp, CurveDrawGesture.h) ----------
    /** A chosen pen turns presses into strokes: drag a span and the shape replaces only that stretch of the curve.
     *  None (the default) edits points as usual. */
    void setDrawPen(std::optional<DrawShape> pen);
    std::optional<DrawShape> getDrawPen() const noexcept;
    /** The band and cycle count a periodic shape draws with by default. */
    void setDrawBand(float lo, float hi, int cycles);
    bool isDrawing() const noexcept;
    CurveDrawGesture& getDrawGesture() noexcept { return draw_; }
    /** The pen's cursor while a pen is chosen (a periodic shape shows its own icon), else the stock one. */
    juce::MouseCursor getMouseCursor() override;
    void lookAndFeelChanged() override;
    /** A stroke the curve could not take (too many points) says why here. */
    std::function<void(const juce::String& why)> onDrawRefused;
    /** Enter with a pen chosen: the owner applies the pen to the selected stretch (the keyboard route). Returns
     *  whether it took the key. */
    std::function<bool()> onPenApply;
    /** What the gesture asks for: a pixel as a model point (rounded to the grid unless `bypassSnap`), a model point as
     *  a pixel, one grid cell's width (0 without a grid), the curve `wave` as a path, and the one commit. */
    juce::Point<double> drawPointAt(juce::Point<float> at, bool bypassSnap) const;
    juce::Point<float> pixelForDrawPoint(juce::Point<double> point) const;
    double drawCellWidth() const;
    /** While snapping to explicit lines (Notes, Harmonics, Octaves): each line a point can snap to, ascending, and
     *  what one is called ("note", "harmonic", "line"); empty otherwise. A periodic pen puts one peak on each. */
    struct DrawPeaks {
        std::vector<double> x;
        juce::String noun;
    };
    DrawPeaks drawPeaks() const;
    juce::Path drawPreviewPath(const LfoCustomWave& wave) const;
    /** The same curve as pixel points, and a path through any such line (the glide between cycle counts blends two). */
    std::vector<juce::Point<float>> drawPreviewLine(const LfoCustomWave& wave) const;
    static juce::Path drawPreviewPath(const std::vector<juce::Point<float>>& line);
    void commitDrawnCurve(const LfoCustomWave& wave);

    // ---------- corners (CurveEditorCorners.cpp) ----------
    /** Points are corners (squares) or smooth (round): C switches the selected ones and a right-click on a point opens
     *  its menu while onContextMenu is unset. A Free stroke then finds its own corners. Off by default. */
    void setCornersEditable(bool editable);
    bool hasCorners() const noexcept { return corners_; }
    /** One gesture; false when nothing changed (the two end points stay corners). */
    bool setSelectedSmooth(bool smooth);
    bool toggleCorners();
    /** The menu of the cursor point: Corner, Smooth, Type its position..., Delete. */
    juce::PopupMenu makePointMenu();
    /** Opens it at the cursor point (the first point when none is picked). */
    bool showPointMenuForKeyboard();
    /** Opens the small field beside the cursor point that takes "across, up", each -1 to 1. */
    void typePointPosition();

    // ---------- zoom (CurveEditorZoom.cpp, PointZoomView.h) ----------
    /** Cmd+wheel, a pinch and the zoom keys show a part of the x axis. Off by default, and then every wheel and pinch
     *  goes to the component behind. View state only: no undo step, nothing saved. */
    void setZoomEnabled(bool enabled);
    /** What moves the view; null until setZoomEnabled. */
    PointZoomView* getZoomView() const noexcept { return zoom_.get(); }
    PointViewZoom getView() const;
    /** The whole curve again, eased: another curve took the place. */
    void fitView();
    /** The zoom keys as `shortcuts` has them; true when `key` is one. The window asks it before the app does. */
    bool zoomKeyPressed(const juce::KeyPress& key, const ShortcutManager* shortcuts);

    // ---------- mouse ----------
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    // ---------- Component ----------
    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;

    // ---------- keyboard and screen reader (CurveEditorKeyboard.cpp) ----------
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    bool keyStateChanged(bool isKeyDown) override;

    /** Tests: the held-arrow drag (inject host.nowMs/isArrowDown/modifiers, then tick() per frame) and the eased
     *  drawn points. */
    KeyHold& getKeyHoldForTest() noexcept { return keyHold_; }
    KeyedPointTween& getPointTweenForTest() noexcept { return pointTween_; }
    /** Tests: the morph of a restore that changed the number of points (key 0; offset y is the old line's weight). */
    KeyedPointTween& getMorphTweenForTest() noexcept { return morphTween_; }
    /** Tests: the glide of each segment's bend after a restore (key = segment; offset x is the old bend less the new).
     */
    KeyedPointTween& getBendTweenForTest() noexcept { return bendTween_; }
    /** Tests: segment `seg`'s bend as drawn now (the model's, plus the glide's offset). */
    float getDrawnBendForTest(int seg) const { return drawnBend(seg); }
    /** Tests: the curve's line as drawn now, left to right, in pixels. */
    std::vector<juce::Point<float>> getDrawnCurvePointsForTest() const { return drawnCurvePoints(currentGeometry()); }
    juce::Path getDrawnCurvePathForTest() const;
    /** Tests: the morph's factor on dot `node` (1 = fully drawn). */
    float getDotMorphFadeForTest(int node) const { return dotMorphFade(node); }
    /** Tests: how far dot `node` has grown (1 = full size; below 1 only for a dot an add is growing in). */
    float getDotMorphScaleForTest(int node) const { return dotMorphScale(node); }
    /** Tests: where each dot is drawn right now and how opaque (the paint's own position and alpha). */
    struct DrawnDot {
        juce::Point<float> pos;
        float alpha = 1.0f;
    };
    std::vector<DrawnDot> getDrawnDotsForTest() const;
    /** Tests: the radius each dot is drawn with now, and the glide of a size that jumped. */
    std::vector<float> getDrawnDotRadiiForTest() const;
    PointDotSizes& getDotSizesForTest() noexcept { return *dotSizes_; }
    /** A bend handle as drawn now: where, how opaque, and its segment (-1 for one leaving with an old shape). */
    struct DrawnHandle {
        juce::Point<float> at;
        float alpha = 1.0f;
        int segment = -1;
    };
    std::vector<DrawnHandle> getDrawnBendHandlesForTest() const { return drawnBendHandles(currentGeometry()); }
    /** Tests: the bend handles' travel or fade (key 0; offset y is the weight of the old places, 1 -> 0). */
    KeyedPointTween& getHandleTweenForTest() noexcept { return handleTween_; }
    /** Tests: the pixel mapping the editor itself uses for hits and painting right now. */
    CurveEditorGeometry getGeometryForTest() const { return currentGeometry(); }

    /** The plot: the component's bounds less the focus ring's stroke and gap (FocusRing.h focusRingInset), so the ring
     *  frames the whole plot. The grid, its labels, the curve, the dots and the playhead are drawn in it and clipped to
     *  it, and the geometry (so every hit test) maps onto it. */
    juce::Rectangle<float> plotBounds() const;

private:
    static constexpr float kMarkerDotRadius = 4.0f;

    CurveEditorGeometry currentGeometry() const;
    // ---- Zoom (CurveEditorZoom.cpp) ----
    /** Everything held in pixels moves with the view that changed from `before`. */
    void viewChanged(const PointViewZoom& before);
    bool pressHoldsTheView() const;
    /** Pans to dot `index` when it is out of view, unless the pointer is editing. */
    void revealDot(int index, bool glide);
    /** After an undo or redo: to the changed dots, unless one of them shows already. */
    void revealRestored(const CurveModel& before);
    juce::Point<float> heldInView(juce::Point<float> point) const;
    void scrollAtEdge(const juce::MouseEvent& e);
    bool cornerKeyPressed(const juce::KeyPress& key);
    bool showPointMenu(int index, juce::Point<int> screenPosition);
    void movePointTo(int index, juce::Point<double> place);
    /** A dot's radius as it is drawn, what crowding alone leaves of it, and the full size of a picked one. */
    struct DotSize {
        float radius = 0.0f;
        float crowded = 0.0f;
        float active = 0.0f;
    };
    // ---- Dot sizes (CurveEditorPaint.cpp) ----
    std::vector<DotSize> restingDotSizes(const CurveEditorGeometry& geometry) const;
    std::vector<DotSize> drawnDotSizes(const CurveEditorGeometry& geometry) const;
    std::vector<PointDot> dotsAtRest() const;
    /** After a change that happened at once (an add, an undo, a pick, a hover): the sizes it changed glide. */
    void glideDotSizes();
    float bendHandleRoom(const CurveEditorGeometry& geometry, int segment) const;
    void paintPoint(juce::Graphics& g, juce::Point<float> at, float radius, bool square, bool filled) const;
    void beginGesture();
    void endGesture();
    /** Writes the already-snapped target to node `index` honouring its movable flags, keeps the
     *  selection on the node through a Free-mode reorder, and fires the change callbacks. Returns the
     *  node's index afterwards. */
    int applyNodeTarget(int index, juce::Point<double> target, bool pass = false);
    /** The model edit alone (movable flags honoured), returning the node's index afterwards. */
    static int moveNodeInModel(CurveModel& model, int index, juce::Point<double> target, bool pass = false);
    /** Collapses the selection to `index` (-1 clears it). */
    void setSelectedIndex(int index);
    void setSelection(std::vector<int> indices, int cursor, int anchor);
    void selectionChanged();
    /** The movable nodes whose drawn centre lies inside `box`, then the box selection applied
     * (CurveEditorSelection.cpp). */
    std::vector<int> movableNodesInBox(juce::Rectangle<float> box) const;
    void pressBox(const juce::MouseEvent& e);
    void dragBoxTo(juce::Point<float> position);
    void endBox();
    bool isSelected(int index) const;
    int cursorIndex() const noexcept;
    /** Every node a selection key may land on, ascending. */
    std::vector<int> movableIndices() const;
    /** Re-points the selection after node `from` was re-sorted to `to`. */
    void remapSelectionForMove(int from, int to);
    /** The model with the selection moved by (dx, dy), clamped; `changed` lists the nodes that differ. */
    CurveModel modelWithSelectionMoved(double dx, double dy, std::vector<int>& changed) const;
    /** Installs a model from `modelWithSelectionMoved` and fires the change callbacks. */
    void commitSelectionMove(CurveModel moved, const std::vector<int>& changed);
    /** Drags the whole selection so node `index` follows `point`. */
    void dragSelectionTo(int index, juce::Point<float> point, bool bypassSnap);
    /** The move behind nudgeSelectedNode without its gesture bracket: `holdGesture` opens the hold's bracket at the
     *  first real move instead. */
    bool moveSelectionBy(double dx, float dy, bool bypassSnap, bool holdGesture, double easeMs);
    /** True while a key move may pass the neighbour (Option+Shift+arrows); read by a single point's move. */
    bool keyPass_ = false;
    /** Ctrl+Alt+arrows: the selection scaled about its middle in time or level (CurveEditorScale.cpp), one gesture. */
    bool scaleSelection(bool time, int side, bool fine);

    // ---- Keyboard drag (CurveEditorKeyGlide.cpp) ----
    void pressNudge(int keyCode, double dx, double dy, bool fine);
    bool beginKeyDrag(int keyCode, double dx, double dy, bool fine);
    double coveredAlong(KeyAxis axis, double unit) const;
    std::vector<juce::Point<float>> selectionPositions() const;
    juce::Point<float> segmentTweenOffset(int seg, float progress, const CurveModel& shown) const;
    /** The model with every bend as drawn now: itself unless a restore's bend glide is running. */
    CurveModel drawnModel() const;
    float drawnBend(int seg) const;
    std::vector<float> drawnBends() const;
    void glideBendsFrom(const std::vector<float>& before);
    void buildCurvePaths(const CurveEditorGeometry& geometry, juce::Path& curvePath, juce::Path& fillPath) const;
    std::vector<juce::Point<float>> nodePositions() const;
    void glideNodesFrom(const std::vector<juce::Point<float>>& before);
    // ---- Restore morph (CurveEditorRestoreGlide.cpp) ----
    /** After an undo or redo changed the point count: selects the dots it brought back (the cursor on the first), or,
     *  when it only removed dots, the neighbour Delete would have picked. */
    void selectRestoredNodes(const CurveModel& before);
    std::vector<juce::Point<float>> modelCurvePoints(const CurveEditorGeometry& geometry) const;
    std::vector<juce::Point<float>> drawnCurvePoints(const CurveEditorGeometry& geometry) const;
    void morphFrom(std::vector<juce::Point<float>> before);
    /** What an edit that may add or remove points leaves drawn: the line and the bend handles as drawn now (a glide
     *  still running included), taken before the edit, then handed to `glideLineFrom` once the model holds it. */
    struct EditBefore {
        std::vector<juce::Point<float>> line;
        std::vector<DrawnHandle> handles;
    };
    EditBefore drawnBeforeEdit() const;
    /** What an add or delete edit leaves alone while its line eases: the dots that exist both before and after stay
     *  drawn; only `newNode` is new and grows in. */
    struct EditMorph {
        bool dotsStay = false;
        int newNode = -1;
        bool switched = false; ///< another curve took the place: every dot grows in, `leavingDots_` shrink out
    };
    void glideLineFrom(EditBefore before, EditMorph edit);
    /** The bend handles travel from, or fade out at, `before` (the handles drawn before the change); `topology`: the
     *  point count or the mode changed, so no handle keeps its segment. */
    void glideHandlesFrom(std::vector<DrawnHandle> before, bool topology);
    /** Points at `hit`; a crowded bend handle, drawn only while pointed at, fades in or out. */
    void hoverOver(const CurveHitResult& hit);
    /** glideHandlesFrom(before, false) when the edit made a handle appear or vanish; else nothing. */
    void glideHandlesIfTheyChange(std::vector<DrawnHandle> before);
    float handleWeight() const;
    /** The morph an add or a delete would have built, when `after` is `before` with exactly one dot more or less and
     *  every other dot and every other segment's bend is the same; nullopt for any other change (an undo or redo
     *  that rewrites several dots keeps the hide-all morph). */
    static std::optional<EditMorph> singleDotEdit(const CurveModel& before, const CurveModel& after);
    float morphWeight() const;
    /** The factor a dot or a bend handle is drawn with during the line morph: 1 - weight, except for what an add or
     *  delete edit keeps (1). */
    float dotMorphFade(int node) const;
    /** The size factor of a dot during the line morph: an added dot grows from nothing to its full size on the morph's
     *  clock (and fades with it); every other dot, and every dot under Reduce Motion (the line lands, the fade is the
     *  motion), is full size. */
    float dotMorphScale(int node) const;
    std::vector<DrawnHandle> drawnBendHandles(const CurveEditorGeometry& geometry) const;
    void applyKeyDrag(bool tapStep);
    void endKeyDrag();
    double keyDragSpeedFactor() const;

    /** What a copied curve point carries besides its time and level. */
    struct ClipBend {
        float bend = 0.0f;
        bool hasBend = false;
        bool smooth = false;
    };
    using Clip = PointClip<ClipBend>;
    static Clip& clipboard();
    Clip selectionAsClip() const;
    bool insertClip(const Clip& clip, double startX);
    /** Posts a value-changed event when the spoken text differs from the last one handed out. */
    void refreshAccessibilityValue();
    /** One keyboard step along each axis, in model units: a grid cell while snapping, else a fixed
     *  fraction of the visible range / level range. */
    juce::Point<double> keyboardStep() const;
    void updateHover(juce::Point<float> point);
    /** Rounds `point`, already converted to model units via `geometry`, to the grid -- a no-op
     *  (returns `point` unchanged) unless `snapToGrid_` is set and `bypassSnap` is false. */
    juce::Point<double> snapModelPoint(const CurveEditorGeometry& geometry, juce::Point<double> point,
                                       bool bypassSnap) const;

    // CurveEditorPaint.cpp
    struct ThemeColours {
        juce::Colour background;
        juce::Colour grid; ///< snap lines: steps, in-key notes, harmonics n >= 2
        juce::Colour mutedText;
        juce::Colour accent;
        juce::Colour landmark;    ///< the labelled guides and the centre line: clearly brighter than `grid`
        juce::Colour outOfKey;    ///< lines that do not snap: about half the snap lines' alpha
        juce::Colour noteHue;     ///< the hue note lines lean to
        juce::Colour harmonicHue; ///< the hue harmonic lines lean to
        juce::Colour markerDot;   ///< the moving marker's dot: the text colour, so it shows on light themes too
        juce::Colour curve{};     ///< the curve, its fill and its points: `accent` unless Shown names a colour
    };
    juce::Colour gridLineColour(const ThemeColours& colours, GridLine::Tier tier, GridLine::Kind kind) const;
    void paintExplicitXLines(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintGridLabels(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    bool gridHasX() const;
    bool gridHasY() const;
    /** The nearest x a drag or key may land on along the grid, or `x` itself when the x axis does not snap. */
    double snapGridX(double x) const;
    /** With explicit lines that snap: the distance from `x` to the next snapping line on `side` (-1/+1). */
    std::optional<double> explicitLineStep(double x, int side) const;
    ThemeColours resolveThemeColours() const;
    /** The nearest grid or guide line to `point` within kHoverLinePx, or none. */
    struct LineHit {
        bool vertical = true;
        float pixel = 0.0f;
        juce::String name;
        bool operator==(const LineHit& o) const { return vertical == o.vertical && pixel == o.pixel && name == o.name; }
    };
    std::optional<LineHit> lineNear(const CurveEditorGeometry& geometry, juce::Point<float> point) const;
    std::optional<LineHit> highlightedLine(const CurveEditorGeometry& geometry) const;
    void paintLineHighlight(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintGrid(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintGridLines(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    /** How strongly each explicit line shows, 0..1: at fit 1, or 0 where it would crowd another; zoomed in, those ease
     * in as they get room. */
    std::vector<float> explicitLineStrengths(const CurveEditorGeometry& geometry) const;
    std::vector<size_t> explicitLabels(const juce::Font& font, const std::function<float(double)>& pixelFor,
                                       float right) const;
    /** Where model time `x` is drawn when the view is fit. */
    static float fitPixel(const CurveEditorGeometry& geometry, double x);
    void paintFinerGridLines(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintFineGuides(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    /** The x of every vertical grid line, in model units. */
    std::vector<double> gridXPositions() const;
    void paintCurve(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintHandles(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintPlayheadMarker(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;

    CurveModel model_;
    CurveGeometryConfig geometryConfig_;
    std::function<juce::String(double)> timeLabelFormatter_ = &CurveEditorGeometry::defaultTimeLabel;

    std::optional<CurveGrid> grid_;
    std::optional<AxisGuides> guides_;
    bool guidesVisible_ = true;
    std::optional<juce::Point<float>> pointer_; ///< where the mouse is over the editor, for the line highlight
    BackdropPainter backdrop_;
    bool snapToGrid_ = false;
    float fillBaselineLevel_ = 0.0f;

    std::optional<CurvePlayhead> playhead_;
    // ---- One curve of several ----
    /** Ends any press, box or hover and clears the selection: the indices name other points now. */
    void dropPointState();
    void switchTo(CurveModel model);
    /** How far each dot is drawn from its node so that it rides the gliding line; empty when none is. */
    std::vector<juce::Point<float>> dotRideOffsets(const CurveEditorGeometry& geometry) const;
    float rideOffsetAt(const CurveEditorGeometry& geometry, float x) const;
    void paintLeavingDots(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintLeavingLine(juce::Graphics& g) const;
    void paintReferenceLine(juce::Graphics& g, const CurveEditorGeometry& geometry, const ThemeColours& colours) const;
    void paintReadOnlyHint(juce::Graphics& g) const;
    void pressReadOnly(const juce::MouseEvent& e);
    bool refuseKeyWhenReadOnly(const juce::KeyPress& key);
    juce::Colour restingCurveColour() const;
    juce::Point<float> markerDotAt(const CurveEditorGeometry& geometry) const;
    void updateMarkerFades(bool glide);

    std::function<juce::Colour()> curveColour_;
    std::unique_ptr<KeyedTween<TweenColour>> colourTween_; // a KeyedColourTween
    int colourDragSeen_ = -1;                              // ColourPick::draggedSince()
    bool readOnly_ = false;
    juce::String readOnlyHint_;
    ShownFade readOnlyFade_{*this}; ///< 1 on a read-only curve: its fill is paler
    std::unique_ptr<FadeAmount> hintFade_;
    int hintToken_ = 0;
    struct LeavingDot {
        juce::Point<float> at; ///< as drawn when the switch began
        float radius = 0.0f;
        bool square = false; ///< a corner of a setCornersEditable curve
    };
    std::vector<LeavingDot> leavingDots_;
    juce::Colour leavingColour_;
    std::optional<CurveModel> reference_; ///< kept while it fades out
    bool referenceShown_ = false;
    ShownFade referenceFade_{*this};
    bool markerDotAllowed_ = true;

    void initMarkerStyle();
    void curveMarkerStyleChanged() override; ///< Cross-fades to the new marker style (CurveEditorMarker.cpp).
    ShownFade markerDotFade_{*this};
    ShownFade markerLineFade_{*this};

    enum class DragKind { None, Node, Bend };
    int insertPointAt(juce::Point<float> point, bool bypassSnap);
    bool addPointOnPress(const juce::MouseEvent& e); ///< True when this press added a point and holds it.
    std::unique_ptr<DoubleClickPress> doubleClick_;

    DragKind dragKind_ = DragKind::None;
    int dragIndex_ = -1;
    juce::Point<float> lastDragPos_;
    bool gestureActive_ = false;

    /** Frozen visible-range snapshot for the duration of a node drag started via the real mouse
     *  path (set in `mouseDown` on a Node hit, cleared in `mouseUp`). Without this, `currentGeometry()`
     *  would recompute the visible range off the model's just-edited total duration on every
     *  `mouseDrag`, rescaling the mapping under the cursor mid-gesture (a runaway feedback loop
     *  when dragging the last node near the view's edge). Bend drags never set this -- they don't
     *  move x, so there's nothing to freeze against. Not used by `dragNodeTo` called directly
     *  (outside a real mouse gesture), which keeps its original always-auto-fit behaviour. */
    std::optional<double> dragFrozenRange_;

    CurveHitKind hoveredKind_ = CurveHitKind::None;
    int hoveredIndex_ = -1;
    /** The curve's answers where the shared key map leaves room (docs/control/point-editing.md). */
    static constexpr PointSelectionRules kSelectionRules{PointSelectionRules::FirstStep::firstPoint, false,
                                                         PointSelectionRules::Extend::rangeFromAnchor,
                                                         PointSelectionRules::SelectAllCursor::keepSelectedElseLast};
    PointSelectionModel<int> selection_;
    int topNode_ = -1; // the last cursor point: it stays on top after a deselect
    PointBoxSelect<int> boxSelect_{*this};
    /** A press on an already-selected point settles on release when no drag followed: -1 none. */
    int pendingToggleIndex_ = -1;
    int pendingCollapseIndex_ = -1;
    juce::String announcedValueText_;
    std::unique_ptr<juce::Component> stateProbe_; // answers test-mode getState (CurveEditorStateProbe.cpp)

    CurveDrawGesture draw_{*this};
    std::optional<juce::String> tooltipBeforePen_;
    bool corners_ = false;
    std::unique_ptr<PointValueField> positionField_; ///< "Type its position...", made when first opened.
    std::unique_ptr<LaneToolCursors> penCursors_;
    std::unique_ptr<juce::Component> cursorProbe_; // answers test mode's getState: the cursor and the pen
    KeyedPointTween pointTween_{*this};
    std::unique_ptr<PointDotSizes> dotSizes_;
    std::unique_ptr<PointZoomView> zoom_;
    double boxPressPlace_ = 0.0; ///< Where a box was pressed, on the 0..1 axis.
    KeyedPointTween morphTween_{*this};
    KeyedPointTween bendTween_{*this}; ///< Per segment (key = index): x holds the drawn bend's lag behind the model's.
    EditMorph editMorph_;              ///< Set by an add or delete edit; empty for an undo or redo morph.
    std::vector<juce::Point<float>> morphFrom_; ///< The line as drawn when the morph began, left to right.
    KeyedPointTween handleTween_{*this};        ///< Key 0: offset y runs 1 -> 0 while bend handles travel or fade.
    std::vector<DrawnHandle> handlesBefore_;    ///< The handles drawn when the handles' glide began.
    bool handleTopology_ = false;               ///< That glide changed the point count or the mode.
    KeyHold keyHold_{*this};
    struct KeyDrag {
        juce::Point<double> start; // the cursor point when the hold began
        juce::Point<double> unit;  // one step along each axis: the tap, and the snapped quantum
        bool snapped = false;
        bool snapsTime = false;  // snapped, and the grid snaps across
        bool snapsLevel = false; // snapped, and the grid snaps up and down
        bool gestureOpen = false;
        double lastStepMs = 0.0; // the hold clock at the last snapped step (or the press)
    } keyDrag_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CurveEditorComponent)
};

} // namespace synth::ui
