#pragma once

#include "MidiRemote/RemoteEngine/RemoteEvent.h"
#include "MidiRemote/RemoteModel.h"
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/ReorderDrag/ReorderFramePump.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/MidiRemote/ControllerSurface/ControllerSurfaceCell.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace synth::ui {
template <typename T>
class KeyedTween;
using KeyedRectTween = KeyedTween<juce::Rectangle<float>>;
} // namespace synth::ui
class CanvasEdgeScroller; // UI/Graph/CanvasEdgeScroll/CanvasEdgeScroller.h (the edge scroll's clock)

// ControllerSurfaceComponent.h (docs/control/midi-remote-ui.md#surface-centre): the MIDI Remote
// panel's centre region -- the selected controller's controls drawn on a 56 px grid
// (Control::layout {col,row}, snapped). The toolbar row above it is ControllerSurfaceToolbar; this
// component owns only the grid itself. Multi-select (plain/shift/cmd click, a marquee drag over
// empty grid space) and group move/delete -- selection, marquee and group-drag are each their own
// concern unit (ControllerSurfaceSelection.cpp, ControllerSurfaceMarquee.cpp,
// ControllerSurfaceGroupDrag.cpp); this header only declares them. Pan/zoom
// (ControllerSurfaceView.cpp) makes an overflowing grid navigable, mirroring GraphEditor's canvas
// -- the cells live on a `Content` child carrying the view's AffineTransform, never on this
// component directly, so every position cell code already computes (grid math, marquee hit-testing,
// drag deltas) stays in that untransformed content-local space for free.
namespace synth::ui {

class ControllerSurfaceComponent : public juce::Component {
public:
    struct CellModel {
        synth::Control control;
        juce::String assignmentLabel; // "Filter . Cutoff" / "Play" / "-" / "(missing module)"
        bool isWarning = false;       // orphaned target -> warning-colour label
        bool isMapped = false;        // paints the MIDI badge
        float initialValue = 0.0f;    // 0..1, same domain as noteActivity(); 0 for unmapped/orphaned/action targets
        std::optional<ControllerCellLook> look; // a control with a job of its own
        juce::String valueText;                 // its value in words, for a screen reader
    };

    /** What a row of controls does, written to the right of it. */
    struct RowName {
        juce::String name;  // "Pan"
        juce::String place; // "Send 1 of 2"
        std::vector<juce::String> controlIds;
        juce::Rectangle<int> area; // set by the surface; empty = no room, not drawn

        bool operator==(const RowName&) const = default;
    };

    /** One control's final grid position after a committed group (or single) move. */
    struct MovedCell {
        juce::String controlId;
        int col = 0;
        int row = 0;
    };

    ControllerSurfaceComponent();
    ~ControllerSurfaceComponent() override;

    /** Rebuilds the grid for a newly-selected profile (or clears it for an empty `profileId` --
     *  no controller selected). Structural only: call on profile switch, or when the shown
     *  profile's own control set/assignments change -- never on the activity tick. The current
     *  selection survives the rebuild, minus any id no longer present. Where only the jobs of the same controls
     *  changed, the cells stay and their labels and values move to the new ones. */
    void setControls(const juce::String& profileId, const std::vector<CellModel>& cells);
    /** After setControls. A row whose controls no longer sit side by side is not named. */
    void setRowNames(std::vector<RowName> rows);
    /** An automatic control's live value or lit state; a jump glides. A no-op for a control that is not shown. */
    void setJobValue(const juce::String& controlId, float value, const juce::String& valueText);

    /** Replaces the empty-grid text ("No controller selected"); the next setControls resets it. */
    void setEmptyMessage(const juce::String& text);
    const juce::String& getEmptyMessage() const noexcept { return emptyMessage_; }

    const juce::String& getProfileId() const noexcept { return profileId_; }

    /** MidiRemotePanelComponent::refreshActivity()'s per-control fan-out. A no-op if `controlId`
     *  isn't on the currently shown grid -- the caller doesn't filter first. */
    void noteActivity(const juce::String& controlId, synth::midi::RemoteEventKind kind, float value);

