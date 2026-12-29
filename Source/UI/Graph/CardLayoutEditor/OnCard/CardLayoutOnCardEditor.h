#pragma once

#include "CardLayoutAddPanel.h"
#include "CardLayoutControlPanel.h"
#include "CardLayoutDropChip.h"
#include "CardLayoutEditBar.h"
#include "CardLayoutGroupHandle.h"
#include "CardLayoutHideZone.h"
#include "CardLayoutOutline.h"
#include "OnCardCells.h"
#include "OnCardGroupMove.h"
#include "OnCardLayoutMath.h"
#include "OnCardLayoutSource.h"
#include "OnCardSurface.h"
#include "UI/Graph/CardBody/CardBodyRaise.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/NeighbourPreview/NeighbourPreview.h"
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/NonModalLabel.h"
#include "UI/Layout/ReorderDrag/ReorderCancelKey.h"
#include "UI/Layout/ReorderDrag/ReorderDragSession.h"
#include "UI/Layout/ReorderDrag/ReorderFramePump.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

class AppUndoManager;
class GraphEditor;
class ModuleComponent;
class ShortcutManager;

namespace synth::cardbody {
struct LaneGridView;
struct LaneCellView;
struct LanePreview;
} // namespace synth::cardbody

namespace synth::ui {

class CardLayoutHeaderPanel;
class EdgeResizeHandle;

/**
 * "Edit Layout" on a module card (docs/layout/module-card-layout.md#editing-a-layout): the card itself
 * is the editor. A transparent overlay over the card, a child of the card's own parent, gives every
 * control a dashed outline with a grip to drag it anywhere in its group (guides, a dropped control
 * pushes the one under it aside) and arrow keys to nudge it. Each drop or settled nudge writes the
 * node's layout through a BuiltInCardLayoutSource, which rebuilds the card; the overlay then re-syncs
 * to the new card, so it holds the GraphEditor and the node id and never the card it covers. Done
 * keeps the result, Cancel or Esc restores the layout the card opened with. Every write is its own undo
 * step, recorded by the source as it is made, so Cmd+Z steps back one change at a time (the keys reach the
 * app, and the overlay re-syncs to the card the restore rebuilds); Cancel is one more step, which brings the
 * cancelled edits back. The bar's Preset and Apply to menus, and the "+ Add control"
 * strip the overlay adds under the card, are the other things it hosts; on an ADSR card the strip also holds the
 * "Controls" switch (Shared or Separate), which rewrites the stages' group; the card's own Sync switch
 * stays usable and picks the look being edited, and ending the session puts it back as it was. A titled group's
 * title row is its handle (CardLayoutGroupHandle): dragging it, or Alt+Up and Alt+Down on it, moves the whole group
 * among the card's groups as one write, and a double-click, Return or its menu's Rename edits the title in place.
 */
class CardLayoutOnCardEditor final
    : public juce::Component
    , private juce::ComponentListener
    , private juce::AsyncUpdater
    , private juce::Timer {
public:
    /** The "+ Add control" row: the overlay reaches this far past the card's bottom. */
    static constexpr int kAddStripHeight = 30;
    /** The overlay reaches this far above the card's top, where the edit bar floats. Card pixels are overlay
     *  pixels less `cardOffset()`: cells, guides, slots and drags are all card pixels. */
    static constexpr int kTabRoom = CardLayoutEditTab::kRoom;
    static juce::Point<int> cardOffset() noexcept { return {0, kTabRoom}; }
    static constexpr int kTimeTempoWidth = 120;
    /** A nudge written by keys waits this long after the last key, so a held arrow is one write. */
    static constexpr int kNudgeSettleMs = 250;

    /** Opens an editor over node `nodeId`'s card and adds it to the card's parent; null when the card
     *  is not drawn from layout data. `shortcuts` may be null (the default keys apply). */
    static std::unique_ptr<CardLayoutOnCardEditor> open(GraphEditor& editor, ::AppUndoManager* undo,
                                                        juce::AudioProcessorGraph::NodeID nodeId,
                                                        const ShortcutManager* shortcuts);
    /** The same over whatever card `source` names (a folded macro's face); null when it has no body to outline. */
    static std::unique_ptr<CardLayoutOnCardEditor> openOver(GraphEditor& editor, ::AppUndoManager* undo,
                                                            std::unique_ptr<OnCardLayoutSource> source,
                                                            const ShortcutManager* shortcuts);
    /** The card's body was rebuilt without the card going (a macro's face): re-sync once the dust settles. */
    void cardBodyRebuilt();
    ~CardLayoutOnCardEditor() override;

    /** Runs once the session has ended and the overlay is off the canvas, for the owner to destroy it. */
    std::function<void()> onClosed;
    /** Told when a control's options are asked for (Return, double-click, right-click), as the panel opens. */
    std::function<void(const juce::String& paramId)> onControlOptions;

    /** Keeps the layout and ends the session. */
    void done();
    /** Restores the layout the card opened with and ends the session. */
    void cancel();
    bool isClosed() const noexcept { return closed_; }

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    /** The card's own Sync switch stays reachable under the overlay: the mouse passes through its cell. */
    bool hitTest(int x, int y) override;

    /** Test seam: takes each control panel instead of a call-out, as ModuleComponent's launcher takes the
     *  editor. The panel is the test's to keep; the editor only points at it while it is open. */
    static void setControlPanelLauncherForTest(std::function<void(std::unique_ptr<juce::Component>)> launcher);

    // ---- Test seams: read back or drive the real state -------------------------------------------
    int getOutlineCountForTest() const { return outlines_.size(); }
    CardLayoutOutline* getOutlineForTest(const juce::String& paramId) const;
    /** The control's cell on the card now (card pixels); empty when it has none. */
    juce::Rectangle<int> getCellRectForTest(const juce::String& paramId) const;
    std::map<juce::String, std::pair<juce::Rectangle<int>, int>> getChromeRectsForTest() const;
    /** The open control panel, or null once it is closed. */
    CardLayoutControlPanel* getControlPanelForTest() const { return panel_.getComponent(); }
    CardLayoutEditBar& getEditBarForTest() noexcept { return editBar_; }
    CardLayoutEditTab& getEditTabForTest() noexcept { return editTab_; }
    /** The entrance as on screen; with setForceAnimateForTest, stepFadeForTest drives it. */
    void playEntranceForTest() { playEntrance(); }
    /** Puts the overlay's fade (and the bar's rise) at `elapsedMs`; nothing when none runs. */
    void stepFadeForTest(double elapsedMs) {
        if (auto frame = fadeFrame_)
            frame(elapsedMs);
    }
    juce::TextButton& getAddButtonForTest() noexcept { return addControl_; }
    CardSegmentedSwitch& getTimeTempoSwitchForTest() noexcept { return timeTempo_; }
    /** The open Header panel, or null once it is closed. */
    CardLayoutHeaderPanel* getHeaderPanelForTest() const;
    /** The open Add control panel, or null once it is closed. */
    CardLayoutAddPanel* getAddPanelForTest() const { return addPanel_.getComponent(); }
    /** The Apply to and Preset menus as the bar's buttons would show them. */
    juce::PopupMenu buildApplyToMenuForTest() const { return buildApplyToMenu(); }
    juce::PopupMenu buildPresetMenuForTest() const { return buildPresetMenu(); }
    bool isApplyToAllForTest() const noexcept { return applyToAll_; }
    /** What the Save as window does once a name is typed. */
    void savePresetForTest(const juce::String& name) { savePreset(name); }
    /** The control's cell as the Add drag's ghost shows it now (overlay pixels); empty with no add drag. */
    juce::Rectangle<int> getAddGhostForTest() const noexcept { return addDrag_.ghost; }
    /** The control's home rect (where a push-free layout would put it); empty when it has none. */
    juce::Rectangle<int> getHomeRectForTest(const juce::String& paramId) const;
    CardLayoutGroupHandle* getGroupHandleForTest(const juce::String& sectionId) const;
    int getGroupHandleCountForTest() const { return groupHandles_.size(); }
    /** The open inline title editor's label (hidden unless a rename is running). */
    NonModalLabel& getRenameLabelForTest() noexcept { return renameLabel_; }
    /** Where a drop now would put each group of the dragged one's run, by section id (the plan the commit writes). */
    std::vector<std::pair<juce::String, int>> getGroupDropPlanForTest() const;
    /** The group's block now: its title row down to its last row (card pixels); empty when it has none. */
    juce::Rectangle<int> getGroupBlockForTest(const juce::String& sectionId) const;
    /** Esc as a group drag in progress sees it; false when no group drag is live. */
    bool sendEscapeToGroupDragForTest() { return groupSession_.sendEscapeForTest(); }
    bool isDraggingGroupForTest() const noexcept { return groupDrag_.pressed && groupSession_.isReordering(); }
    const std::vector<oncard::Guide>& getGuidesForTest() const noexcept { return guides_; }
    bool isDraggingForTest() const noexcept { return drag_.moving; }
    /** The pointer is below the card mid-drag, so a release hides the control. */
    bool isHidingDragForTest() const noexcept { return drag_.hiding; }
    /** The "Drop to hide" area under the card, and how visible it is now (0 when no drag is live). */
    const CardLayoutHideZone& getHideZoneForTest() const noexcept { return hideZone_; }
    /** The group (plan section) washed as the drop target now, or -1 when none is. */
    int getDropSectionForTest() const noexcept { return dropSection_; }
    /** Where a drop would land now: the dashed slot the target group has opened (overlay pixels); empty when no drag is
     *  live or the pointer is below the card (then only the hide area is lit). */
    juce::Rectangle<int> getDropSlotForTest() const noexcept { return slot_; }
    /** The dashed landing frame as painted (card pixels). */
    juce::Rectangle<int> getDropFrameForTest() const noexcept { return fadingSlot_; }
    /** The chip's words naming the slot ("Stages, line 2"). */
    const juce::String& getDropSlotNameForTest() const noexcept { return slotName_; }
    /** How many landing spots are lit now: the slot, or the hide area below the card; 0 outside a drag, never 2. */
    int getLitSlotCountForTest() const;
    /** How many groups are painted at full strength / dimmed now (a dim is on once it has faded in). */
    int getDimmedSectionCountForTest() const;
    int getUndimmedSectionCountForTest() const;
    std::vector<juce::Rectangle<int>> getEmptySlotsForTest() const;
    /** How far the drag's dim and slot have faded in (0..1). */
    float getDragFadeForTest() const noexcept { return dragFade_; }
    /** Puts the drag's dim, slot and chip fade at progress `t` (0..1), as a frame would. */
    void applyDragFadeFrameForTest(float t) { applyDragFadeFrame(t); }
    /** The area of the group holding `paramId`'s control, in this overlay's coordinates. */
    juce::Rectangle<int> getSectionAreaOfForTest(const juce::String& paramId) const;
    bool hasPendingNudgeForTest() const noexcept { return !nudgeKey_.isEmpty(); }
    // ---- Lane card seams ---------------------------------------------------------------------
    /** A lane control's keyed free move not yet written (the control's id; empty when none). */
    const juce::String& getPendingLaneNudgeKeyForTest() const noexcept { return laneNudge_.key; }
    /** The drag is a free placement (Shift held), and where a lane drop would land now (plan section and slot, -1 for
     * none). */
    bool isNudgingForTest() const noexcept { return drag_.moving && drag_.lane.nudging; }
    /** The chip naming the slot a lane drop would take ("Time lane"; the spoken form adds the slot). */
    const juce::String& getLaneChipForTest() const noexcept { return drag_.lane.chip; }
    int getLaneDropSectionForTest() const noexcept { return drag_.lane.valid ? drag_.lane.section : -1; }
    int getLaneDropSlotForTest() const noexcept { return drag_.lane.valid ? drag_.lane.slot : -1; }
    int getLaneDrawnLaneForTest() const noexcept { return drag_.lane.drawnLane; }
    juce::Rectangle<int> getLaneDrawnSlotForTest() const noexcept { return drag_.lane.drawnSlot; }
    // ---- The card's width (CardLayoutOnCardEditorWidth.cpp) ----------------------------------------------
    /** The edge handle on the card's right edge. */
    /** Draws the card `widthChange` wider the way a drag of its edge does, with nothing written. */
    void previewWidthForTest(int widthChange) { glideShapeTo(shapeAtWidth(cardWidthNow() + widthChange)); }
    EdgeResizeHandle* getWidthHandleForTest() const;
    /** The step a drag in progress would write on release, or 0 when no width drag is live. */
    double getWidthDragStepForTest() const noexcept { return widthDrag_.active ? widthDrag_.step : 0.0; }
    /** Animates as if on screen (the editor is not showing in a test). */
    void setForceAnimateForTest(bool force) noexcept { forceAnimateForTest_ = force; }
    int getShrinkGhostCountForTest() const noexcept { return ghosts_.size(); }
    /** Puts every shrinking picture at progress `t` (0..1), as a frame would. */
    void setShrinkGhostProgressForTest(float t);
    /** Applies the added control's grow at progress `t` (0..1), as a frame would; nothing when none runs. */
    void applyAddFrameForTest(float t);
    /** A hidden control whose picture is still shrinking: the layout keeps it until then. */
    bool hasPendingHideForTest() const noexcept { return !pendingHide_.isEmpty(); }
    /** The same as the debounce expiring. */
    void flushNudgeForTest() { flushNudge(); }
    /** Esc as a drag in progress sees it; false when no drag is live. */
    bool sendEscapeToDragForTest();
    /** Lands every glide and fade at once (no frame arrives headless). */
    void finishMotionForTest();
    /** Ends the shrinking pictures: a waiting hide is written and its glide begins. */
    void finishShrinkForTest();
    /** Puts the glide in flight at `elapsedMs` since it began, as a frame would; nothing when none runs. */
    void stepGlideForTest(float elapsedMs) {
        if (glideFrame_)
            glideFrame_(elapsedMs);
    }
    /** Puts the view's follow of the card at `elapsedMs` since it began, as a frame would; nothing when none runs. */
    void stepFollowForTest(float elapsedMs) {
        if (followFrame_)
            followFrame_(elapsedMs);
    }
    bool isFollowingForTest() const noexcept { return static_cast<bool>(followFrame_); }
    bool isGlidingForTest() const noexcept { return static_cast<bool>(finishGlide_); }
    /** Where the removed control's picture is now (overlay pixels); empty when `index` is out of range. */
    juce::Rectangle<int> getShrinkGhostBoundsForTest(int index) const {
        return index >= 0 && index < ghosts_.size() ? ghosts_[index]->getBounds() : juce::Rectangle<int>();
    }
    /** Runs the re-sync a card rebuilt from outside queued, now. */
    void runQueuedSyncForTest() { handleUpdateNowIfNeeded(); }
    const juce::String& getLastAnnouncementForTest() const noexcept { return lastAnnouncement_; }

private:
    CardLayoutOnCardEditor(GraphEditor& editor, std::unique_ptr<OnCardLayoutSource> source,
                           const ShortcutManager* shortcuts);

    using CellRects = std::vector<std::pair<int, juce::Rectangle<int>>>;
    /** What a drag of a lane cell holds besides the grid drag's own state. */
    struct LaneDrag {
        bool nudging = false;           ///< Shift was held as it began: the pointer moves the control inside its cell.
        bool valid = false;             ///< A drop now would put the control in lane `section` at `slot`.
        bool widens = false;            ///< ...and the card would grow to hold the lanes.
        int section = -1;               ///< The lane (plan section) under the pointer.
        int slot = 0;                   ///< Its place among that lane's other cells.
        juce::Point<int> startNudge;    ///< The control's free offset at the press.
        juce::Point<int> nudge;         ///< Its offset now, kept on the card (a free-placing drag).
        juce::String chip;              ///< The words naming the lane, as the chip shows them.
        juce::String spoken;            ///< The lane and the slot's place in it, as the drop announces them.
        int drawnLane = -1;             ///< The lane the last valid preview drew wider, by grid index.
        juce::Rectangle<int> drawnSlot; ///< Its slot as drawn then, in grid coordinates.
    };
    /** A place among the controls of a group that arranges itself (CardRowFlow): how many others come before it. */
    struct FlowSpot {
        int section = -1;
        int slot = 0;
        bool operator==(const FlowSpot&) const = default;
    };
    struct Drag {
        int cell = -1;
        bool pressed = false;
        bool moving = false;
        int target = -1;                // the group under the pointer (plan section); the cell's own until it leaves
        bool hiding = false;            // the pointer is below the card: releasing hides the control
        juce::Point<int> pressPoint;    // editor pixels
        juce::Rectangle<int> startRect; // the cell's rect at the press
        juce::Point<int> pressOffset;   // the pointer's offset from the cell's top-left at the press
        std::vector<juce::Rectangle<int>> baseline; // every cell's rect at the press (the drop is planned from it)
        std::vector<std::pair<int, juce::Rectangle<int>>> placed; // the target group's other cells at the last preview
        juce::Rectangle<int> droppedRect;                         // where the last preview put the dragged cell
        juce::Rectangle<int> zoneFrom; // where the dragged cell stood in the card when it moved onto the hide zone
        std::vector<juce::Rectangle<int>>
            shown; // where every cell is heading (its drawn rect once it has glided there)
        std::map<juce::String, juce::Rectangle<int>> keyBaseline; // every group title and view at the press
        std::map<juce::String, juce::Rectangle<int>> keyShown;    // where each of them is heading
        LaneDrag lane;
        FlowSpot flow; // the place the preview shows now, on a face that arranges itself
    };

    // ---- Session and sync (CardLayoutOnCardEditor.cpp) -----------------------------------------
    /** The card `card_` is, as the surface the editor outlines; only while card_ is alive. */
    OnCardSurface surface() const { return OnCardSurface(card_.getComponent()); }
    void attachTo(juce::Component& card);
    void syncToCard();
    void syncAfterOutsideChange();
    void
    followCard(bool tabOnly = false); ///< Pans the canvas to keep the card in view (CardLayoutOnCardEditorFollow.cpp).
    // ---- The canvas follows a drag held at its edge (CardLayoutOnCardEditorFollow.cpp) ------
    void followDragAt(juce::Point<int> screenPos, std::function<bool(juce::Point<int>)> reaim);
    juce::Point<int> keptInCanvasView(juce::Point<int> local) const;
    void followControlDrag(const juce::MouseEvent& e);
    void followGroupDrag(const juce::MouseEvent& e);
    void endDragFollow();
    void releaseCardGlide();
    void animateRestore(const std::vector<OnCardCell>& before,
                        const std::map<juce::String, juce::Rectangle<int>>& shapesBefore,
                        const juce::Image& beforeImage, bool rebuilt);
    struct HeldFrom {
        std::vector<OnCardCell> cells;
        std::map<juce::String, juce::Rectangle<int>> shapes;
    };
    HeldFrom heldFrom_; ///< Where all was drawn before a held write that changed the card's width.
    void rememberGroupShapes();
    void rememberCardImage();
    void reconcileOutlines();
    void watchTabs(juce::Component& card);
    void wireOutline(CardLayoutOutline& outline);
    void close(bool keep);
    void hideLeftOutlines(juce::Rectangle<int> cardBefore);
    void followClosingCard();
    void finishClose();
    void fadeTo(float alpha, std::function<void()> done = {});
    void walkFocus(bool forward);
    void componentMovedOrResized(juce::Component& component, bool wasMoved, bool wasResized) override;
    void componentBeingDeleted(juce::Component& component) override;
    void handleAsyncUpdate() override;
    int indexOfCell(const juce::String& key) const;

    // ---- The hide zone's motion (CardLayoutOnCardEditorHideDrag.cpp) -----------------------------
    void enterHideZone();
    void leaveHideZone();
    void hideFromZone(int cell, juce::Rectangle<int> zoneFrom);
    void dropHideProxy();
    juce::Rectangle<int> hideZoneRectFor(juce::Rectangle<int> cell) const;
    juce::Point<int> hideZoneCentreInCard() const;

    // ---- Drag, drop and the write (CardLayoutOnCardEditorDrag.cpp) -------------------------------
    void pressOn(const juce::String& key, const juce::MouseEvent& e);
    void dragTo(const juce::MouseEvent& e);
    void releaseOn(const juce::MouseEvent& e);
    void moveCellTo(int cell, juce::Rectangle<int> rect);
    // ---- A face that arranges itself (CardLayoutOnCardEditorFlowDrag.cpp) --------------------------
    bool isFlowSection(int section) const;
    juce::Rectangle<int> flowAreaOf(int section) const;
    FlowSpot flowSpotAt(juce::Point<int> pointer) const;
    FlowSpot flowSpotOf(int cell) const;
    juce::StringArray flowNeighbourAfter(int cell, FlowSpot spot) const;
    std::optional<CardLayout> withFlowMove(int cell, FlowSpot spot) const;
    void dragFlowTo(juce::Point<int> pointer);
    void commitFlowMove(int cell, const CardLayout& layout, FlowSpot spot);
    void moveFlowByKey(const juce::String& key, int direction);
    void cancelDrag();
    void endDrag();
    void setHideZoneShown(bool shown);
    // ---- The drop target while dragging (CardLayoutOnCardEditorDropTarget.cpp) --------------------
    void showDropTarget(bool shown);
    void updateDropSlot();
    void placeDropChip();
    std::vector<juce::Rectangle<int>> readoutRects() const;
    juce::Rectangle<int> dropFrameFor(juce::Rectangle<int> slot) const;
    void applyDropFade();
    bool sectionTakesDims(int section) const;
    int sectionCount() const;
    int litSection() const;
    juce::String slotNameFor(int section) const;
    void paintDropTarget(juce::Graphics& g) const;
    void paintEmptySlots(juce::Graphics& g) const;
    /** The empty slots drawn now (a titled group with nothing in it), overlay pixels. */
    void hideDragged(int cell, juce::Rectangle<int> zoneFrom);
    void commitMove(int cell, juce::Rectangle<int> dropped, juce::Rectangle<int> start, bool announceMove);
    juce::Rectangle<int> homeRectOf(int cell) const;
    std::vector<juce::Rectangle<int>> pushedNeighbours(int section, int except, juce::Rectangle<int> dropped,
                                                       juce::Rectangle<int> start) const;
    void refreshHomes();
    void writeSection(int section, const std::vector<std::pair<int, juce::Rectangle<int>>>& rects);
    juce::Rectangle<int> clampToSection(int cell, juce::Rectangle<int> rect) const;
    juce::Rectangle<int> clampToTarget(int section, juce::Rectangle<int> rect) const;
    juce::Rectangle<int> sectionArea(int section) const;
    void commitMoveToSection(int cell, juce::Rectangle<int> landed, int target, const CellRects& placed);
    void previewRowDrop(juce::Rectangle<int> rect, juce::Point<int> pointer,
                        const std::vector<oncard::Guide>& snapGuides);
    void planLeftGroup(int cell);
    void restoreBaseline();
    int dropSectionAt(int y) const;
    void commitRowDrop(int cell, juce::Rectangle<int> start, const CellRects& placed,
                       const std::vector<juce::Rectangle<int>>& baseline, juce::Rectangle<int> dropped);
    void changeShowAs(const juce::String& paramId, CardWidget widget);
    void repackAfterResize(const juce::String& paramId, juce::Rectangle<int> before);
    std::vector<int> cellsOfSection(int section) const;

    /** A cell (or a group's title, or a view: see moveKeyTo) gliding from one rect to another over `ms`, easing in
     *  when it is on its way back. */
    struct Move {
        juce::String key;
        juce::Rectangle<int> from;
        juce::Rectangle<int> to;
        double ms = 160.0;
        bool easeIn = false;
    };
    void addShapeMoves(std::vector<Move>& moves, const std::map<juce::String, juce::Rectangle<int>>& shapesBefore,
                       double ms) const;
    void startGlide(std::vector<Move> moves);

    /** The neighbours of a dragged control glide aside as the preview plans them: one Move per cell on the
     *  drop's own struct and kPushMs, each on its own clock, retargeted from where it is drawn so a fast back and
     *  forth never jumps. Runs on the same pump and frame hook as startGlide, which absorbs it when it takes over. */
    struct PreviewGlide {
        Move move;
        double startedMs = 0.0; ///< On the preview pump's clock.
    };
    void glideNeighbourTo(int cell, juce::Rectangle<int> want);
    /** Everything under the target group moves down by what the drop grows the target by, so a row that wraps or a
     *  new line never lands on the group beneath (CardLayoutOnCardEditorDragRoom.cpp). */
    struct Room {
        int top = 0;  ///< What stood at or below this y at the press moves down.
        int grow = 0; ///< By this much; 0 when the drop leaves the target no taller.
    };
    Room roomForDrop(int target) const;
    void glideRoomKeys(const Room& room);
    void readKeyBaseline();
    void glidePreviewTo(const juce::String& key, juce::Rectangle<int> from, juce::Rectangle<int> want);
    juce::Rectangle<int> keyRectOf(const juce::String& key) const;
    std::vector<std::tuple<juce::String, juce::Component*, int>> chromeOf() const;
    juce::Component* chromeComponentOf(const juce::String& key) const;
    void stepPreviewGlides(float elapsedMs);
    void stopPreviewGlides();

    // ---- Lane cards: slots, free placement and keys (CardLayoutOnCardEditorLaneDrag.cpp, ...LaneNudge.cpp,
    // ...LaneKeyboard.cpp)
    cardbody::LaneGridView laneViewNow() const;
    static const cardbody::LaneCellView* laneCellFor(const cardbody::LaneGridView& view, const juce::String& key);
    juce::String laneName(int planSection, int lane) const;
    juce::Rectangle<int> laneAreaOf(int planSection) const;
    bool beginLaneDrag();
    void dragLaneTo(juce::Point<int> pointer);
    void previewLaneCells(const cardbody::LaneGridView& now, const cardbody::LanePreview& preview);
    std::optional<CardLayout> laneDropLayout() const;
    void commitLaneDrop(int cell, const CardLayout& layout, const LaneDrag& lane);
    void dragLaneNudge(juce::Point<int> pointer);
    void commitLaneNudge(int cell, juce::Rectangle<int> start, juce::Point<int> nudge, bool announceIt);
    bool handleLaneKey(const juce::String& key, const juce::KeyPress& press);
    void moveLaneByKey(const juce::String& key, int step, bool crossLanes);
    void nudgeLaneByKey(const juce::String& key, int dx, int dy);
    void resetLaneNudgeOf(const juce::String& key);
    void flushLaneNudge();
    /** A lane cell's packed place and the area it may be placed in (both card pixels), and the offset it is drawn at.
     */
    struct LaneFreeSpot {
        juce::Rectangle<int> packed;
        juce::Rectangle<int> area;
        juce::Point<int> shown;
    };
    std::optional<LaneFreeSpot> laneFreeSpotOf(const juce::String& key) const;
    void raisePlacedOutlines();
    void applyDragFadeFrame(float t);

    // ---- Groups: move (CardLayoutOnCardEditorGroupMove.cpp) and rename (...GroupRename.cpp) ---------
    /** One group of a run as it stood at the press: its strip and what is drawn in it (card pixels). */
    struct GroupBase {
        int section = -1; ///< Index into the plan's sections.
        juce::String id;
        juce::String title;
        juce::Rectangle<int> block;  ///< Title row down to the last row: the strip the group owns.
        juce::Rectangle<int> header; ///< The title label's bounds.
        CellRects cells;
        std::vector<std::pair<CardView, juce::Rectangle<int>>> views;
    };
    struct GroupDrag {
        bool pressed = false;
        int dragged = -1; ///< Index into `run`.
        std::vector<GroupBase> run;
    };
    void reconcileGroupHandles();
    void wireGroupHandle(CardLayoutGroupHandle& handle);
    std::vector<int> groupRunOf(int planSection) const;
    int planSectionOfGroup(const juce::String& sectionId) const;
    std::vector<GroupBase> readGroupRun(const std::vector<int>& run) const;
    void pressGroup(const juce::String& sectionId, const juce::MouseEvent& e);
    void dragGroup(const juce::MouseEvent& e);
    void releaseGroup(const juce::MouseEvent& e);
    void placeGroups();
    void commitGroupOrder(const std::vector<GroupBase>& run, const std::vector<int>& order, int moved);
    void moveGroupByKey(const juce::String& sectionId, int direction);
    bool handleGroupKey(const juce::String& sectionId, const juce::KeyPress& press);
    void startRename(const juce::String& sectionId);
    void commitRename(const juce::String& text);
    void cancelRename();
    juce::Rectangle<int> groupBlockOf(int planSection) const;
    void moveKeyTo(const juce::String& key, juce::Rectangle<int> rect);
    // ---- A lane card's own parts and its edge (CardLayoutOnCardEditorLaneDrag.cpp) --------------
    bool isLaneCard() const;
    static bool isLaneKey(const juce::String& key);
    juce::Component* laneComponentOf(const juce::String& key) const;
    juce::Rectangle<int> laneKeyRect(const juce::String& key) const;
    void moveLaneKeyTo(const juce::String& key, juce::Rectangle<int> rect);
    /** Every lane title, divider and rule, view, loose widget and the card's own bounds, as drawn now. */
    void readLaneShapes(std::map<juce::String, juce::Rectangle<int>>& into) const;
    /** The card drawn at `bounds` with its layout held (its content is placed by the glide keys). */
    void drawCardAt(juce::Rectangle<int> bounds);
    /** Ends the hold: the card is back at its laid-out bounds and lays itself out. */
    void settleCard();
    /** settleCard, once the card is drawn at its laid-out bounds again. */
    void settleCardIfHome();
    /** The width the card is laid out at, whatever it is drawn at now. */
    int laidOutContentWidth() const;
    /** A glide key sent towards `want` during a drag, from where it is drawn. */
    void glideKeyTo(const juce::String& key, juce::Rectangle<int> want);
    void previewLaneChrome(const cardbody::LaneGridView& now, const cardbody::LanePreview& preview);
    void previewCardGrowth(int dw, int dh, int gridBottom, const std::map<juce::String, juce::Rectangle<int>>& wanted);
    juce::Rectangle<int> laneContentRect(juce::Rectangle<int> stood, int widthChange, int heightChange,
                                         int gridBottom) const;
    bool hasMoveTarget(const juce::String& key) const;

    // ---- The per-control panel (CardLayoutOnCardEditorPanel.cpp) ---------------------------------
    void launchPanel(std::unique_ptr<juce::Component> panel, juce::Rectangle<int> screenArea);
    void openControlPanel(const juce::String& paramId);
    /** A Macros knob's Name or Polarity field: one undo step, then the card, outlines and panel follow. */
    void changeMacroKnob(const juce::String& paramId, std::optional<juce::String> name, std::optional<bool> bipolar);
    void closePanel();
    /** closePanel for Esc: the keyboard goes back to what opened the panel. */
    void dismissPanel();
    void refreshPanel();
    /** What a write does with the controls it moves or resizes: they glide from where they were drawn to where the
     *  card put them (`Moves`, 160 ms), or too, a control it gains grows in and one it loses shrinks away
     *  (`Restore`, a preset), exactly as an undo does. A caller that glides them itself holds the write with a
     *  GlideHold. */
    enum class WriteGlide { Moves, Restore };
    void writeLayout(const CardLayout& layout, WriteGlide glide = WriteGlide::Moves);
    /** Runs `write` (one change through the source) with everything it moves gliding from where it is drawn. */
    void writeThrough(const std::function<void()>& write, WriteGlide glide = WriteGlide::Moves);
    /** While one lives, writeLayout lands the card at once and leaves the glide to its owner. */
    struct GlideHold {
        explicit GlideHold(CardLayoutOnCardEditor& e)
            : editor(e) {
            ++editor.glideHold_;
        }
        ~GlideHold() { --editor.glideHold_; }
        GlideHold(const GlideHold&) = delete;
        GlideHold& operator=(const GlideHold&) = delete;
        CardLayoutOnCardEditor& editor;
    };
    void editControl(const juce::String& paramId,
                     const std::function<CardLayout(CardLayout, std::optional<int>)>& edit);
    void hideControl(juce::String paramId); ///< By value: the id can belong to an outline the hide deletes.
    juce::Rectangle<int> screenAreaOf(const CardLayoutOutline& outline) const;

    // ---- Add control (CardLayoutOnCardEditorAdd.cpp, ...AddDrop.cpp) -----------------------------
    /** An Add control drag in flight: the control and where its cell would land now (overlay pixels). */
    struct AddDrag {
        juce::String paramId;
        juce::Rectangle<int> ghost;
    };
    void openAddPanel();
    void refreshAddPanel();
    /** What the Add control panel lists now: the source's own list, else the body's hidden controls. */
    std::vector<AddableControl> addableNow() const;
    /** A write the source makes itself (a new knob on a face): the card re-syncs, then the control is announced. */
    bool addOwnControl(const juce::String& paramId);
    void addControl(const juce::String& paramId);
    juce::Point<int> freeSpotIn(int planSection, const juce::String& paramId) const;
    void dragAdded(const juce::String& paramId, CardLayoutAddRow::DragPhase phase, juce::Point<int> screenPosition);
    void dropAdded(const juce::String& paramId, juce::Point<int> at);
    void finishAdded(const juce::String& paramId, const juce::String& name);
    void fadeInControl(const juce::String& paramId, std::optional<juce::Point<int>> from = std::nullopt);
    bool startShrinkGhost(const juce::String& paramId);
    void startShrinkGhostOf(juce::Image image, juce::Rectangle<int> cell,
                            std::optional<juce::Point<int>> travelTo = std::nullopt);
    void tickGhosts();
    void writeHide(juce::String paramId);
    void flushPendingHide();
    void dropPendingHide();
    bool canAnimate() const { return forceAnimateForTest_ || isShowing(); }
    int editableSectionAt(int y) const;
    juce::Point<int> addedCellSize(int planSection, const juce::String& paramId) const;
    std::vector<juce::Rectangle<int>> occupiedIn(int planSection) const;
    juce::Rectangle<int> cardArea() const { return {0, 0, getWidth(), getHeight() - kTabRoom - kAddStripHeight}; }
    static juce::Rectangle<int> toOverlay(juce::Rectangle<int> card) { return card + cardOffset(); }
    juce::Point<int> cardPointOf(const juce::MouseEvent& e) {
        return e.getEventRelativeTo(this).getPosition() - cardOffset();
    }
    void placeOver(juce::Rectangle<int> card);
    void updateMinimapRoom(bool wanted);
    void playEntrance();

    // ---- The card's width: the edge handle and the step fit (CardLayoutOnCardEditorWidth.cpp) ------------
    void setUpWidthHandle();
    void placeWidthHandle();
    int cardWidthNow() const;
    int contentWidthNow() const;
    double zoomNow() const;
    void beginWidthDrag();
    void dragWidthBy(int deltaPx);
    void endWidthDrag();
    void cancelWidthDrag();
    void showWidthGuide();
    void stepWidth(int direction);
    void resetWidth();
    void writeWidthStep(std::optional<double> step);
    CardLayout fitWidthStep(CardLayout layout) const;

    // ---- The card at another width, live (CardLayoutOnCardEditorWidthGlide.cpp) ------------------
    /** Where the card and everything on it stands. */
    struct CardShape {
        struct Part {
            juce::Component::SafePointer<juce::Component> component;
            juce::Rectangle<int> bounds;
            bool visible = false;
        };
        juce::Rectangle<int> card;
        std::vector<Part> parts;
        std::vector<OnCardCell> cells;
    };
    CardShape readShape() const;
    static constexpr const char* kCardKey = "card";            ///< The card's own edge, as a glide key.
    static constexpr const char* kLineKey = "item:line:";      ///< The line left of a column (+ section id).
    static constexpr const char* kRowTitleKey = "item:title:"; ///< A row section's title (+ section id).
    void holdCard();
    /** The card as `layOut` lays it out, read; `undo` puts the plan back before it is laid out at rest again. */
    CardShape readLaidOut(const std::function<void()>& layOut, const std::function<void()>& undo = {});
    CardShape shapeWithFlowMove(int cell, FlowSpot spot);
    CardShape shapeAtWidth(int width);
    void placeShape(const CardShape& from, const CardShape& to, float t);
    void glideShapeTo(const CardShape& to);
    void dropGlide();
    std::optional<juce::Rectangle<int>> unwrittenFrom() const;
    void showNeighboursAt(juce::Point<int> size);
    void settleNeighbours();
    void writeFromHome(const std::function<void()>& write);

    // ---- Preset and Apply to (CardLayoutOnCardEditorScope.cpp) -----------------------------------
    juce::PopupMenu buildApplyToMenu() const;
    juce::PopupMenu buildPresetMenu() const;
    void chooseScope(bool allOfType);
    int cardsOfType() const;
    void loadPreset(const juce::String& name);
    void savePreset(const juce::String& name);
    void resetLayout();

    // ---- Controls: Shared | Separate (CardLayoutOnCardEditorTimeTempo.cpp) -----------------------
    void refreshTimeTempo();
    void chooseTimeTempo(int index);
    /** The bar's Rows / Columns switch (CardLayoutOnCardEditorArrange.cpp). */
    void refreshArrangement();
    void arrangeAs(FaceArrangement wanted);
    /** The bar's Header panel (CardLayoutOnCardEditorHeader.cpp). */
    void openHeaderPanel();
    void refreshHeader();
    void chooseHeader(const MacroFaceHeader& wanted);
    bool hasSyncLooks() const;
    juce::RangedAudioParameter* syncParameter() const;
    void rememberSync();
    void restoreSync();
    void flipSync();

    // ---- Keyboard (CardLayoutOnCardEditorKeyboard.cpp) -----------------------------------------
    bool handleKey(const juce::String& key, const juce::KeyPress& press);
    bool matchesAction(const juce::KeyPress& press, const char* actionId, const juce::KeyPress& fallback) const;
    bool isUndoOrRedo(const juce::KeyPress& press) const;
    bool isRemoveKey(const juce::KeyPress& press) const;
    void removeControl(const juce::String& paramId);
    void nudge(const juce::String& key, int dx, int dy);
    void flushNudge();
    void announce(const juce::String& text);
    void timerCallback() override;

    juce::Component::SafePointer<GraphEditor> graphEditor_;
    const ShortcutManager* shortcuts_;
    std::unique_ptr<OnCardLayoutSource> source_;
    juce::Component::SafePointer<juce::Component> card_;
    OnCardSurface::Outline outline_;                ///< The last card's, kept while a rebuild leaves none.
    const juce::Component* cardIdentity_ = nullptr; ///< Which card the listener is on; never dereferenced.
    bool closing_ = false;                          ///< close() is running: no write may glide.
    bool closed_ = false;        ///< The session has ended; the overlay is only fading out or waiting to be destroyed.
    bool edgeFollowing_ = false; ///< A drag of this editor has the canvas edge scroll armed.
    bool writing_ = false;
    int glideHold_ = 0;        ///< GlideHolds alive: writeLayout leaves the controls' glide to the caller.
    bool cardRebuilt_ = false; ///< The card was deleted for a reason that is not ours, since the last re-sync.
    /// Keeps the re-sync after an undo or redo inside the restore itself (see open()); the manager holds it weakly.
    std::shared_ptr<void> restoreHook_;
    juce::Image cardImage_; ///< The card as of the last re-sync (2x), for a control an undo takes away to shrink from.

    juce::Component::SafePointer<CardLayoutControlPanel> panel_;
    juce::String panelParamId_;
    std::optional<oncard::PanelSide> panelSide_; ///< Where the panel first opened; it stays there as the card rebuilds.
    juce::Component::SafePointer<CardLayoutAddPanel> addPanel_;
    juce::Component::SafePointer<CardLayoutHeaderPanel> headerPanel_;
    juce::TextButton addControl_{"+ Add control"};
    CardSegmentedSwitch timeTempo_{"Controls", juce::StringArray{"Shared", "Separate"}};
    /// The switch fades in and out and "+ Add control" slides over with it (docs/layout/animation.md).
    synth::ui::FadeVisibility timeTempoFade_{&timeTempo_};
    std::optional<float> openingSync_; ///< The card's Sync (0..1) as the session opened; put back when it ends.
    AddDrag addDrag_;
    bool applyToAll_ = false; ///< Every write goes to the type's default, not this module.

    CardLayoutEditBar editBar_;
    CardLayoutEditTab editTab_{editBar_};
    CardLayoutHideZone hideZone_; ///< Fades in under the card while a control is dragged.
    ReorderFramePump hideZonePump_{*this};
    juce::OwnedArray<CardLayoutOutline> outlines_;
    std::unique_ptr<EdgeResizeHandle> widthHandle_; ///< The card's right edge: drag, arrows and Return set its width.
    /** A width drag: the card as it stood at the press, the width the pointer asks for, the step that snaps to and
     *  the width shown for it. */
    struct WidthDrag {
        bool active = false;
        int start = 0;
        int wanted = 0;
        double step = 0.0;
        int shownWidth = 0;
        CardShape press;
    };
    WidthDrag widthDrag_;
    CardLayoutDropChip widthTag_; ///< Names the step while the edge is held.
    synth::ui::FadeVisibility widthTagFade_{&widthTag_};
    bool fitWidthOnWrite_ = true;                          ///< False while a write sets the width itself.
    juce::OwnedArray<CardLayoutGroupHandle> groupHandles_; ///< One per titled group that can move or be renamed.
    NonModalLabel renameLabel_;                            ///< The inline title editor, over the group's title.
    juce::String renamingId_;                              ///< The group whose title is being edited; empty when none.
    GroupDrag groupDrag_;
    ReorderDragSession groupSession_{
        *this, [this] {
            placeGroups();
            if (!groupSession_.animator().isDragging())
                endDragFollow(); // Esc aborted the group drag: its edge scroll stops with it
        }};
    std::vector<OnCardCell> cells_;
    /** Where each group's title and views are drawn, by glide key: read at every sync and moved with every glide,
     *  so an undo that rebuilds the card still knows where they stood. */
    std::map<juce::String, juce::Rectangle<int>> groupShapes_;
    /** Where each control stood before any push, by parameter id: set when the session opens or re-syncs to a
     *  restored card, moved only by the user's own drag or nudge of that control. A drop pushes its
     *  neighbours from these, so a control pushed aside returns as soon as its home is free. */
    std::map<juce::String, juce::Rectangle<int>> homes_;
    std::map<juce::String, juce::Rectangle<int>> origins_; ///< Where the layout first put each control.
    /** The top of the group each home and origin is measured in: a group below one that grew or shrank has moved, and
     *  its homes with it. */
    std::map<juce::String, int> frameTops_;
    /** The group (index, top) each origin is measured in: a control moved to another group keeps its origin in the
     *  group it began in. */
    std::map<juce::String, std::pair<int, int>> originFrames_;
    bool keepHomes_ = false; ///< A write of ours is re-syncing: pushed cells keep their homes.

    Drag drag_;
    std::vector<oncard::Guide> guides_;
    float dragFade_ = 0.0f;     ///< How far the drag's dim and slot have faded in.
    juce::Rectangle<int> slot_; ///< The slot a drop would fill, lit while a control is dragged inside the card.
    juce::String slotName_;     ///< The chip naming the slot.
    CardLayoutDropChip dropChip_;
    juce::Rectangle<int> fadingSlot_; ///< The dashed frame as painted; it stays while it fades out.
    juce::String coverKey_;           ///< The dragged control whose own outline the frame stands in for.
    ReorderFramePump dragFadePump_{*this};
    int dropSection_ = -1; ///< A group other than the dragged control's own that a drop would move it into.
    ReorderCancelKey escapeKey_;
    juce::String nudgeKey_; ///< The control with a nudge not yet written; empty when none.
    /** A lane control's free move made by keys and not yet written: the control, its cell's rect and offset when the
     * first key came, the offset now, and how many keys this batch has taken. */
    struct LaneNudgePending {
        juce::String key;
        juce::Rectangle<int> startRect;
        juce::Point<int> startNudge;
        juce::Point<int> nudge;
        int presses = 0;
    };
    LaneNudgePending laneNudge_;
    cardbody::RaisedParts liftedParts_; // the control being placed freely, above its neighbours until written or not
    float dragFadeFrom_ = 0.0f;
    float dragFadeTo_ = 0.0f;
    juce::Rectangle<int> nudgeStart_;
    juce::String lastAnnouncement_;

    ReorderFramePump fadePump_{*this};
    std::function<void(double)> fadeFrame_;                ///< The fade in flight at `elapsedMs`; empty when none.
    juce::Component::SafePointer<juce::Component> canvas_; ///< The card's parent, whose transform the overlay takes.
    ReorderFramePump glidePump_{*this};
    std::function<void()> finishGlide_;       ///< Lands the glide in flight at once; empty when none.
    std::vector<PreviewGlide> previewGlides_; ///< The drag preview's neighbours in flight (see glideNeighbourTo).
    double previewNow_ = 0.0;                 ///< How far their pump has run (ms).
    std::function<void(float)> glideFrame_;   ///< The glide in flight at `elapsedMs`; empty when none.
    ReorderFramePump followPump_{*this};
    std::function<void(float)> followFrame_; ///< The view's pan after the card at `elapsedMs`; empty when none runs.
    ReorderFramePump addFadePump_{*this};
    std::function<void()> finishAddFade_; ///< Lands the added control's grow at once; empty when none.
    std::function<void(float)> addFrame_; ///< The added control's grow at a progress; empty when none runs.
    ReorderFramePump ghostPump_{*this};
    juce::OwnedArray<control_motion::ShrinkGhost> ghosts_; ///< Removed controls shrinking away.
    juce::String pendingHide_; ///< A hidden control not yet written: its picture is still shrinking.
    /// Where the pending hide's cell goes back to before the write (it shrinks into the hide zone from there).
    std::optional<juce::Rectangle<int>> pendingHideRect_;
    /// The picture of the control being dragged over the hide zone: the card clips its own children, so the control
    /// the pointer carries onto the zone is drawn by this, following the dragged cell.
    std::unique_ptr<control_motion::ShrinkGhost> hideProxy_;
    std::vector<juce::Component::SafePointer<juce::Component>>
        hideProxyParts_;          ///< The real widget and caption, hidden.
    juce::String hideProxyKey_;   ///< The control the proxy stands for.
    bool proxyReturning_ = false; ///< The proxy glides back after Esc and is dropped when that glide lands.
    /// Where each control hidden by a drop on the zone went (card pixels): an undo or redo brings it back from there.
    std::map<juce::String, juce::Point<int>> hiddenFrom_;
    std::vector<juce::Component::SafePointer<juce::Component>> pendingHideParts_; ///< Its widget and caption.
    bool forceAnimateForTest_ = false;
    juce::Rectangle<int> cardRest_; ///< The card's laid-out bounds while it is drawn at others (drawCardAt).
    bool cardHeld_ = false;
    bool sizingCard_ = false;    ///< Our own setBounds on the card is running.
    bool measuringCard_ = false; ///< The card is laid out at a size nobody will see, and put back.
    NeighbourPreview neighbours_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CardLayoutOnCardEditor)
};

} // namespace synth::ui
