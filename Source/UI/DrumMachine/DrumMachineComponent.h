#pragma once

#include "DrumCellMarks.h"
#include "DrumFocusStepIn.h"
#include "DrumGrid.h"
#include "DrumHitLane.h"
#include "DrumIdeas.h"
#include "DrumLanes.h"
#include "DrumRowLabels.h"
#include "Timeline/GrooveMath.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/LaneChips/LaneChipRow.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Layout/ScrollTween.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelinePlayheadOverlay.h"
#include "UI/Timeline/TimelineViewState.h"
#include <array>
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

class AppUndoManager;
class ShortcutManager;
namespace synth::ui {
class CardStepper; // UI/Graph/CardWidgets/CardStepper.h
class DrumIdeasPanel;
class DrumMachineDraft;
struct DrumClipExtras; // DrumClipExtras.h
struct DrumDraftLook;
struct DrumIdeasContext;
struct DrumPatternHost; // DrumPatternHost.h
} // namespace synth::ui
namespace synth::ui::test_hooks {
/** A test sets this to receive the Ideas panel instead of showing it in a popover. */
std::function<void(std::unique_ptr<DrumIdeasPanel>)>& drumIdeasPanelHookForTest();
/** A test sets this to receive a drum row's menu and a callback taking the chosen item id, instead of showing it. */
std::function<void(int pitch, juce::PopupMenu menu, std::function<void(int)> choose)>& drumRowMenuHookForTest();
} // namespace synth::ui::test_hooks

namespace synth {
class TransportService;
}

// DrumMachineComponent: the step-grid editor for a clip on a Drum Kit track. TimelinePanelComponent swaps it in for
// the clip lanes (the same rect the piano roll uses) when such a clip is double-clicked. It reads and writes the same
// notes the piano roll shows; docs/timeline/drum-machine.md has the cell mapping and the gesture table.
namespace synth::ui::drumblocks {
struct Block;
}