    /** (Detect) The control that should be pulsing (empty = none). Survives setControls():
     *  the pulse is re-applied to the rebuilt cell, since every detected control persists the
     *  profile and so rebuilds the grid. */
    void setDetectPulseControlId(const juce::String& controlId);
    /** Lights an existing control's cell briefly (Detect: "an existing control's cell lights instead"). */
    void flashControl(const juce::String& controlId);
    /** Advances pulse/flash repaints; call from the panel's gated activity tick. */
    void tickDetectHighlights();
    bool isControlPulsingForTest(const juce::String& controlId) const;

    /** Replaces the whole selection with exactly `controlId` (or clears it, if empty) -- the
     *  legacy single-select setter every non-multi-select caller (Detect, Assign, a profile
     *  switch) still uses. */
    void setSelectedControlId(const juce::String& controlId);
    /** Replaces the whole selection with `ids` (silently dropping any id not currently on
     *  the grid) -- the panel's own post-move/-delete restore call. */
    void setSelectedControlIds(const std::vector<juce::String>& ids);
    /** The single selected control, or empty if none or more than one is selected. */
    juce::String getSelectedControlId() const noexcept {
        return selectedIds_.size() == 1 ? selectedIds_.front() : juce::String();
    }
    /** Every currently selected control id, in click/marquee order. */
    const std::vector<juce::String>& getSelectedControlIds() const noexcept { return selectedIds_; }

    /** Test seam: the widget's current displayed value (0..1) for `controlId`, or -1.0f if
     *  no cell with that id is currently shown. */
    float getCellValueForTest(const juce::String& controlId) const;
    const std::vector<RowName>& getRowNamesForTest() const noexcept { return rowNames_; }
    /** Test seams for the label fade and the value glide (ControllerSurfaceJobs.cpp): let them run off screen, and
     *  step both to `ms` after their first frame. */
    void setJobMotionOffScreenForTest(bool on) noexcept { jobMotionOffScreen_ = on; }
    void stepJobMotionForTest(double ms);
    bool isJobMotionRunningForTest() const noexcept { return labelFade_.isRunning() || valueGlide_.isRunning(); }
    const ControllerSurfaceCell* findCellForTest(const juce::String& controlId) const;
    /** Non-const overload for a test driving a real mouseDown/mouseDrag/mouseUp on the cell found. */
    ControllerSurfaceCell* findCellForTest(const juce::String& controlId);
    /** Test seams for the grow-in / shrink-away of controls added to or removed from the shown controller
     *  (ControllerSurfaceMotion.cpp): the leaving pictures on the grid, and a hand-stepped frame (t 0..1;
     *  1 lands everything, as the end of the motion does). */
    int getShrinkGhostCountForTest() const noexcept { return ghosts_.size(); }
    void stepMotionForTest(float t);
    /** Test seams for the glide of a cell whose grid place changed (an undo or redo of a move): whether it runs, a
     * cell's drawn rectangle (bounds plus the glide's offset) and opacity, and the tween's clock (absolute ms). */
    bool isMoveGlidingForTest() const noexcept;
    juce::Rectangle<float> drawnCellBoundsForTest(const juce::String& controlId) const;
    float drawnCellAlphaForTest(const juce::String& controlId) const;
    void stepMoveGlideForTest(double ms);
    void forceMoveGlideAnimateForTest(bool force) noexcept;
    /** The component that owns the glide and is repainted by it (the cells' parent). */
    juce::Component& getMoveGlideOwnerForTest() noexcept { return content_; }
    /** Test seam: whether a marquee drag is currently being painted. */
    bool isMarqueeActiveForTest() const noexcept { return marqueeActive_; }
    /** Test seams for the edge scroll (ControllerSurfaceEdgeScroll.cpp): one tick of its timer, as if the button were
     *  still held, and whether a drag has it armed. */
    void tickEdgeScrollForTest();
    bool isEdgeScrollActiveForTest() const noexcept;

    /** Fired on every selection change (click, shift/cmd-click, marquee, Esc, a click on
     *  empty grid space) with the new full id set -- the panel's one hook for keeping its own
     *  mirrored selection and the inspector in step. */
    std::function<void(const std::vector<juce::String>& ids)> onSelectionChanged;
    /** A drag landed on new grid cell(s), already clamped to the grid's top-left bound as a block.
     *  Never fired at all if the (clamped) move would land any selected control on a cell an
     *  UNselected control already occupies -- the whole gesture is refused and every cell springs
     *  back to its pre-drag position. One entry per moved control, whether the drag started from a
     *  lone selection or a multi-selection -- the caller writes every entry back onto the profile
     *  and commits ONE updateProfile() call, then calls setControls() again to reflect it (same
     *  deferral contract the single-control version always had). */
    std::function<void(const std::vector<MovedCell>& moves)> onControlsMoved;
    /** Delete/Backspace while 1+ cells are selected -- this component itself grabs keyboard focus
     *  on selection and owns keyPressed, rather than each cell separately competing for focus. */
    std::function<void(const std::vector<juce::String>& controlIds)> onDeleteControlsRequested;

    void resized() override;
    void paint(juce::Graphics& g) override;
    /** The keyboard-focus ring, over the cells that fill the surface edge to edge. */
    void paintOverChildren(juce::Graphics& g) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    /** Plain wheel/trackpad-scroll pans (so an overflowing grid is navigable without a
     *  drag); Cmd+wheel zooms, anchored at the cursor. */
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    /** Trackpad pinch zooms, anchored at the pinch point. */
    void mouseMagnify(const juce::MouseEvent& event, float scaleFactor) override;

    /** The content-space rectangle currently visible through this component's bounds, at
     *  the current pan/zoom -- the inverse of the view transform applied to getLocalBounds(). */
    juce::Rectangle<float> getVisibleContentRect() const noexcept;
    float getZoomLevelForTest() const noexcept { return zoomLevel_; }
    juce::Point<float> getPanOffsetForTest() const noexcept { return panOffset_; }

    // ---- Following Detect (ControllerSurfaceFollow.cpp) --------------------------------------------
    /** Turning it on makes revealControl() pan again, after a hand pan or zoom stopped it. */
    void setViewFollow(bool follow);
    bool isFollowingView() const noexcept { return following_; }
    /** Glides the view just far enough to show `controlId`'s cell; a no-op when it is already in view, when
     *  the cell is not on the grid, or once the user has moved the view by hand. */
    void revealControl(const juce::String& controlId);
    /** The same glide whether or not Detect is followed: for a control the keyboard went to. */
    void bringIntoView(const juce::String& controlId);
    bool isFollowGlidingForTest() const noexcept { return followGlide_.isRunning(); }
    void completeFollowGlideForTest() { followGlide_.completeForTest(); }

    static constexpr int kCellSize = ControllerSurfaceCell::kCellSize;
    static constexpr int kCellMargin = ControllerSurfaceCell::kCellMargin;
    /** Zoom clamp, same shape as GraphEditor's own -- a control-surface grid never needs
     *  GraphEditor's full [0.1, 2.0] range (a cell below ~0.4x is illegible; above 2x is rarely
     *  useful for a fixed 56 px grid). */
    static constexpr float kMinZoom = 0.4f;
    static constexpr float kMaxZoom = 2.0f;
    /** The content's fixed size (content-local px): panning never runs out of room on any controller. */
    static constexpr int kContentExtent = 6000;

private:
    // ---- Selection (ControllerSurfaceSelection.cpp) -----------
    void setSelectionInternal(std::vector<juce::String> ids, bool notify = true);
    void handleCellSelected(const juce::String& controlId, const juce::ModifierKeys& mods);

    bool stepSelection(const juce::KeyPress& key);

    // ---- The jobs of the controls (ControllerSurfaceJobs.cpp) -----------
    bool updateJobsInPlace(const juce::String& profileId, const std::vector<CellModel>& models);
    bool jobMotionRuns() const;
    void startLabelFade();
    void startValueGlide();
    void paintRowNames(juce::Graphics& g) const;
    void repaintRowNames();