namespace synth::ui {

class RestoredColourGlide;
struct DrumSelection; // DrumSelectionState.h
struct DrumCopyBlock;
struct DrumCopyPlan;

class ClipLoopPreview; // UI/Layout/ClipLoopPreview.h
class HearNotes;       // UI/Layout/HearNotes.h
class EditorTabWalk;
class EdgeScrollTimer; // UI/Timeline/EdgeScrollTimer.h
class DrumLaneScroller;

class HeaderMoreButton;

class DrumMachineComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , public TimelinePlayheadOverlay::LocalPlayheadClient
    , public KeyboardContextMenuProvider
    , public KeyboardColourProvider
    , public ClipLoopHooks {
public:
    static constexpr int kToolbarHeight = 20;
    static constexpr int kLabelColumnWidth = 132;
    static constexpr int kRowHeight = 24;
    static constexpr int kVelocityDragThresholdPx = 3;
    static constexpr double kVelocityPerPixel = 1.5;
    static constexpr double kStrokeAuditionGapMs = 40.0;
    static constexpr double kHitMotionMs = 110.0;
    static constexpr double kFlashMs = 120.0;
    static constexpr double kRowMotionMs = 160.0;
    static constexpr double kReducedMotionMs = 80.0;
    static constexpr int kVelocityKeyStep = 10;
    static constexpr int kLaneHeight = 48;
    static constexpr int kMinLaneHeight = 36; ///< a lane squeezes to this when the panel is short
    static constexpr int kMinGridHeight = 72; ///< the rows' room the lanes leave, down to one lane's window
    static constexpr int kBottomPad = 4;
    static constexpr double kLaneMotionMs = 160.0;
    static constexpr int kDefaultSelectedPitch = 36;
    static constexpr double kStaggerMsPerColumn = 8.0;
    static constexpr double kMaxStaggerMs = 400.0;
    static constexpr double kChangedOutlineMs = 800.0;
    static constexpr float kGhostAlpha = 0.3f;      ///< a repeated hit past a drum's own end
    static constexpr int kRowMenuClipLength = 1;    ///< row menu item ids: Length submenu
    static constexpr int kRowMenuLengthBase = 1000; ///< 1000 + n is "n steps"
    static constexpr int kRowMenuClipSwing = 2;
    static constexpr int kRowMenuSwingBase = 100; ///< 100 + p / 10 is "p%" (0 to 100 in tens)
    static constexpr int kRowMenuReset = 3;
    static constexpr int kRowMenuHidePad = 4;        ///< with a Drum Kit: hide the row's pad
    static constexpr int kRowMenuShowPadBase = 2000; ///< 2000 + i shows hidden pad i (0-based)
    static constexpr int kRowMenuColour = 5;         ///< with a Drum Kit: the colour picker for the row's pad
    static constexpr int kRowMenuDefaultColour = 6;

    struct Cell {
        int row = -1;
        int step = -1;
        bool operator==(const Cell& other) const noexcept { return row == other.row && step == other.step; }
        bool valid() const noexcept { return row >= 0 && step >= 0; }
    };

    DrumMachineComponent();
    ~DrumMachineComponent() override;

    // ---- Wiring (all non-owning; null degrades to read-only) ----
    void setTimelineDoc(synth::TimelineDoc* doc);
    void setUndoManager(AppUndoManager* undoManager);
    void setTransport(synth::TransportService* transport) noexcept { transport_ = transport; }
    void setShortcutManager(const ShortcutManager* manager) noexcept {
        shortcuts_ = manager;
        refreshClipLoopShortcut();
    }
    void setScrollInverted(bool inverted) noexcept { scrollInverted_ = inverted; }
    void setZoomScrollInverted(bool inverted) noexcept { zoomScrollInverted_ = inverted; }

    // ---- Open and close ----
    void openClip(synth::ClipId id);
    void closeGrid();
    /** Opens the empty grid on the playhead's bar of `track`, which the first edit turns into a clip; false when the
     *  bar has no room. */
    bool openDraft(synth::TrackId track, double playheadBeat);
    bool isDraft() const noexcept { return draft_ != nullptr && !clipId_.isValid(); }
    /** A clip or the empty grid is shown. */
    bool isOpen() const noexcept { return clipId_.isValid() || isDraft(); }
    synth::ClipId getClipId() const noexcept { return clipId_; } ///< invalid on the empty grid
    synth::TrackId getTrackId() const;
    const synth::Clip* draftClip() const; ///< null unless the empty grid is shown
    float draftOutlineAmount() const noexcept;
    /** The first edit of the empty grid made this clip. */
    std::function<void(synth::ClipId)> onClipCreated;
    /** Called on every document change: follows the clip's notes, rows and settings; closes itself if the clip is gone.
     */
    void refreshFromDoc();
    /** Refreshes when the tempo map changed since the last refresh, so no paint draws the old hits on new cells. */
    void followTimeSignature();
    /** The first step (row, then column) of the hits an undo or redo brought back since the last refresh. */
    std::optional<Cell> firstReturnedHit(const synth::Clip& clip) const;

    /** Fired when the grid asks to close (Escape, or its clip disappearing), not by closeGrid(). */
    std::function<void()> onCloseRequested;
    /** Fired just before a close the grid asked for, so the owner can picture it. */
    std::function<void()> onAboutToClose;
    /** The "Piano roll" half of the view switch was chosen for the open clip. */
    std::function<void(synth::ClipId)> onPianoRollRequested;
    /** The grid's own beat-to-x mapping changed (zoom, scroll). */
    std::function<void()> onHorizontalViewChanged;
    /** A preview note on (`on` true) then off for the same pitch; the owner routes it to the track. */
    std::function<void(int pitch, float velocity01, bool on)> onAuditionNote;

    // ---- Play clip: loops the open clip, even with the song stopped (the hooks are ClipLoopHooks) ----
    ClipLoopPreview& getClipLoop() noexcept { return *clipLoop_; }
    HearNotes& getHearNotes() noexcept { return *hearNotes_; }
    bool isClipPreviewing() const noexcept;
    void startClipPreview();
    void stopClipPreview();
    juce::Button& getPlayClipButton() noexcept;

    // ---- Geometry: the grid's own horizontal mapping ----
    /** Pixels the ruler band keeps blank below the toolbar for the panel's ruler. */
    void setRulerBandHeight(int heightPx);
    int canvasTop() const noexcept { return kToolbarHeight + rulerBandHeight_; }
    juce::Rectangle<int> gridRegion() const noexcept;
    int leftGutterWidth() const noexcept { return kLabelColumnWidth; }
    const TimelineViewState& getViewState() const noexcept { return view_; }
    double beatToX(double absBeat) const noexcept;
    double xToBeat(double x) const noexcept;
    void setHorizontalView(double pixelsPerBeat, double firstVisibleBeat);
    void zoomHorizontal(double factor);
    void zoomVertical(double factor);

    // ---- LocalPlayheadClient ----
    bool isLocalPlayheadActive() const override { return isOpen(); }
    void setPlayheadBeat(double absoluteBeat) override;
    /** The transport is running: the playhead's column is tinted and hits flash as it reaches them. */
    void setTransportPlaying(bool playing);

    // ---- Rows, cells and focus ----
    int getLaneCount() const noexcept;
    int getLanePitch(int row) const noexcept;
    int rowOfPitch(int pitch) const noexcept;
    int getStepCount() const;
    /** The length of one step; a cell its bar or the clip's end cuts short is less. */
    double getStepBeats() const;
    /** Where the cells of the open clip start and how long they are. Valid until the clip, its grid or the song's time
     *  signatures change. */
    const synth::DrumCellGrid& cellGrid() const;
    /** The cell's rectangle in this component's coordinates (empty when the row or step does not exist). */
    juce::Rectangle<int> cellBounds(int row, int step) const;
    /** 0 for an empty cell, else the loudest hit's velocity (the drag preview while one is live). */
    int getCellVelocity(int row, int step) const;
    std::optional<Cell> cellAt(juce::Point<int> pos) const;
    /** How many notes the cell holds when that is more than one (a grid coarser than the notes), else 0. */
    int getStackedHitCount(int row, int step) const;
    Cell getFocusCell() const noexcept { return focus_; }
    void setFocusCell(Cell cell);
    bool isShowAllDrums() const noexcept { return showAll_; }
    void setShowAllDrums(bool showAll);

    // ---- A Drum Kit's pads as the rows (DrumMachineKit.cpp) ----
    /** Set by the owner: fills the rows of the Drum Kit that plays the open clip's track and answers true, or answers
     *  false when the track plays no Drum Kit (the rows then come from the General MIDI table). Called on the message
     *  thread. */
    std::function<bool(KitRows&)> kitRowsProvider;
    /** "Show all" was pressed with a kit: the owner presses the kit's Show all toggle (shows every pad, or hides again
     *  the ones its last press brought back), as one undo step. */
    std::function<void()> onToggleShowAllKitPads;
    /** The row menu's Hide pad (`shown` false, the pads behind the row) or Show pad (one hidden pad): the owner sets
     *  them as one undo step, asking first before it hides a drum with hits. */
    std::function<void(const std::vector<int>& pads, bool shown)> onSetKitPadsShown;
    /** Re-reads the kit's pads and, when they changed, grows or shrinks the rows to match. Cheap when they did not. */
    void refreshKitRows();
    /** The kit's rows now, or null when the open clip plays no Drum Kit. */
    const KitRows* kitRows() const noexcept { return hasKit_ ? &kitRows_ : nullptr; }
    /** "6 of 8 drums . 2 hidden" while the kit hides any, ". 2 shown again" while Show all can hide them again, else
     *  "8 of 8 drums"; empty without a kit. */
    juce::String kitRowsCaption() const;
    juce::String getAccessibilityValueText() const;

    // ---- Groove: swing and humanise (DrumMachineGroove.cpp) ----
    /** The clip's swing, 0.5 (straight) to 0.75; set through the clip, one undo step. The knob reads it as 0 to 100%.
     */
    double getSwing() const noexcept { return swing_; }
    void setSwing(double swing);
    /** The clip's humanise, 0 to 1; set through the clip, one undo step. The field reads it as 0 to 100%. */
    double getHumanise() const noexcept { return humanise_; }
    void setHumanise(double amount);
    CardStepper& getSwingField() noexcept { return swingField_; }
    CardStepper& getHumaniseField() noexcept { return humaniseField_; }
    /** The knob positions (percent) of a clip's swing and back: 0.5 is 0%, 0.75 is 100%. */
    static double swingToPercent(double swing) noexcept { return synth::groove::swingToPercent(swing); }
    static double percentToSwing(double percent) noexcept { return synth::groove::percentToSwing(percent); }

    /** Variation and Move in the header, the picked drum's Density and Chance (DrumMachineClipExtras.cpp). */
    DrumClipExtras& getClipExtras() noexcept { return *extras_; }

    // ---- Lanes under the grid: Loudness, Chance, Repeat, Nudge, Condition (DrumMachineLanes.cpp) ----
    /** The row the lanes under the grid edit, by pitch; Kick until a row name is chosen. */
    int getSelectedPitch() const noexcept { return selectedPitch_; }
    void setSelectedPitch(int pitch);
    bool isLaneShown(DrumLaneKind kind) const noexcept { return bands_[(size_t)kind].to > 0.5f; }
    /** Shows or folds a lane (the same as its chip); lanes stack under the grid in chip order. */
    void setLaneShown(DrumLaneKind kind, bool shown);
    DrumHitLane& getLane(DrumLaneKind kind) noexcept { return *bands_[(size_t)kind].lane; }
    LaneChipRow& getLaneChips() noexcept { return chips_; }
    DrumLaneScroller& getLaneScroller() noexcept { return *laneScroller_; }
    /** The height the lane band takes right now (it grows and folds with the lanes). */
    int bottomBandHeight() const noexcept;
    bool isLaneMotionRunning() const noexcept { return laneAnim_.isRunning(); }
    void stepLaneMotionForTest(double ms) { laneAnim_.stepForTest(ms); }
    /** What the cell at (row, step) shows beyond its fill; nothing for an empty cell. */
    DrumCellMarks getCellMarks(int row, int step) const;

    // ---- Per-drum length and swing (DrumMachineRowLength.cpp, DrumMachineRowMenu.cpp, DrumMachineEdges.cpp) ----
    /** Steps a drum plays before it repeats, as shown (a live edge drag's preview counts; a last step it plays only
        part of, after its length was set on another grid, counts too); 0 follows the clip. */
    int getRowLength(int pitch) const;
    /** The swing a drum plays with: its own when set, else the clip's. */
    double getRowSwing(int pitch) const;
    bool hasRowSwing(int pitch) const;
    /** A cell past its drum's end repeats an earlier one, which this returns; it takes no clicks. -1 when it is not
     * one.
     */
    int ghostSourceStep(int row, int step) const;
    /** Each is one undo step. Length 0 and swing < 0 follow the clip; resetRow clears both together. */
    void setRowLength(int pitch, int steps);
    void setRowSwing(int pitch, double swing);
    void resetRow(int pitch);
    /** Moves the drum's end by `deltaSteps` (the Alt+arrow actions); false when nothing changed. */
    bool changeRowLength(int pitch, int deltaSteps);
    /** The drum's end handle (its own end, else the clip's), and the row whose handle is under `pos`, else -1. */
    juce::Rectangle<int> edgeHandleBounds(int row) const;
    int edgeHandleRowAt(juce::Point<int> pos) const;
    /** The row whose end handle the pointer is on (its resize cursor shows), or -1. */
    int getHoverEdgeRow() const noexcept { return hoverEdgeRow_; }
    bool isEdgeDragging() const noexcept { return gesture_.kind == Gesture::Kind::EdgeDrag; }
    /** Where the drum's end is drawn, in steps (it slides between positions). */
    double getEdgePosition(int pitch) const;
    bool isGhostFadeActive(int row, int step) const;
    /** The row's right-click menu: Length, Swing, Reset, and with a kit Hide pad and Show pad; applyRowMenuChoice runs
     *  one of its item ids. */
    juce::PopupMenu buildRowMenu(int pitch) const;
    void applyRowMenuChoice(int pitch, int itemId);
    void showRowMenu(int pitch, std::optional<juce::Rectangle<int>> screenAnchor);
    bool showContextMenuForKeyboardFocus() override;
    bool openColourForKeyboardFocus() override;
    /** The colour row `pitch` is drawn in now, and the glide an undo or a colour pick runs it through. */
    juce::Colour drawnRowColour(int pitch) const;
    RestoredColourGlide& colourGlide() noexcept { return *colourGlide_; }
    juce::String getTooltip() override;

    // ---- Selecting and copying cells (DrumMachineSelection.cpp, DrumMachineClipboard.cpp) ----
    int getSelectedCellCount() const noexcept;
    bool isCellSelected(int row, int step) const;
    bool isCopyDragging() const noexcept;
    /** False while a header control has the focus: the verbs below then leave the cells alone. */
    bool clipboardKeysActive() const;
    bool canCopySelection() const;
    bool canPasteSelection() const;
    /** Each acts on the selection, else the focus cell, and returns false when it changed nothing. Paste lands on the
     *  focused step, as many drums up or down as the focus moved since the copy; duplicate lands right after the
     *  block on its own drums. */
    bool copySelection();
    bool cutSelection();
    bool pasteSelection();
    bool duplicateSelection();
    bool selectAllCells();

    // ---- Ideas: starters, variations, randomize (DrumMachineIdeas.cpp) ----
    juce::Button& getIdeasButton() noexcept { return ideasButton_; }
    void openIdeasPanel();
    /** Fills the clip with `style`'s pattern, as one undo step (a grid that cannot hold it becomes a straight one). */
    void fillWithStarter(drumideas::Style style);
    /** Replaces the last beat (snare roll) or two (tom fill) of the clip's last bar, or of every 4th bar, as one step.
     */
    void addFill(drumideas::Fill fill, bool everyFourthBar);
    /** Replaces this clip's pattern with a take as one undo step; the clip stays open and a playing loop keeps going.
     */
    void pickTake(const std::vector<synth::MidiNote>& notes, int takeIndex);
    bool isChangedOutlineActive(int row, int step) const;
    /** Tests: a marked outline paints at full strength, however long ago it was marked. */
    void holdChangedOutlineForTest() noexcept { holdChangedForTest_ = true; }
    /** Gives the Ideas button the keyboard focus (the popover closed). */
    void focusIdeasButton();
    int getIdeasFocusReturns() const noexcept { return ideasFocusReturns_; }
    const juce::String& getLastAnnouncement() const noexcept { return lastAnnouncement_; }

    /** Tab from the grid: the header's controls in screen order, then the grid again (DrumMachineAccessibility.cpp). */
    EditorTabWalk& getTabWalk() noexcept { return *tabWalk_; }
    CardSegmentedSwitch& getViewSwitch() noexcept { return viewSwitch_; }
    /** The view switch's rect with clip `id` shown, for the piano roll to put its own in the same place. */
    juce::Rectangle<int> viewSwitchBoundsFor(synth::ClipId id);
    /** What the piano roll's header needs after the switch, with every control at full size or narrowed: the switch
     *  both views share is placed to leave that room. */
    void setRollRestWidths(std::pair<int, int> fullAndNarrow);
    HeaderMoreButton& getMoreButton() noexcept { return *moreButton_; }
    NoteLengthBox& getStepsCombo() noexcept { return stepsCombo_; }
    juce::ToggleButton& getShowAllButton() noexcept { return showAllButton_; }
    DrumRowLabels& getRowLabels() noexcept { return labels_; }
    bool isHitMotionActive(int row, int step) const;
    /** The scale the hit at (row, step) is drawn at right now (1 at rest). */
    float hitScaleForTest(int row, int step) const;
    /** The height (velocity, 0..127) the hit at (row, step) is drawn at right now: where an undo or redo is gliding it
     *  (DrumMachineMotion.cpp). Its rest value when nothing glides. */
    float drawnVelocityForTest(int row, int step) const;
    /** How opaque the hit's fill is drawn from the velocity glide alone (below 1 only in Reduce Motion's fade). */
    float velocityAlphaForTest(int row, int step) const;
    /** The accent tick's strength at (row, step), 0..1: it fades with the glide when an undo adds or takes the accent.
     */
    float accentTickForTest(int row, int step) const;
    bool isVelocityGlideActive() const noexcept { return velocityTween_.isAnimating(); }
    /** The blocks the cell's hits are drawn as right now (x and width as they stand in this component). */
    std::vector<drumblocks::Block> drawnBlocksForTest(int row, int step) const;
    /** The bar lines strictly inside the open clip, in beats from its start. */
    const std::vector<double>& barLineBeats() const;
    /** True while the blocks of a changed grid slide to their new places. */
    bool isBlockGlideActive() const noexcept { return blockTween_.isAnimating(); }
    /** Tests: slide the blocks as if the grid were on screen, and step the slide's clock. */
    void forceBlockGlideForTest(bool force) noexcept { blockTween_.forceAnimateForTest(force); }
    void stepBlockGlideForTest(double ms) { blockTween_.stepForTest(ms); }
    /** Tests: the easing of the focused hit in from the ring. */
    drumcell::FocusStepIn& focusStepInForTest() noexcept { return focusStepIn_; }
    /** Tests: run the velocity glide as if the grid were on screen, and step its clock. */
    void forceVelocityGlideForTest(bool force) noexcept { velocityTween_.forceAnimateForTest(force); }
    void stepVelocityGlideForTest(double ms) { velocityTween_.stepForTest(ms); }
    /** How many hits of the previous grid are still shrinking out. */
    int getLeavingHitCount() const noexcept { return static_cast<int>(leavingHits_.size()); }
    /** Test seam: makes every running hit motion `ms` older, standing in for the frames an off-screen grid never gets.
     */
    void ageHitMotionsForTest(double ms);
    /** True while the hit at (row, step) is flashing because the playhead reached it. */
    bool isFlashActive(int row, int step) const;
    /** Test seams: animate although the grid is off screen, and land every running motion. */
    static void setAnimateOffScreenForTest(bool animate);
    void finishMotionsForTest();
    /** Test seams: one tick of the edge scroll a drag held at the grid's or a lane's edge runs, and its state. */
    void tickEdgeScrollForTest(double dtSeconds = 1.0 / 30.0);
    bool isEdgeScrollRunningForTest() const noexcept;
    double getScrollYForTest() const noexcept { return scrollY_; }
    /** The header captions' rects, and where their words are drawn: right-justified inside the rect, one caption gap
     * (theme.metrics.captionGap) short of its right edge. textLeft/textRight are 0 for a caption the width dropped. */
    struct HeaderCaptionForTest {
        juce::String text;
        juce::Rectangle<int> rect;
        int textLeft = 0;
        int textRight = 0;
    };
    std::vector<HeaderCaptionForTest> headerCaptionsForTest() const;
    WheelScrollRouter& getWheelForTest() noexcept { return wheel_; }
    juce::Rectangle<int> getBackButtonBounds() const { return backButton_.getBounds(); }

    // ---- A pattern on a card instead of a clip on the timeline (DrumMachinePatternHost.cpp) ----
    /** Shows `host`'s pattern in pages, with no ruler, zoom, Back, view switch or Play clip. Call once, before the
     *  first openClip; `host` outlives this. */
    void setPatternHost(DrumPatternHost* host);
    /** The height that shows every row and open lane, now or once running motion has landed. */
    int patternHeight(bool landed) const noexcept;
    /** Runs `load`, which replaces the shown clip's content from outside, and follows it without an outline; `fade`
     *  cross-fades the grid. Any gesture in flight is dropped. */
    void swapPattern(const std::function<void()>& load, bool fade);
    /** The beat in the pattern that plays, or none while it does not. */
    void setPatternPlayhead(std::optional<double> beat);
    int getStepsPerPage() const;
    int getPageCount() const;
    int getPage() const noexcept { return page_; }
    void showPage(int page);
    /** Each is one undo step. Shifting moves every hit `direction` steps and wraps at the ends; false when empty. */
    bool shiftPattern(int direction);
    void randomizePattern(int seed);
    void setPatternSteps(int steps);
    /** Where the host puts its own controls: beside Hear notes in the tools row, and under the lane chips. */
    juce::Rectangle<int> patternToolsArea() const noexcept { return toolsArea_; }
    juce::Rectangle<int> patternToolsRightArea() const noexcept { return toolsRightArea_; }
    int patternToolsWidthOfOwn() const;
    juce::Rectangle<int> patternFieldsArea() const noexcept;
    /** The height of the two tool rows and the page row over the grid. */
    static int patternHeaderHeight();
    /** The step holding `beatInClip`, and the grid's controls in Tab order (its own cells are one more stop). */
    int stepOfBeat(double beatInClip) const;
    std::vector<juce::Component*> patternStops() { return tabStops(); }
    void repaintStep(int pitch, int step) { repaint(rectForKey(drumgrid::cellKey(pitch, step))); }

    // ---- juce::Component ----
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    void visibilityChanged() override;
    /** The header's captions and fields are measured with the theme's type size: a live switch lays them out again. */
    void lookAndFeelChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

protected:
    virtual void requestRepaintStrip(juce::Rectangle<int> strip) { repaint(strip); }

private:
    struct LaneSlot {
        DrumLane lane;
        float reveal = 1.0f;
        float from = 1.0f;
        float to = 1.0f;
    };
    struct Gesture {
        enum class Kind { None, PendingHit, Velocity, EdgeDrag, Stroke, BoxSelect, CopyDrag };
        Kind kind = Kind::None;
        Cell cell;
        int pitch = 0;
        int startVelocity = 0;
        int startY = 0;
        int previewVelocity = 0;
        bool shift = false;
        std::optional<int>
            previewLength; ///< an edge drag: the length it shows now, committed as is; none until it moved
        double startLength = 0.0;
        int startX = 0;
        bool erase = false;                           ///< a stroke: removes the hits it passes (else adds)
        int strokeVelocity = 0;                       ///< a stroke: the loudness of the hits it adds
        juce::Point<float> lastPos;                   ///< a stroke: the last pointer sample
        double lastAuditionMs = 0.0;                  ///< a stroke: when it last auditioned
        std::vector<std::pair<int, int>> strokeCells; ///< a stroke: (pitch, step) in the order passed
        std::set<drumgrid::CellKey> strokeKeys;
        bool moved = false; ///< a box or copy drag: past the drag threshold
        int dRow = 0;       ///< a copy drag: how far the pointer is from the pressed cell
        int dStep = 0;
    };
    class StateProbe;
    struct EdgeSlide {
        double from = 0.0;
        double to = 0.0;
    };
    /** One lane under the grid with its reveal (0 folded, 1 grown); `from` and `to` are the motion's ends. */
    struct LaneBand {
        std::unique_ptr<DrumHitLane> lane;
        float reveal = 0.0f;
        float from = 0.0f;
        float to = 0.0f;
    };
    struct HitMotion {
        double startMs = 0.0;
        bool growing = true;
        drumgrid::CellHits hits;
        bool settling = false; ///< a dropped copy: brightens from its preview instead of growing
    };
    /** A hit of the previous grid shrinking out at its old place after the resolution changed (an undo or redo across
     *  a finer grid): it cannot live in hitMotions_, whose keys are steps of the current grid. */
    struct LeavingHit {
        int pitch = 0;
        double startBeat = 0.0; ///< from the clip's start
        double lengthBeats = 0.0;
        double shownShare = 1.0; ///< how much of a step its cell shows
        drumgrid::CellHits hits;
        double startMs = 0.0;
    };

    // DrumMachineComponent.cpp
    const synth::Clip* clip() const;
    double beatsPerBar() const;
    int wholeStepsPerBar() const; ///< the cells nearest one bar, at least one
    /** The cells of a grid with this step on the open clip; the same lifetime as cellGrid(). */
    const synth::DrumCellGrid& cellsOf(double stepBeats) const;
    void showGridChoice();
    void syncLanes(bool animate);
    bool pullKitRows();
    void noteRowColours(const KitRows& fresh); // called by every pull, so only an undo or a colour pick eases
    void addKitPadItems(juce::PopupMenu& menu, int pitch) const;
    bool applyKitPadChoice(int pitch, int itemId);
    void refreshShowAllButton();
    void layoutRows();
    void pushRowsToLabels();
    void requestClose();
    void fitViewToClip();

    // DrumMachineGeometry.cpp
    int rowTop(int slotIndex) const noexcept;
    int rowHeightOf(const LaneSlot& slot) const noexcept;
    int slotIndexForRow(int row) const noexcept;
    double maxScrollY() const noexcept;
    bool setScrollY(double y);
    int stepAtX(double x) const noexcept;
    juce::Rectangle<int> columnStrip(int step) const;
    void ensureCellVisible(Cell cell, bool horizontal = true, bool vertical = true);
    double scrollPosition(int axis) const noexcept;
    void scrollAxisBy(int axis, double deltaPx);
    void notifyViewChanged();
    void zoomHorizontalAroundX(double factor, double anchorGridX);
    void zoomVerticalAround(double factor);
    bool rowSilenced(int pitch) const;

    // DrumMachineEdit.cpp
    // On the empty grid record() makes the clip first (DrumMachineEdit.cpp).
    void record(const std::function<void(synth::ClipId)>& mutation, bool outlineChange = false);
    void recordSetting(const std::function<void(synth::TimelineDoc&, synth::ClipId)>& setting);
    bool followDraft(bool restored);
    void setupDraftLook();
    void syncDraftControls();
    void presentDraft(bool animate);
    void paintDraftOutline(juce::Graphics& g);
    void resetForOpen();
    void showOpened();
    void addHit(int pitch, int step, int velocity);
    void removeHits(int pitch, int step);
    void setCellVelocity(int pitch, int step, int velocity);
    void toggleAccent(int pitch, int step);
    void toggleHit(int pitch, int step, bool accent);
    void setDrumStep(const juce::String& name);
    void setMuted(int pitch, bool muted);
    void setSoloed(int pitch, bool soloed);
    void audition(int pitch, int velocity);
    void hearEdit(int pitch, int velocity); ///< audition, when Hear notes while editing is on
    bool isPastRowEnd(int pitch, int step) const;
    void rebuildCells(bool animate = true);

    // DrumMachineBlocks.cpp
    using CellIndex = std::unordered_map<drumgrid::CellKey, drumgrid::CellHits>;
    float cellRadius(double stepBeats) const;
    std::vector<drumblocks::Block> restingBlocks(drumgrid::CellKey key, const drumgrid::CellHits& hits,
                                                 const synth::DrumCellGrid& cells) const;
    void glideBlocks(const CellIndex& previous, const synth::DrumCellGrid& previousCells);
    void startGridFade(const CellIndex& previous, const synth::DrumCellGrid& previousCells);
    float gridFade() const;
    void forgetVelocityGlides(drumgrid::CellKey key);
    juce::Point<float> drawnHit(synth::NoteId id, int velocity) const;
    float accentTick(const drumgrid::CellHits& hits) const;

    // DrumMachineMotion.cpp
    bool motionAllowed() const;
    void beginHitMotion(drumgrid::CellKey key, bool growing, const drumgrid::CellHits& hits, double delayMs = 0.0);
    void beginFlash(drumgrid::CellKey key);
    void startMotionClock();
    void tickMotion();
    float hitScaleAt(drumgrid::CellKey key, float& alphaOut) const;
    float flashAmount(drumgrid::CellKey key) const;
    void startRowMotion();
    juce::Rectangle<int> rectForKey(drumgrid::CellKey key) const;
    /** The cell rectangle of row `row` for a span of the clip, whatever grid the span was cut on. */
    juce::Rectangle<int> cellRectForSpan(int row, double startBeatInClip, double lengthBeats) const;
    void startLeavingHits(const CellIndex& previous, const synth::DrumCellGrid& previousCells);
    float leavingProgress(const LeavingHit& hit) const;
    void paintLeavingHits(juce::Graphics& g, const LaneSlot& slot, int row);
    void finishRowMotion();

    // DrumMachinePainting.cpp
    void paintToolbar(juce::Graphics& g);
    void paintCells(juce::Graphics& g);
    /** What the pieces of one cell's painting share. */
    struct CellPaint {
        drumgrid::CellKey key = 0;
        drumgrid::CellKey hitKey = 0; ///< the cell whose hit is drawn: this one, or for a ghost the cell it repeats
        int step = 0;
        bool ghost = false;
        float leaving = -1.0f; ///< 0..1 progress of a previous-grid hit shrinking out; -1 for a cell of this grid
        int pitch = 0;
        juce::Rectangle<float> area;
        double shownShare = 1.0; ///< how much of its step the cell shows: less for one its bar or the clip's end cuts
        float radius = 0.0f;
        float rowAlpha = 1.0f;
        bool dense = false; ///< plain rectangles: rounded corners and marks would eat a cell this small
        drumgrid::CellHits hits;
    };
    CellPaint cellToPaint(const LaneSlot& slot, int row, int step) const;
    drumgrid::CellHits hitsToPaint(const CellPaint& cell, int row) const;
    void paintRowBases(juce::Graphics& g, const LaneSlot& slot, int row, const std::vector<CellPaint>& cells);
    void paintCellBase(juce::Graphics& g, const CellPaint& cell, const synth::DrumCellGrid& cells, bool empty);
    void paintCell(juce::Graphics& g, const CellPaint& cell);
    void paintCellHit(juce::Graphics& g, const CellPaint& cell);
    juce::Path paintCellBlocks(juce::Graphics& g, const CellPaint& cell, const juce::AffineTransform& scaled,
                               float alpha, float fillAlpha);
    /** DrumMachineMarks.cpp: the marks of one hit, drawn in `area` (the cell, in the hit's scaled space) pulled in by
     *  `inset` px. */
    void paintCellMarks(juce::Graphics& g, juce::Rectangle<float> area, const DrumCellMarks& marks, float alpha,
                        const CellPaint& cell, float inset);
    /** The cell key that shows the keyboard ring now, if any. */
    std::optional<drumgrid::CellKey> focusRingKey() const;
    void paintPlayhead(juce::Graphics& g);
    void paintLaneCaption(juce::Graphics& g);
    void layoutToolbar();
    int gridBoxWidth(bool compact);
    int swingFieldWidth() const;

    // DrumMachineGroove.cpp
    void setupGroove();
    void refreshGroove();
    void setupSwing();
    void commitSwingField();
    void showSwing();
    void setupHumanise();
    void commitHumaniseField();
    void showHumanise();
    int humaniseFieldWidth() const;
    void flushSwungFlashes(double relativeBeat);
    void flashStepHits(int step);

    // DrumMachineClipExtras.cpp
    void setupClipExtras();
    void commitClipAmount(const CardStepper& field);
    synth::Clip::DrumRow rowSettings(int pitch) const; ///< the defaults when the drum has none of its own
    void showClipAmounts();
    void syncClipExtras();
    void refreshClipExtras();
    int headerExtrasWidth(int shown, int gap) const;
    void placeHeaderExtras(juce::Rectangle<int>& row, int shown, int gap);
    void layoutLaneFields(juce::Rectangle<int> area);
    void paintClipCaptions(juce::Graphics& g, bool header);
    void addMoveToMenu(juce::PopupMenu& menu);
    void refreshPassMarks(bool snap);

    // DrumMachineLanes.cpp
    void setupLanes();
    void refreshLane();
    void recolourRows();
    void openRowColourPicker(int pitch, std::optional<juce::Rectangle<int>> screenAnchor);
    void commitLane(DrumLaneKind kind, const std::vector<DrumHitLane::Hit>& changed);
    void layoutBottom();
    void startLaneMotion();
    int laneUnitHeight() const noexcept;
    int laneHeightOf(DrumLaneKind kind) const noexcept;
    int laneViewportCap() const noexcept;
    int laneViewportHeight() const noexcept;
    int gridHeight() const noexcept;
    juce::Range<int> stepXRange(int step) const;
    // ---- Bar lines (DrumMachineGeometry.cpp, DrumMachinePainting.cpp) ----
    bool isBarLine(double beatInClip) const;
    std::pair<int, int> barLineInsets(int width, int inset, double startBeatInClip, double lengthBeats) const;
    std::vector<drumblocks::BarCut> barCutsIn(int step, const synth::DrumCellGrid& cells) const;
    std::vector<float> barLineXs() const;
    void paintBarLines(juce::Graphics& g);

    // DrumMachineEdgeScroll.cpp
    bool gridDragFollows() const noexcept;
    void trackGridDrag(juce::Point<int> pointer);
    void trackLaneDrag(DrumHitLane& lane, juce::Point<int> pointer, juce::Point<int> press);
    void edgeScrollTick();
    void stopEdgeScroll();

    // DrumMachineRowLength.cpp
    double ownStepBeats(const synth::OwnStep& own) const;
    double swungCells(int pitch, int step, double offset) const;
    DrumCellMarks marksOf(int pitch, int step, const drumgrid::CellHits& hits) const;
    double swingDelayAt(int step) const;
    const synth::DrumCellGrid& rowLengthCells(int pitch) const;
    double rawRowEndBeats(int pitch) const;
    double shownRowLengthBeats(int pitch) const;
    double rawRowLength(int pitch) const;
    double storedRowLength(int pitch) const;
    double shownRowLength(int pitch) const;
    double shownRowEndBeats(int pitch) const;
    int repeatedStep(int pitch, int step) const;
    double displayedEdge(int pitch) const;
    int wholeRowEdge(int pitch, int direction) const;
    void setRowPreview(int pitch, std::optional<int> steps);
    void syncRowLengths(bool animate);
    void startEdgeSlide();
    void updateEdgeHover(juce::Point<int> pos);
    void clearRowLengthState();
    void beginEdgeDrag(int row);
    void dragEdgeTo(double x);
    bool handleRowLengthKey(const juce::KeyPress& key);
    bool isRowLengthKey(const juce::KeyPress& key) const;
    int keyboardRowPitch() const;
    float ghostFadeAt(drumgrid::CellKey key) const;
    void paintRowEdges(juce::Graphics& g);

    // DrumMachineIdeas.cpp
    void setupIdeas();
    drumideas::Grid ideaGrid() const;
    DrumIdeasContext ideasContext() const;
    void applyIdeaNotes(std::vector<synth::MidiNote> notes, const std::function<void(synth::ClipId)>& setGrid,
                        const juce::String& announcement, int drumStyle = -1);
    void markChanged(const std::vector<drumideas::ChangedCell>& cells);
    void outlinePatternChange(const std::vector<synth::MidiNote>& now);
    float changedAmount(drumgrid::CellKey key) const;
    void announce(const juce::String& text);

    // DrumMachineMouse.cpp
    void endGesture(bool commit);

    // DrumMachineLink.cpp
    /** The cell's hits as shown, with any live drag's value; the stored notes are `cells_`, which every write reads. */
    drumgrid::CellHits shownHits(int pitch, int step) const;
    drumgrid::CellHits shownHits(drumgrid::CellKey key) const;
    void linkGridDragToLane();
    void showLanePreview();
    juce::String describeHitTooltip(Cell cell) const;

    // DrumMachineAccessibility.cpp
    void attachStateProbe();
    void setupTabWalk();
    std::vector<juce::Component*> tabStops();
    void showLandedStop(juce::Component& stop);
    void leaveDepartingRow();
    bool handleRowControlKey(const juce::KeyPress& key, juce::Component& stop);

    // DrumMachineSelection.cpp
    std::set<drumgrid::CellKey> actionCells() const;
    int hitCellsIn(const std::set<drumgrid::CellKey>& cells) const;
    void setSelection(std::set<drumgrid::CellKey> cells, bool animate = true);
    void clearSelection(bool animate = true);
    void resetSelection();
    void pruneSelection();
    std::set<drumgrid::CellKey> cellBox(Cell a, Cell b) const;
    Cell clampedCellAt(juce::Point<int> pos) const;
    void beginBoxSelect(Cell cell, juce::Point<int> pos, bool additive);
    void updateBoxSelect(juce::Point<int> pos);
    void endBoxSelect(const Gesture& box, bool commit);
    void announceSelection();
    bool extendSelection(int dRow, int dStep);
    bool handleSelectionKey(const juce::KeyPress& key);
    void removeSelectedHits();
    void paintSelection(juce::Graphics& g);

    // DrumMachineClipboard.cpp
    DrumCopyBlock captureBlock(const std::set<drumgrid::CellKey>& cells) const;
    DrumCopyPlan planCopies(const DrumCopyBlock& block, double anchorBeat, int rowDelta) const;
    int pasteRowDelta(const DrumCopyBlock& block) const;
    void focusCopiedDrum();
    int applyCopies(const DrumCopyPlan& plan, bool fromDrag);
    void selectPlacedCopy(const DrumCopyPlan& plan, bool keepRow);
    void beginCopyDrag(Cell cell, juce::Point<int> pos);
    double copyDragBeat(const Gesture& drag) const;
    void updateCopyDrag(juce::Point<int> pos);
    void endCopyDrag(const Gesture& drag, bool commit);
    void fadeOutCopyPreview();
    void paintCopyPreview(juce::Graphics& g);
    void paintCopyHint(juce::Graphics& g);

    // DrumMachineStroke.cpp
    void beginStroke(const Cell& first, bool erase, int velocity, juce::Point<float> pos);
    void extendStroke(juce::Point<float> pos);
    void visitStrokeCell(const Cell& cell);
    void commitStroke(const Gesture& stroke);
    void cancelStroke(const Gesture& stroke);
    bool carryFocus(int dStep);
    void paintStrokeOutline(juce::Graphics& g, juce::Rectangle<float> area, float radius) const;

    // DrumMachineAccessibility.cpp
    juce::String describeHitSettings(int pitch, int step) const;
    juce::String describeRowSettings(int pitch) const;
    juce::String describeFocusCell() const;

    // DrumMachineKeys.cpp
    bool matchesAction(const juce::KeyPress& key, const juce::String& actionId, const juce::KeyPress& fallback) const;
    bool moveFocus(int dRow, int dStep);
    bool nudgeFocusedVelocity(int delta);
    void announceFocus();

    // DrumMachinePreview.cpp
    void flashSkippedSteps(int previous, int step);
    bool showsPlayhead() const noexcept { return playing_ || isClipPreviewing(); }
    void refreshClipLoopShortcut();

    // DrumMachinePatternHost.cpp
    void layoutPatternToolbar();
    void paintPatternToolbar(juce::Graphics& g);
    void paintAddedHits(juce::Graphics& g, const LaneSlot& slot, int row, const std::vector<CellPaint>& cells);
    float patternHitShare(drumgrid::CellKey key) const;
    void followPattern(bool sameGrid);
    void splitWrappedGlides();
    void capturePatternGrid();
    juce::Rectangle<int> patternGridArea() const noexcept;

    DrumPatternHost* host_ = nullptr;
    int page_ = 0;
    bool followsNotes_ = false; ///< the next rebuild matches hits by note, so moved ones slide
    juce::Rectangle<int> toolsArea_, toolsRightArea_;
    synth::TimelineDoc* doc_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    synth::TransportService* transport_ = nullptr;
    const ShortcutManager* shortcuts_ = nullptr;
    bool scrollInverted_ = false;
    bool zoomScrollInverted_ = false;

    synth::ClipId clipId_;
    std::unique_ptr<DrumMachineDraft> draft_; // the empty grid, kept while the clip made from it is shown
    std::unique_ptr<DrumDraftLook> look_;     // made by the constructor
    TimelineViewState view_;
    int rulerBandHeight_ = 0;
    double scrollY_ = 0.0;
    bool showAll_ = false;
    KitRows kitRows_;
    std::unique_ptr<RestoredColourGlide> colourGlide_; // made by the constructor
    bool hasKit_ = false;

    std::vector<LaneSlot> slots_;
    std::vector<int> rowTops_;
    std::unordered_map<drumgrid::CellKey, drumgrid::CellHits> cells_;
    synth::DrumCellGrid shownCells_;          ///< the grid `cells_` was built on
    std::uint32_t shownTempoMapRevision_ = 0; ///< the tempo map `cells_` was built on
    struct CellGridCache {
        double clipStart = 0.0;
        double clipLength = -1.0;
        const synth::TransportService* transport = nullptr;
        std::uint32_t tempoMapRevision = 0;
        std::map<double, synth::DrumCellGrid> byStep;
        std::optional<std::vector<double>> barLines;
        double barLinesBeatsPerBar = 0.0;
    };
    mutable CellGridCache gridCache_;
    Cell focus_{0, 0};
    Gesture gesture_;
    std::unique_ptr<DrumSelection> selection_;    // made by the constructor
    std::unique_ptr<EdgeScrollTimer> edgeScroll_; // forward declared: keeps the header narrow
    DrumHitLane* edgeLane_ = nullptr;             ///< the lane whose ramp is held at an edge, or null for the grid

    double swing_ = synth::Clip::kStraightSwing;
    int selectedPitch_ = kDefaultSelectedPitch;
    double humanise_ = 0.0;
    bool swingGesture_ = false;
    bool humaniseGesture_ = false;
    std::vector<int> pendingSwung_; ///< swung steps the playhead entered whose hits have not reached their time yet

    std::map<int, int> rowPreview_;   ///< pitch -> length an edge drag is showing
    std::map<int, double> shownEnds_; ///< pitch -> its end in beats as of the last sync (0 follows the clip)
    std::map<int, EdgeSlide> slides_; ///< edges, in beats, moving from `from` to `to`; slideT_ is their eased progress
    float slideT_ = 1.0f;
    std::unordered_map<drumgrid::CellKey, double> ghostFades_; ///< ghosts a shortened drum is fading in
    int hoverEdgeRow_ = -1;
    std::optional<juce::Point<int>> hoverPos_; ///< the pointer while it is over the grid, for the stacked-hits tooltip
    AnimationDriver edgeAnim_;

    double playheadBeat_ = 0.0;
    int playheadLineX_ = 0;
    bool hasPlayheadX_ = false;
    int playStep_ = -1;
    bool playing_ = false;

    std::unordered_map<drumgrid::CellKey, HitMotion> hitMotions_;
    std::vector<LeavingHit> leavingHits_;
    std::unique_ptr<juce::Component> stateProbe_; ///< a hidden child that reports the grid to test mode
    std::set<drumgrid::CellKey> settledKeys_;     ///< cells a stroke just wrote: their preview motion carries on
    std::unordered_map<drumgrid::CellKey, double> flashes_;
    std::unordered_map<drumgrid::CellKey, double>
        changed_; ///< cells a pattern change touched, by the time they were marked
    bool holdChangedForTest_ = false;
    std::vector<synth::MidiNote> seenNotes_; ///< the clip's notes at the last refresh
    RestoreWatch restoreWatch_;              ///< tells a refresh inside or after an undo or redo
    bool glideRestore_ = false;              ///< true while refreshFromDoc handles an undo or redo: values glide
    /** The drawn velocity of each hit (x) and accent tick strength (y), keyed by note: an undo or redo that changes a
     *  hit's velocity eases the fill and the tick to the restored value (DrumMachineBlocks.cpp). */
    KeyedPointTween velocityTween_{*this};
    drumcell::FocusStepIn focusStepIn_{*this}; ///< keyed by cell (drumgrid::cellKey)
    KeyedRectTween blockTween_{*this};         ///< each hit's block (`drumblocks::Block::shape`), keyed by note
    bool gridChanged_ = false;                 ///< the last rebuild changed the step
    synth::DrumCellGrid fadingCells_; ///< the grid the cells under the blocks fade out from, and the ones with a hit
    std::set<drumgrid::CellKey> fadingHits_;
    bool ownEditPending_ = false; ///< the next refresh follows this grid's own click or stroke
    double staggerTailMs_ = 0.0;
    bool staggerNext_ = false;
    int ideasFocusReturns_ = 0;
    juce::Component::SafePointer<DrumIdeasPanel> ideasPanel_; ///< the open popover, told of every change to the clip
    std::shared_ptr<void> ideasRestoreHook_;                  // re-reads the panel once an undo or redo has settled
    juce::String lastAnnouncement_;
    AnimationDriver changeAnim_;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver motionAnim_;
    AnimationDriver rowAnim_;
    AnimationDriver laneAnim_;
    WheelScrollRouter wheel_;
    std::optional<juce::Point<double>> flyGoal_; ///< where the keyboard's scroll will rest, in px, while wheel_ runs it

    ClipsBackButton backButton_{"Close the drum machine and go back to the clips (Esc)"};
    CardSegmentedSwitch viewSwitch_;
    NoteLengthBox stepsCombo_;
    juce::ToggleButton showAllButton_{"Show all drums"}; // a toggle pill, like the card's Show all chip
    juce::TextButton ideasButton_{"Ideas"};
    std::unique_ptr<HeaderMoreButton> moreButton_;
    std::pair<int, int> rollRest_{0, 0};
    void fillMoreMenu(juce::PopupMenu& menu);
    std::unique_ptr<ClipLoopPreview> clipLoop_;
    std::unique_ptr<HearNotes> hearNotes_;
    std::unique_ptr<CardStepper> swingOwner_, humaniseOwner_; // held by pointer: keeps the header narrow
    std::unique_ptr<DrumClipExtras> extras_;
    CardStepper& swingField_;
    CardStepper& humaniseField_;
    LaneChipRow chips_;
    std::unique_ptr<EditorTabWalk> tabWalk_; // UI/Layout/EditorTabWalk.h
    std::array<LaneBand, kDrumLaneKindCount> bands_;
    std::unique_ptr<DrumLaneScroller> laneScroller_; // the lanes' parent: declared after them, destroyed first
    DrumRowLabels labels_;
    juce::Rectangle<int> nameBounds_, stepsCaptionBounds_, swingCaptionBounds_, forBounds_;
    juce::Rectangle<int> humaniseCaptionBounds_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumMachineComponent)
};

} // namespace synth::ui