    // ---- Controls growing in / shrinking away (ControllerSurfaceMotion.cpp) ----
    struct Departure {
        juce::Image image;
        juce::Rectangle<int> bounds;
        synth::ui::control_motion::Axis axis = synth::ui::control_motion::Axis::both;
    };
    /** Before a same-profile rebuild: a picture of every cell whose id is not in `keep`. */
    std::vector<Departure> pictureDepartures(const std::vector<CellModel>& keep) const;
    /** After the rebuild: the departures shrink away and the cells whose id is not in `previousIds` grow in. */
    void startCellMotion(std::vector<Departure> departures, const std::vector<juce::String>& previousIds, bool animate);
    void applyMotionFrame(double nowMs);
    /** A cell's opacity and transform: its entrance (if it is still arriving) and its move glide together. */
    void poseCell(ControllerSurfaceCell& cell);
    void landMotion();
    /** Where each existing cell is drawn now (its bounds plus its glide's offset), by control id. */
    using DrawnRects = std::map<juce::String, juce::Rectangle<float>>;
    DrawnRects drawnCellRects() const;
    /** After the rebuild: every cell that stayed but sits on another grid place glides from where it was drawn. */
    void startMoveGlide(const DrawnRects& before, bool animate);
    void applyMoveGlide();

    // ---- Marquee / pan (ControllerSurfaceMarquee.cpp) ----
    std::vector<juce::String> collectMarqueeHits() const;

    // ---- Edge scroll (ControllerSurfaceEdgeScroll.cpp) -----------
    // A marquee or a cell drag held at the edge of the surface pans it, and the box or the cell keeps
    // tracking the still pointer (docs/layout/layout.md, "Every drag follows the view").
    void noteEdgePointer(const juce::MouseEvent& event);
    void beginMarqueeEdgeScroll();
    void beginCellEdgeScroll(ControllerSurfaceCell& cell);
    juce::Point<int> keepCellPointerInView(const ControllerSurfaceCell& cell, juce::Point<int> pointer) const;
    void endEdgeScroll();
    bool stopEdgeScrollForEscape();
    CanvasEdgeScroller& edgeScroller();
    bool panByForEdgeScroll(juce::Point<float> delta);

    // ---- Group drag (ControllerSurfaceGroupDrag.cpp) -----------
    void handleCellDragged(const juce::String& controlId, int deltaCol, int deltaRow);
    void handleCellDragEnded(const juce::String& controlId);
    ControllerSurfaceCell* findMutableCell(const juce::String& controlId);
    std::vector<juce::String> dragGroupFor(const juce::String& controlId) const;
    static void moveCellToLayout(ControllerSurfaceCell& cell, int col, int row);

    // ---- Pan/zoom (ControllerSurfaceView.cpp) -----------
    // The cells' real parent: carries the view's AffineTransform (scale then translate) so every
    // child stays in one untransformed content-local coordinate space regardless of pan/zoom.
    class Content : public juce::Component {
    public:
        explicit Content(ControllerSurfaceComponent& owner);
        void paint(juce::Graphics& g) override;
        void paintOverChildren(juce::Graphics& g) override;

    private:
        ControllerSurfaceComponent& owner_;
    };

    void updateTransform();
    /** A pan or zoom the user made: stop following Detect. */
    void noteUserMovedView();
    void applyZoom(float newZoomLevel, juce::Point<float> screenAnchor);
    void restoreOrResetView(const juce::String& newProfileId);

    class StateProbe;
    Content content_;
    juce::String profileId_;
    juce::String emptyMessage_; // empty = the default text
    std::vector<juce::String> selectedIds_;
    juce::String pulseControlId_;
    double pulseSinceMs_ = 0.0;
    juce::OwnedArray<ControllerSurfaceCell> cells_;
    juce::OwnedArray<synth::ui::control_motion::ShrinkGhost> ghosts_;
    struct Arrival {
        double startMs = 0.0;
        float progress = 0.0f; // 0..1
    };
    // By control id, so an entrance survives the rebuild that replaces its cell.
    std::map<juce::String, Arrival> arrivals_;
    std::vector<double> ghostStartMs_; // parallel to ghosts_
    std::unique_ptr<StateProbe> stateProbe_;
    std::unique_ptr<KeyedRectTween> moveTween_;
    std::set<std::int64_t> movingKeys_; // cells whose transform and opacity the move glide has set
    synth::ui::ReorderFramePump motionPump_{*this};
    double motionStartMs_ = 0.0; // the newest arrival or departure
    bool motionReduced_ = false;

    // Following Detect (ControllerSurfaceFollow.cpp).
    bool following_ = false;
    juce::VBlankAnimatorUpdater followVblank_{this};
    synth::ui::AnimationDriver followGlide_;

    // The jobs' motion (ControllerSurfaceJobs.cpp), on followVblank_ too.
    std::vector<RowName> rowNames_;
    std::vector<RowName> leavingRowNames_; // fading out while rowNamesMix_ < 1
    float rowNamesMix_ = 1.0f;
    float rowNamesMixFrom_ = 1.0f;
    synth::ui::AnimationDriver labelFade_;
    synth::ui::AnimationDriver valueGlide_;
    bool jobMotionOffScreen_ = false; // test seam

    // Marquee drag state (ControllerSurfaceMarquee.cpp), in content-local (canvas) coordinates so
    // it survives pan/zoom: a Shift-press on empty grid space that turns into a drag once the
    // pointer actually moves, mirroring ControllerSurfaceCell's own click-vs-drag debounce. A plain
    // (non-Shift) press on empty space is pan or a deselect-click instead -- see pendingEmptyClick_.
    juce::Point<int> marqueeAnchor_;
    juce::Rectangle<int> marqueeRect_;
    bool marqueeActive_ = false;
    bool marqueeArmed_ = false; // Shift was down at mouseDown -- this gesture can only ever be a marquee
    bool marqueeAdditive_ = false;

    // Pan state (ControllerSurfaceMarquee.cpp): a plain press on empty space is pan-or-click,
    // decided at mouseUp by whether any drag actually moved the view (pendingEmptyClick_ latches
    // false on the first pan step) -- mirrors GraphEditor::pendingEmptyCanvasClick.
    bool pendingEmptyClick_ = false;
    juce::Point<float> lastPanMouse_;

    // View transform (ControllerSurfaceView.cpp): screen = content * zoomLevel_ + panOffset_.
    juce::Point<float> panOffset_;
    float zoomLevel_ = 1.0f;
    // Trivial in-memory (session-only, never written to disk) view-per-controller memory
    // -- switching back to a profile already visited this session restores the pan/zoom it was
    // left at, keyed by profileId. Deliberately not part of ControllerProfile/persisted state: see
    // this member's use in restoreOrResetView()'s own comment.
    std::map<juce::String, std::pair<juce::Point<float>, float>> savedViewByProfileId_;

    // Live group-drag state (ControllerSurfaceGroupDrag.cpp): the last delta reported by whichever
    // cell has mouse capture for the gesture, read back by handleCellDragEnded() (a cell's own
    // onDragEnded carries no arguments).
    juce::String liveDragOriginId_; // the drag-owning cell -- a stale delta from a previous
                                    // gesture must never be replayed for a new one
    int liveDragDeltaCol_ = 0;
    int liveDragDeltaRow_ = 0;

    // Edge scroll (ControllerSurfaceEdgeScroll.cpp): the pointer is the last one a drag reported, in this component's
    // own space (it never moves, so it stays true however far the content pans), not the OS cursor, which test-mode
    // input never moves.
    std::unique_ptr<CanvasEdgeScroller> edgeScroll_;
    bool edgeScrollStoppedByEscape_ = false; // Esc stopped this gesture's pan: it stays stopped until the release
    juce::Point<float> edgePointer_;
    juce::Point<int> edgePress_; // where the drag's press landed, this component's coordinates
    bool edgeTickForTest_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControllerSurfaceComponent)
};

} // namespace synth::ui
