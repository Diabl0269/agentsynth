#pragma once

#include "Mixer/TrackPresetManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportNudge.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/DetachablePanelHost/DockBackSlot.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include "UI/Layout/FadeOutPicture.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthBox.h"
#include "UI/Layout/ReorderDrag/ReorderCancelKey.h"
#include "UI/Layout/ReorderDrag/ReorderDragAnimator.h"
#include "UI/Layout/ReorderDrag/ReorderFramePump.h"
#include "UI/Layout/ScrollTween.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/Layout/SidePane/SidePaneToggleButton.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"
#include "UI/Timeline/ClipSelectionModel.h"
#include "UI/Timeline/CursorGlide/TimelineCursorGlide.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/FollowPlayheadButton.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelineClipboardClip.h"
#include "UI/Timeline/TimelinePlayheadOverlay.h"
#include "UI/Timeline/TimelineRoutingPane/TimelineRoutingPane.h"
#include "UI/Timeline/TimelineRowLayout.h"
#include "UI/Timeline/TimelineRulerComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include "UI/Timeline/TimelineViewState.h"
#include <array>
#include <functional>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui::viewport_drag_scroll {
class ViewportDragFollower;
}

class AppUndoManager;  // Forward declaration (Source/AppUndoManager.h)
class ShortcutManager; // Forward declaration (Source/ShortcutManager/ShortcutManager.h)

namespace synth {
class TransportService;
class Metronome; // Forward declaration (Source/Transport/Metronome.h)
namespace ui {
class EditToolStrip;        // Forward declaration (Source/UI/Timeline/EditToolStrip.h)
class ClipSizingButton;     // Forward declaration (Source/UI/Timeline/ClipSizingButton.h)
struct TimelineShapePopups; // Forward declaration (TimelineShapePopups.h)
class DrumMachineComponent;
class KeyRing; // Forward declaration (Source/UI/Layout/KeyRing.h): kept out of this widely included header
struct DrumMachineHost;
struct AudioClipEditorHost;
class AudioClipEditorComponent;
class ModMatrixPicker;      // Forward declaration (Source/UI/Graph/ModMatrixPicker.h): the add-automation picker
class TimelineSectionStrip; // Forward declaration (Source/UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h)
class TempoLane;            // Forward declaration (Source/UI/Timeline/TempoLane/TempoLane.h)
template <typename Id>
class ListSelectionModel; // Forward declaration (Source/UI/Timeline/ListSelectionModel.h): keeps its reach low
} // namespace ui
} // namespace synth

// Bottom-docked timeline panel: ruler, grid, zoom/scroll, snap selector, click-to-seek/
// drag-to-loop.
//
// MainComponent docks this full-width, above the status bar, toggled via the toolbar button /
// Cmd+J shortcut and slid in/out through the same coordinated AnimationDriver that already
// animates the library/AI panels (see MainComponent::beginPanelSlide()). This class owns
// none of that: it is layout + paint, with no timer and no animation of its own — updateFromTransport()
// is driven by MainComponent's EXISTING 10 Hz timer, and the only timer anywhere under this panel
// is the playhead overlay's, which runs only while the transport plays (see
// TimelinePlayheadOverlay.h and docs/layout/animation.md).
//
// resized() lays out three regions:
//   - transport bar strip   (top,    Metrics::timelineTransportBarHeight) — houses the snap
//     selector and synth::ui::TimelineTransportBar (play/stop/record/loop + BPM/time-sig editors
//     + the bar:beat readout), left-aligned in the rest.
//   - track-header column   (left,   Metrics::timelineTrackHeaderWidth)
//   - lanes/ruler area      (remainder) — TimelineSectionStrip (Metrics::timelineSectionStripHeight) and
//     TimelineRulerComponent (Metrics::timelineRulerHeight) docked at its top, a bar/beat grid painted directly below.
//
// The panel has no resize affordance of its own: the bottom dock's top-edge handle resizes the whole dock.
// The single TimelineViewState (beat<->pixel mapping — zoom, scroll, snap) is owned here and shared by reference
// with the ruler; getViewState() exposes it so every consumer maps beats to pixels identically.
// Headless-safe: paint()/resized() fall back to literal colours when the themed LnF is absent.
namespace synth::ui {
class TrackDropPreview;
class TrackFolderFold;
class TrackFreezeUi; // UI/Timeline/TrackFreezeUi.h
class TimelineTakeLanes;
class TimelineViewFit;
class TimelinePanelComponent
    : public juce::Component
    , public DockBackSlot
    , public synth::TimelineDoc::Listener // public: a channel strip's M re-runs it (MainComponentSetupTimeline.cpp)
    , private juce::ChangeListener
    // ONE shared timer for the header column's channel-chip meters -- see timerCallback() below.
    , private juce::Timer {
public:
    TimelinePanelComponent();
    ~TimelinePanelComponent() override;

    void paint(juce::Graphics& g) override;
    // Focus-region outline, drawn OVER children (see its definition in TimelinePanelLayout.cpp).
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void focusLost(FocusChangeType) override;
    KeyRing& getTopBarKeysForTest() noexcept { return *topBarKeys_; }
    /** Focuses this panel, top bar ring on the transport's Play button. False when no top bar stop shows. */
    bool focusTransportBar();
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // Wheel = horizontal scroll; Cmd+wheel = zoom around the cursor (modifier table: TimelinePanelLayout.cpp).
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    // Non-owning; may be null (tests, or before MainComponent finishes wiring).
    void setTransport(synth::TransportService* transport);

    void setMetronome(synth::Metronome* metronome); // Non-owning; may be null.

    // Called from MainComponent's 10 Hz timer, only while this panel is visible; adds no timer of its own.
    void updateFromTransport(const synth::TransportService::PositionSnapshot& snapshot, double outputLatencySeconds);

    // Non-owning. Restores/persists the snap-selector choice, forwards to the transport bar and the
    // piano roll for their own prefs, and runs reloadPianoRollAppearancePrefs() once -- see its
    // definition in TimelinePanelLayout.cpp.
    void setApplicationProperties(juce::ApplicationProperties* props);

    // Reads the roll's appearance prefs (key-label density, note-colour overrides) and pushes them
    // into the roll. A no-op with no ApplicationProperties installed. Public so a live settings
    // change can re-push without a restart -- see its definition in TimelinePanelLayout.cpp.
    void reloadPianoRollAppearancePrefs();

    // Non-owning; may be null (before this is called, the panel is an inert shell with an empty
    // header column). See its definition in TimelinePanelComponent.cpp for the listen/rebuild contract.
    void setTimelineDoc(synth::TimelineDoc* doc);
    synth::TimelineDoc* getTimelineDoc() const noexcept { return doc_; }

    // Non-owning. Must be set before (or at the same time as) setTimelineDoc for the first build to
    // be fully wired -- see its definition in TimelinePanelTrackHeaders.cpp.
    void setTrackHeaderHost(TrackHeaderHost* host);

    // Non-owning; may be null (mutations then apply directly, off the undo stack). Forwarded to the
    // clip-lane area, making every clip drag/trim/split/duplicate/delete ONE undo step -- see its
    // definition in TimelinePanelComponent.cpp for why.
    void setUndoManager(AppUndoManager* undoManager);

    // The clip lane area and the selection model behind it. The panel owns the selection
    // model; the lane area only holds a reference to it (see TimelineClipLaneArea's ctor).
    synth::ui::ClipSelectionModel& getClipSelection() noexcept { return clipSelection_; }
    synth::ui::TimelineClipLaneArea& getClipLaneArea() noexcept { return clipLaneArea_; }
    bool revealClip(synth::ClipId id); // scrolls to the clip and selects it; false when the doc has none
    synth::TakeLaneId recordLaneFor(synth::TrackId track) const; // the lane picked to record into, else invalid
    // const overload: MainComponent::resolveEditSurface() is const; it only compares addresses.
    const synth::ui::TimelineClipLaneArea& getClipLaneArea() const noexcept { return clipLaneArea_; }

    // ---- Edit tools (the Cubase-style tool row — see EditTool.h) ----
    // ONE active tool for the whole timeline (lanes and roll): see setActiveTool() in TimelinePanelStrips.cpp.
    void setActiveTool(EditTool tool);
    /** "Range tool (2)" when a tool is picked and the Settings switch is on; the app shows it in the status bar. */
    std::function<void(const juce::String&)> onToolHint;
    EditTool getActiveTool() const noexcept { return activeTool_; }
    /** The strip button for a tool. Never null once the panel is constructed. */
    juce::DrawableButton* getToolButton(EditTool tool) const noexcept;
    EditToolStrip& getToolStrip() noexcept { return *toolStrip_; }
    /** Every button this panel owns that has a keyboard shortcut, with its action id: the hint overlay's targets. */
    std::vector<std::pair<juce::Component*, juce::String>> getShortcutHintTargets();

    // ---- Draw shapes and the lane range (TimelinePanelShapes.cpp) ----
    void setDrawShape(DrawShape shape);
    DrawShape getDrawShape() const noexcept { return drawShape_; }
    /** Picks Draw and `shape`, and stamps it over the lane range when there is one: a shape button or key. */
    void pickDrawShape(DrawShape shape);
    /** The Draw tool button: shows the current shape, opens the flyout (corner click, hold or shape-menu key). */
    DrawPenButton& getDrawPenButton() noexcept;
    /** Opens the pen's shape flyout (a toggle: a second call closes it). */
    void openShapeFlyout();
    TimelineAutomationLanes& getAutomationLanes() noexcept { return automationLanes_; }
    const TimelineAutomationLanes& getAutomationLanes() const noexcept { return automationLanes_; }

    // ---- Clip clipboard (Cmd+C/V/D on the TimelineClips surface) ----
    // See TimelinePanelClipClipboard.cpp for why this panel owns the clipboard.

    // Copies the CURRENTLY SELECTED clips (notes, name, length, muted flag, audio fields), with
    // starts RELATIVE to the earliest selected clip's start, into an internal clipboard, replacing whatever was
    // there. Returns false (clipboard untouched) when nothing is selected or there's no doc.
    bool copySelectedClips();
    // True once copySelectedClips() has captured at least one clip and nothing has cleared it
    // since — getCommandInfo's Paste-active gate for the TimelineClips surface.
    bool canPasteClips() const noexcept { return !clipClipboard_.empty(); }
    // Inserts every clipboard clip back onto its original track (or the doc's first track of a
    // matching kind — see the definition), re-based so the EARLIEST clip lands at the transport's
    // CURRENT position and every other clip keeps its relative offset. One recordTimelineChange for
    // the whole paste; the pasted clips end up selected. Returns false (no-op) when the clipboard is
    // empty, there's no doc, or every clip was skipped. `growSection` (Option) grows a section instead of trimming.
    bool pasteClipsAtPlayhead(bool growSection = false);
    // repeatSelectedClips(1): one copy of the whole selection, starting where the selection ends, in one
    // recordTimelineChange; the new clips end up selected. Returns false when nothing is selected or there's no doc.
    bool duplicateSelectedClips();

    // copySelectedClips() followed by deleting the selection, as ONE recordTimelineChange — so
    // undo brings a cut back in a single step, and the clipboard survives it. Returns false
    // (nothing copied, nothing deleted) when the copy half fails.
    bool cutSelectedClips();
    // Whether Cut/Copy have anything to act on — the getCommandInfo gate for both.
    bool canCutClips() const noexcept;
    // Whether ANY clip is selected. Same answer as canCutClips today; a separate name because the
    // commands that ask (Duplicate, Repeat) are asking about the selection, not about the
    // clipboard, and the two should be free to diverge.
    bool hasClipSelection() const noexcept;
    // Selects every clip on every track (Cmd+A on the clip-lane surface). Returns false when
    // there's no doc or the arrangement has no clips at all.
    bool selectAllClips();
    // Cubase's "Repeat": `count` back-to-back copies of the selection BLOCK, as ONE
    // recordTimelineChange for the whole repeat -- see its definition for the tiling rule. Returns
    // false when `count` is < 1, there's no doc/selection, or nothing could be created.
    bool repeatSelectedClips(int count);
    // Whether the clip lanes hold a live Range-tool range — Copy/Cut then act on it, not the selection.
    bool hasRangeSelection() const;
    // Captures the range's contents, clipped to its edges, into the clip clipboard. False if nothing.
    bool copyRange();
    // copyRange() then deletes the range as ONE recordTimelineChange. False when the copy fails.
    bool cutRange();

    // ---- Clip editors: each swaps the lanes for one on clip `id`; no-op if it is not live ----
    void openClipEditor(synth::ClipId id);
    void openPianoRoll(synth::ClipId id);
    void closePianoRoll();
    void closeClipEditor(); // whichever editor is open
    void openDrumMachine(synth::ClipId id);
    bool openDrumMachineOnTrack(synth::TrackId trackId);
    void closeDrumMachine();
    void timeSignatureChanged(); // call at once, not on the next poll: an open drum grid moves its cells
    void openAudioClipEditor(synth::ClipId id);
    void closeAudioClipEditor();
    synth::ui::AudioClipEditorComponent& getAudioClipEditor() const noexcept;
    juce::Rectangle<int> toastArea() const; // where a toast may sit: the panel, above the audio editor's strip
    bool splitAtPlayhead(); // cuts the open audio editor's pieces, else the selected clips; false with no song
    bool clipEditorOpen() const noexcept; // THE test for "an editor covers the clip lanes"; never ask one editor alone
    bool isPianoRollOpen() const noexcept { return pianoRoll_.isOpen(); }
    synth::ui::DrumMachineComponent& getDrumMachine() const noexcept;
    synth::ui::PianoRollComponent& getPianoRoll() noexcept { return pianoRoll_; }
    synth::ui::FadeOutPicture& getRollLeavingForTest() noexcept { return rollLeaving_; }
    const synth::ui::PianoRollComponent& getPianoRoll() const noexcept { return pianoRoll_; }

    // ---- Automation lanes (folded out under their tracks -- TimelinePanelAutomation.cpp) ----
    // Right-click-any-knob (ModuleComponent -> GraphEditor::onAutomateParameterRequested ->
    // MainComponent::automateParameter) lands in showAutomationLane().

    /** Expands the lane's track, scrolls its row into view and focuses its editor. No-op if it doesn't resolve. */
    void showAutomationLane(synth::LaneId id);
    /** The lane last shown or focused; invalid when none. */
    synth::LaneId getSelectedAutomationLane() const noexcept { return selectedAutomationLane_; }
    /** Folds a track's lanes open or closed (runtime-only, never saved). */
    void setTrackAutomationExpanded(synth::TrackId track, bool expanded);
    bool isTrackAutomationExpandedForTest(synth::TrackId track) const;
    /** The lane's row over the lanes region, in this panel's coordinates; empty when not shown. */
    juce::Rectangle<int> laneRowBoundsForTest(synth::LaneId lane) const;
    /** The lane's editor / header while its row is shown, else nullptr. */
    AutomationLaneEditor* laneEditorForTest(synth::LaneId lane) const;
    AutomationLaneHeaderComponent* laneHeaderForTest(synth::LaneId lane) const;
    /** Re-derives the modulator rows under every open lane from the graph. Call after any graph change. */
    void refreshModulators();
    /** The lane's `index`th modulator row / band while shown, else nullptr. */
    ModulatorRow* modulatorRowForTest(synth::LaneId lane, int index) const;
    ModulatorBand* modulatorBandForTest(synth::LaneId lane, int index) const;
    /** That row over the lanes region, in this panel's coordinates; empty when not shown. */
    juce::Rectangle<int> modulatorRowBoundsForTest(synth::LaneId lane, int index) const;

    // ---- Adding a lane from the timeline (TimelinePanelAddAutomation.cpp) ----
    /** Opens the picker of `track`'s automatable parameters (the "+ Add automation..." row's and the header
     *  menu's action), anchored on `anchor`; picking one creates the lane on that track and shows it. A
     *  no-op without a host or a doc. */
    void openAddAutomationPicker(synth::TrackId track, juce::Component& anchor);
    /** Receives the picker instead of it being launched in a CallOutBox, which a headless test cannot
     *  show. The hook owns the picker and may pick from it. Null = launch for real. */
    void setAddAutomationPickerHookForTest(std::function<void(std::unique_ptr<ModMatrixPicker>)> hook) {
        addAutomationPickerHook_ = std::move(hook);
    }
    /** The track's "+ Add automation..." row while its lanes are open, else nullptr. */
    AddAutomationRow* addAutomationRowForTest(synth::TrackId track) const;
    /** That row over the panel, in this panel's coordinates; empty when the track has none. */
    juce::Rectangle<int> addAutomationRowBoundsForTest(synth::TrackId track) const;

    /** One lane choice: an EXISTING doc lane labelled "NodeName \xC2\xB7 param name", or an
     *  "Add lane..." entry for a parameter that has none yet (`isAddEntry`; `id` is meaningful only
     *  when false). Existing lanes first in track order, then add entries; index i is choice i + 1. */
    struct AutomationLaneOption {
        synth::LaneId id;
        juce::String label;
        bool isAddEntry = false;
        synth::ui::TrackHeaderHost::PluginLaneOption addOption; // populated only when isAddEntry
    };
    std::vector<AutomationLaneOption> collectAutomationLaneOptions() const;

    /** Applies choice `selectedId` (index + 1) of collectAutomationLaneOptions(): shows an existing
     *  lane, or adds the offered lane first. The headless backing of an "Add lane" choice. */
    void applyAutomationLaneMenuChoice(int selectedId);

    // The panel's own keys (tools, snap, loop, follow) -- see TimelinePanelShortcuts.cpp.
    bool keyPressed(const juce::KeyPress& key) override;

    // Held glide keys: their release has to be seen (TimelinePanelCursorGlide.cpp); both only observe, so return false.
    bool keyStateChanged(bool isKeyDown) override;
    void modifierKeysChanged(const juce::ModifierKeys& modifiers) override;

    /** The cursor glide moves the transport through this state, so it accumulates with the cursor
     *  nudge actions instead of fighting them. Non-owning; null reverts to the panel's own. */
    void setTransportNudgeState(synth::TransportNudgeState* state) noexcept {
        nudge_ = state != nullptr ? state : &ownNudge_;
    }
    synth::ui::TimelineCursorGlide& getCursorGlide() noexcept { return cursorGlide_; }
    void setGlideClockForTest(std::function<double()> nowMs) { glideClockForTest_ = std::move(nowMs); }
    void setKeyedWhileClosed(bool closed) noexcept { keyedWhileClosed_ = closed; } // a global key, timeline off screen

    // Trackpad pinch: plain = time and row height together, Option/Shift = rows only, Cmd = time only.
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

    // Pure geometry getters: later tasks and tests reuse these rects rather than re-deriving resized()'s arithmetic.
    juce::Rectangle<int> getTransportBarBounds() const noexcept { return transportBarBounds_; }
    // The WHOLE left column, including the "+ MIDI Track" strip at its top — the three regions
    // still tile the panel exactly (see TimelinePanelComponentTest.PanelRegionsTile).
    juce::Rectangle<int> getTrackHeaderBounds() const noexcept { return trackHeaderBounds_; }

    // ---- Track-header column width (drag the seam; remembered in the user settings) ----
    static constexpr int kMinTrackHeaderWidth = 208; // a 48 px name four folders deep, beside M/S/R and Monitor
    static constexpr int kMaxTrackHeaderWidth = 420;
    static constexpr int kTrackHeaderWidthKeyStep = 16;
    /** Clamps, re-lays out; `persist` writes the user setting. */
    void setTrackHeaderWidth(int width, bool persist);
    int getTrackHeaderWidth() const;
    /** +1 taller, -1 shorter, 0 default: one undo step through the host. */
    void stepTrackHeight(synth::TrackId track, int direction);
    static constexpr double kTrackHeightStepFactor = 1.25;
    int defaultTrackHeaderWidth() const;
    EdgeResizeHandle& getTrackHeaderWidthHandle() noexcept { return trackHeaderWidthHandle_; }
    juce::Rectangle<int> getLanesBounds() const noexcept { return lanesBounds_; }

    // ---- Snap / zoom / scroll: the view-state verbs the shortcut layer drives ----
    // Everything in this block is VIEW state: no TimelineDoc mutation, nothing on the undo stack.
    // See TimelinePanelLayout.cpp for the design rationale behind each member below.

    /** Sets the grid division; the same thing as picking it from the snap combo.
     *  @return true when the division actually changed (a re-pick of the current one still
     *          re-arms and re-persists, it just reports no change). */
    bool setSnapValue(TimelineViewState::Snap value);

    /** Steps the grid one division through the MUSICAL values only — Bar, 1, 1/2, 1/4, 1/8, 1/16,
     *  1/32, 1/64, 1/128 — with `direction` > 0 going FINER (toward 1/128) and < 0 going COARSER
     *  (toward Bar). Zero is a no-op; CLAMPED at both ends, never wrapping.
     *  @return true when the division changed. */
    bool cycleSnapValue(int direction);

    /** Horizontal zoom by `factor` (> 1 in, < 1 out) around the centre of the visible lanes; a bad factor is ignored.
     */
    void zoomTimelineHorizontal(double factor);

    /** Vertical (track row height) zoom by `factor`, anchored on the middle row of the visible lanes. */
    void zoomTimelineVertical(double factor);

    /** App-level scroll-direction preference, stacked on top of whatever the OS already did to the
     *  wheel deltas. Default false = "natural" = the juce::Viewport convention every other
     *  scrolling surface in the app already follows. Not persisted here (see the owner's own
     *  persist path). Forwarded to the piano roll so a clip-lane scroll and a roll scroll never
     *  disagree about which way is "natural". */
    void setScrollInverted(bool inverted) noexcept;
    bool isScrollInverted() const noexcept { return scrollInverted_; }

    /** App-level zoom-direction preference for the Cmd and Cmd+Shift wheel zooms, apart from setScrollInverted
     *  (plain scroll). Default false = "up zooms in". Forwarded to the piano roll too. */
    void setZoomScrollInverted(bool inverted) noexcept;
    bool isZoomScrollInverted() const noexcept { return zoomScrollInverted_; }

    /** The user's bindings for this panel's OWN keys (tool digits, snap, loop, loop-the-selection); non-owning, may
     *  stay null (then the hardcoded Cubase defaults). Commands the app dispatches are not resolved here. */
    void setShortcutManager(ShortcutManager* manager);
    const ShortcutManager* getShortcutManager() const noexcept { return shortcuts_; }

    TimelineViewState& getViewState() noexcept { return viewState_; }
    TimelineViewFit& viewFit(); // zoom to song, selection or loop, and back (TimelinePanelViewFit.cpp)
    TimelineRulerComponent& getRuler() noexcept { return ruler_; }
    TimelineSectionStrip& getSectionStrip() noexcept; // defined in the .cpp: the strip header stays out of here
    TempoLane& getTempoLane() noexcept { return *tempoLane_; }
    // Re-reads the "show the Sections strip" setting and re-lays out when the strip's height must change.
    void refreshSectionsStripSetting();
    TimelinePlayheadOverlay& getPlayhead() noexcept { return playhead_; }
    NoteLengthBox& getSnapCombo() noexcept { return snapCombo_; }
    SnapToggleButton& getSnapToggleButton() noexcept { return snapToggleButton_; }
    TimelineTransportBar& getTransportBar() noexcept { return transportBar_; }
    bool stopClipLoopIfRunning(); // Play / Stop ends a clip editor's loop first; true when that was the whole job

    // ---- Follow playhead ----
    // "Keep the playhead on screen while it plays" (default OFF, TimelinePanelFollowMode.cpp); mode and point apart.
    void setFollowPlayheadEnabled(bool enabled);
    bool isFollowPlayheadEnabled() const noexcept { return follow_.enabled; }
    FollowMode getFollowMode() const noexcept { return follow_.mode; }
    void setFollowMode(FollowMode mode);     // Page or Smooth; persisted, forwarded to the roll, tooltip refreshed
    void setFollowPointPercent(int percent); // where Smooth pins the cursor (10-90), applied live
    int getFollowPointPercent() const noexcept { return follow_.pointPercent; }
    void refreshTransportTooltips() { refreshShortcutTooltips(); } // after a preference the tooltips quote changes
    /** A short message when a KEY changes a timeline setting (follow, follow mode, snap); a click says nothing. */
    std::function<void(const juce::String&)> onShowMessage;
    FollowPlayheadButton& getFollowPlayheadButtonForTest() noexcept { return followPlayheadButton_; }
    ClipSizingButton& getClipSizingButton() noexcept { return *clipSizingButton_; } // the tool strip's Sizing field

    /** How many times updateFromTransport() has run; proves the 10 Hz poll never reaches a hidden panel. */
    int getTransportUpdateCountForTest() const noexcept { return transportUpdateCount_; }

    // ---- Side pane: the selected track's routing (docs/timeline/tracks.md#routing-from-the-side-pane) ----
    // A child of this panel, so it travels with the panel into a detached window; closed until the user opens
    // it, then remembered per tab ("timeline") -- see TimelinePanelSidePane.cpp.
    SidePane& getSidePane() noexcept { return sidePane_; }
    SidePaneToggleButton& getSidePaneButton() noexcept { return sidePaneButton_; }
    TimelineRoutingPane& getRoutingPane() noexcept { return routingPane_; }
    /** Shows or hides the side pane; `forceOpen` only ever opens it. */
    bool toggleSidePane(bool forceOpen = false);
    /** Points the routing pane at the selected track (the focused header row) and re-reads it -- called on a
     *  selection, document or graph change. */
    void refreshRoutingPane();
    /** The selected track: the header row that was last clicked or moved to with the arrow keys; invalid when none. */
    synth::TrackId getSelectedTrackId() const;
    /** Every selected track, in timeline order (view state, never undoable). */
    std::vector<synth::TrackId> selectedTracks() const;
    bool isTrackSelected(synth::TrackId id) const;
    void revealTrack(synth::TrackId id); // scrolls its row into view, only when it is off screen; moves no focus
    /** Selects exactly `ids` and moves focus to `primary` (a duplicate's or a paste's new tracks). */
    void selectTracks(const std::vector<synth::TrackId>& ids, synth::TrackId primary);
    void selectAllTracks();                                                         // Cmd+A on a track row: every track
    void selectTrackFromMixer(synth::TrackId id, const juce::ModifierKeys& mods);   // the row click's rules, at once
    bool isTrackSelectionFromMixer() const noexcept { return selectionFromMixer_; } // strips wash only such a pick
    std::function<void()> onTrackSelectionChanged; // after every change of the selection (the mixer strips follow)
    // ---- Track headers ----
    // Add-menu ids, from 1: juce::PopupMenu reserves 0 for "dismissed".
    static constexpr int kAddMidiTrackMenuId = 1;
    static constexpr int kAddAudioTrackMenuId = 2;
    // Below a separator, because a marker is NOT a track: it adds no header row and no graph node.
    // It shares this menu because "Add Track" is where a user reaches for "add something to the
    // arrangement", and a second button for one item would not earn its pixels.
    static constexpr int kAddMarkerMenuId = 3;
    // The Instrument submenu's audio-producing MIDI instrument choices — see
    // TrackHeaderHost::addInstrumentTrack's own comment for why the set is exactly these (not
    // every isMidiInstrumentType() member: Poly MIDI/Sequencer/Poly Sequencer don't produce audio).
    static constexpr int kAddInstrumentOscillatorMenuId = 4;
    static constexpr int kAddInstrumentWavetableMenuId = 5;
    static constexpr int kAddInstrumentSamplerMenuId = 6;
    static constexpr int kAddInstrumentDrumKitMenuId = 12; // no poly entry either: a kit has no poly parameter
    static constexpr int kAddInstrumentPluckMenuId = 13;   // Pluck and Mallet run eight voices of their own,
    static constexpr int kAddInstrumentMalletMenuId = 14;  // so neither has a poly entry
    static constexpr int kAddInstrumentNoiseMenuId = 15;   // Noise is always built mono: no poly entry
    // Poly variants of the Oscillator/Wavetable entries above — Sampler has no "poly"
    // parameter, so it has no poly entry (nor does the Drum Kit).
    static constexpr int kAddInstrumentOscillatorPolyMenuId = 7;
    static constexpr int kAddInstrumentWavetablePolyMenuId = 8;
    // docs/mixer/mixer.md#creating-channels-in-an-existing-project: "Create channels" for existing
    // projects. Lives on this same menu rather than a per-track context menu or a mixer panel — there is no mixer panel
    // yet, and "Add Track" is already where every other channel-creating action in this doc lives (Audio Track,
    // Instrument Track); a project-wide sweep belongs beside them, not off a single track header, since it acts on
    // every track at once.
    static constexpr int kCreateChannelsMenuId = 9;
    // The Instrument submenu's "Plugin" sub-submenu. The single disabled row shown
    // in place of an empty/scanning submenu (never actually selectable — JUCE never delivers a
    // disabled item's id — but named for clarity and so applyAddTrackMenuChoice has an explicit
    // no-op to ignore rather than falling through by luck). Every real plugin entry's id is
    // `kAddInstrumentPluginMenuIdBase + index`, `index` into the SNAPSHOT `buildAddTrackMenu()`
    // captures into `instrumentPluginMenuSnapshot_` at build time. Deliberately NOT the same
    // contract as collectAutomationLaneOptions/applyAutomationLaneMenuChoice: an automation lane
    // is document data mutated only on the message thread, so re-running the collector at click
    // time is safe and cheap. The known-plugin list backing this menu is mutated by
    // `PluginScanService::runScan` on a BACKGROUND thread and re-sorted by name in
    // `MainComponent::getInstrumentPluginOptions()` — a scan that completes between the menu
    // opening and the click landing can silently change what index N means, resolving the click
    // against a plugin the menu never actually showed at that row. Resolving against a snapshot
    // taken when the menu was built (what the user is actually looking at) closes that: see
    // applyAddTrackMenuChoice. Deliberately 10, not 9 — kCreateChannelsMenuId already
    // claims 9 on this same flat "Add Track" menu, and every flat id here must stay <
    // kAddInstrumentPluginMenuIdBase (100) with no collisions between them.
    static constexpr int kAddInstrumentPluginNoneMenuId = 10;
    static constexpr int kAddInstrumentPluginMenuIdBase = 100;
    // docs/mixer/track-presets.md: "Insert Track Preset from File..." (next free fixed id
    // after 10), and the two grouped preset submenus (Audio/Instrument), each `base + index` into
    // its own snapshot vector below — same click-time-collector hazard as the plugin list
    // (a preset can be saved/deleted between menu-open and click), same snapshot-resolution fix.
    // 5000/6000 leave ~900 ids of headroom per kind above the plugin range (100..a few hundred in
    // practice) with no plausible collision.
    static constexpr int kInsertTrackPresetFromFileMenuId = 11;
    static constexpr int kAddTrackPresetAudioMenuIdBase = 5000;
    static constexpr int kAddTrackPresetInstrumentMenuIdBase = 6000;
    static constexpr int kAddTrackPresetBusMenuIdBase = 7000; // same contract as the two above

    /** Adds a marker "Marker N" at the playhead, ONE undo step; its id, or invalid when the doc refused (kMaxMarkers).
     */
    synth::MarkerId addMarkerAtPlayhead();

    ToolbarButton& getAddTrackButton() noexcept { return addTrackButton_; }
    /** The "Show button labels" preference for Add Track and Snap: names beside the icons, or icons only. */
    void setToolbarLabelsShown(bool shown);

    /** Applies an "Add Track" menu choice (the headless test seam for a menu that never runs in a test process). */
    void applyAddTrackMenuChoice(int menuId);
    juce::Viewport& getTrackHeaderViewport() noexcept { return trackHeaderViewport_; }
    juce::Component& getTrackHeaderListForTest() noexcept { return trackHeaderList_; } // what a reorder drag paints
    synth::ui::ScrollFrameSmoother& getTrackpadScrollForTest() noexcept { return wheel_.pad(1); }
    synth::ui::WheelScrollRouter& getWheelForTest() noexcept { return wheel_; }
    /** Lets the undo/redo row glide run on an off-screen panel (no peer, so isShowing() is false). */
    void forceTrackGlideForTest(bool on) noexcept { trackGlideForcedForTest_ = on; }
    /** One frame of the row glide, as the VBlank pump would run it. */
    void advanceTrackGlideForTest() { onTrackReorderFrame(); }
    void setTrackGlideClockForTest(std::function<double()> nowMs) { trackReorder_.setClock(std::move(nowMs)); }
    /** True from the first drag step of a track reorder until its drop has finished settling. */
    bool isTrackReorderActiveForTest() const noexcept { return trackReorder_.isReordering(); }
    viewport_drag_scroll::ViewportDragFollower& trackFollowerForTest() noexcept;
    /** The Esc key press a real track drag would receive from the window. */
    bool sendEscapeToTrackDragForTest() {
        return trackCancelKey_.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey), this);
    }
    int getTrackHeaderCount() const noexcept { return trackHeaderList_.headers.size(); }
    /** Header for the track at `index` in the doc's track order, or nullptr when out of range. */
    TimelineTrackHeaderComponent* getTrackHeaderAt(int index) const noexcept {
        return juce::isPositiveAndBelow(index, trackHeaderList_.headers.size())
                   ? trackHeaderList_.headers.getUnchecked(index)
                   : nullptr;
    }

    // The track header row holding keyboard focus, as an index into the doc's track order (-1 = none).
    int getFocusedTrackIndexForTest() const noexcept { return focusedTrackIndex_; }
    /** Track header rows constructed since this panel was made (a row kept across a sync is not counted). */
    int getTrackHeadersBuiltForTest() const noexcept { return trackHeadersBuilt_; }
    /** The lane header or modulator row keyboard focus last moved to, or null on a track row or "Add Track". */
    juce::Component* getKeyboardLaneStopForTest() const noexcept { return keyboardStop_.getComponent(); }
    bool selectAdjacentTrack(int direction);
    /** Delete and undo motion (TimelinePanelTrackListMotion.cpp). noteTracksLeaving() before a change that may remove
     *  tracks, finishTrackListChange() once it and every re-sync have landed: a removed row shrinks away and the rows
     *  below close the gap; an undo makes room and grows the row back. armTrackInsertMotion() before an add or
     *  duplicate grows the new row in one movement (until finishTrackListChange()). Off screen all are no-ops. */
    void noteTracksLeaving();
    void armTrackInsertMotion();
    void finishTrackListChange();
    /** `copy` came out of `source` (a duplicate, or a folder out of its first member): its row grows out of that row
     *  and, on undo, goes back into it. Call before finishTrackListChange(). */
    void noteDuplicateOrigin(synth::TrackId copy, synth::TrackId source);
    void groupSelectedTracks();                // the selected Midi and Audio tracks into one folder row
    void ungroupFolder(synth::TrackId folder); // dissolve it; its members stay where they are
    void toggleFolderCollapsed(synth::TrackId folder);
    TrackFolderFold& getFolderFoldForTest() noexcept { return foldState(); }
    TrackDropPreview& dropPreview(); // where a row drag would land
    /** The frozen tracks' shared look, toggle and edit lock; the host sets its callbacks (TimelinePanelFreeze.cpp). */
    TrackFreezeUi& freezeUi();
    TimelineTakeLanes& takeLanes(); // the take lanes under audio tracks with takes; made on first use
    /** "Make a sound" from a track header's menu or its key; `header` is what the panel grows out of. */
    std::function<void(synth::TrackId, juce::Component& header)> onMakeSoundRequested;
    synth::ui::ExitEnterListMotion& getTrackListMotionForTest() noexcept { return trackListMotion_; }
    /** How long the track rows still take to settle after an add; 0 when none moves. */
    double trackInsertMotionMs() const;
    void focusTrackRow(synth::TrackId id);
    bool handleRootFocusKey(const juce::KeyPress& key);

    // ---- "Add Track" keyboard stop (TimelinePanelTrackHeaders.cpp) ----
    // The last stop of the track-header column; rationale beside the definitions.
    /** Message thread only. Moves keyboard focus to "Add Track". */
    void focusAddTrackButton();
    /** True while "Add Track" holds keyboard focus (or, in test mode, was last focused through this panel). */
    bool isAddTrackButtonFocused() const;
    /** Keys for the Add row (Tempo, "Add Track") while one holds focus; false for any other owner or an unclaimed key.
     */
    bool handleAddTrackButtonKey(const juce::KeyPress& key);
    /** The "Add Track" picker's close callback (rationale beside the definition). */
    void finishAddTrackMenu(int result, bool openedFromKeyboard);
    /** Focuses "Add Track" and opens its searchable picker, as the Add Track shortcut does. Message thread only. */
    void openAddTrackMenuFromShortcut();
    /** Headless stand-in for real focus (no native window): focus moves are recorded, not grabbed. */
    void setRecordFocusForTest(bool record) noexcept { recordFocusForTest_ = record; }

    /** Builds the "Add Track" menu WITHOUT showing it — openAddTrackMenu() calls this then shows the
     *  result async. The headless test seam for inspecting menu CONTENTS (item text, enabled state,
     *  submenus). Triggers ensureInstrumentPluginsScanned() on the host first (openAddTrackMenu()'s
     *  own contract), so the Plugin submenu this builds reflects a scan that has at least started. */
    juce::PopupMenu buildAddTrackMenu();
    /** buildAddTrackMenu() plus the "Create Channels" row: every track row the Add list offers. */
    juce::PopupMenu buildAddMenuWithChannels();

    /** The Instrument submenu's "Plugin" sub-submenu options, re-collected fresh on every call --
     *  see kAddInstrumentPluginNoneMenuId's comment for why applyAddTrackMenuChoice resolves a
     *  click against buildAddTrackMenu()'s snapshot instead of calling this again. Empty when the
     *  host is null or offers nothing yet. */
    std::vector<synth::PluginIdentity> collectInstrumentPluginMenuOptions() const;

protected:
    /** Opens the Add button's list: the host's (tracks, modules, presets) when it offers one, else the track-only
     *  picker. Protected virtual so a headless test can override it rather than crash on the display-less window. */
    virtual void openAddTrackMenu();

private:
    void showAddTrackPickerFor(bool fromKeyboard);

    // TimelineDoc::Listener — the single trigger for a header rebuild/refresh, AND the
    // clip-lane area's refresh (prunes the clip selection of anything the mutation removed).
    void timelineChanged(const synth::TimelineDoc& doc) override;

    void persistSnapChoice();
    // Rebuilds the header components when the set of track ids changed, and otherwise just
    // refreshes the existing ones in place (a mute toggle must not destroy and re-create rows).
    void syncTrackHeaders();
    void wireTrackHeader(TimelineTrackHeaderComponent& header);
    int trackHeadersBuilt_ = 0; // getTrackHeadersBuiltForTest()
    // Ticks every header's channel chip. Started by setTrackHeaderHost() (nothing to meter
    // before the app wires one up) and defined in TimelinePanelTrackHeaders.cpp.
    void timerCallback() override;
    void layoutTrackHeaders();

    // ---- Draw shapes (TimelinePanelShapes.cpp) ----
    void initDrawShapes();
    void openFormulaBox();
    void refreshShapeTooltips();
    bool handleDrawShapeKey(const juce::KeyPress& key);
    // Lays out the transport row (snap, follow, tool strip, transport bar).
    void layoutTransportRow();
    bool barCaptionsFit() const;
    void showBarCaptions(bool shown);

    // ---- Side pane (TimelinePanelSidePane.cpp) ----
    void initSidePane();
    // Carves the pane's current width off the left of `body` (the area under the transport strip).
    void layoutSidePane(juce::Rectangle<int>& body);
    // The routing pane's meter, on this panel's existing 15 Hz tick.
    void tickRoutingPane();
    // Fills the snap selector (part of the constructor, split out to keep it under its size ratchet).
    void initSnapCombo();

    // ---- focused track index -------------------------------------------
    // onSelectRequested's click lands here, resolved from a TrackId so it stays correct across a reorder.
    void setFocusedTrack(synth::TrackId id);
    void focusTrackKeepingSelection(synth::TrackId id);
    // onSelectRequested: plain click resets, Cmd/Ctrl toggles, Shift extends from the anchor.
    void selectTrackFromClick(synth::TrackId id, const juce::ModifierKeys& mods);
    // Shift+Up/Down extends the selection a row; Cmd/Ctrl+Space toggles the focused row.
    void extendTrackSelection(int direction);
    void toggleFocusedTrackSelection();
    bool selectionFromMixer_ = false, inMixerSelect_ = false; // whose pick it is; inside selectTrackFromMixer
    // Every header's selected look follows trackSelection_ (after a change, and after the rows are rebuilt).
    void applyTrackSelectionToHeaders();
    std::vector<synth::TrackId> trackOrder() const;
    // The shared tail of a keyboard move to row `index`: focus, scroll into view, routing pane.
    void focusTrackRowAt(int index);
    std::unique_ptr<ListSelectionModel<synth::TrackId>> trackSelection_; // built in the constructor
    // A plain press on one of several selected tracks: they collapse to it on release, so the press can drag them all.
    synth::TrackId pendingClickCollapse_;
    // onFocusMoveRequested's destination: `direction` is -1 (Up) or +1 (Down), clamped.
    void moveFocusedTrack(int direction);
    // Brings row `index` fully inside the header viewport's visible window.
    void ensureTrackVisible(int index);
    int focusedTrackIndex_ = -1;
    void stepTrackFocusFromHeader(int direction);
    // ---- Lanes in the arrow order (TimelinePanelLaneKeyboard.cpp) ----
    // Under a track whose lanes are open, Up/Down visit each lane header and its modulator rows before the next track;
    // folded lanes are skipped. `keyboardStop_` is the lane header or modulator row last moved to (null while a track
    // row or "Add Track" is the stop), kept like focusedTrackIndex_ so the model is readable without a native window.
    std::vector<juce::Component*> keyboardStops() const;
    void stepFocusFromLaneStop(juce::Component& from, int direction);
    void focusKeyboardStop(juce::Component& stop);
    void ensureStopVisible(const juce::Component& stop);
    void wireLaneKeyboard();
    juce::Component::SafePointer<juce::Component> keyboardStop_;
    bool recordFocusForTest_ = false;
    bool addTrackFocusRecorded_ = false;
    bool addTrackFromTop_ = false; // "Add Track" entered from above (root Down, Up off row 0), not from the last row
    // ---- Clip keyboard mode (TimelinePanelClipKeyboard.cpp) ----
    bool enterTrackClips(synth::ClipRow row);
    void followKeyboardClip(synth::ClipId id);
    void returnToTrackHeader(synth::ClipRow row);
    void wireClipLaneCallbacks();
    // ---- Instrument -> Plugin submenu click-resolution snapshot ----
    // The exact option list `buildAddTrackMenu()` used to populate the "Plugin" sub-submenu, so
    // `applyAddTrackMenuChoice` resolves `kAddInstrumentPluginMenuIdBase + index` against what the
    // user actually saw (see kAddInstrumentPluginNoneMenuId's comment). Never cleared: nothing indexes it until
    // another click arrives.
    std::vector<synth::PluginIdentity> instrumentPluginMenuSnapshot_;
    std::vector<synth::TrackPresetInfo> audioTrackPresetMenuSnapshot_;
    std::vector<synth::TrackPresetInfo> instrumentTrackPresetMenuSnapshot_;
    std::vector<synth::TrackPresetInfo> busTrackPresetMenuSnapshot_; // same contract
    // ---- track-reorder drag (TimelinePanelTrackDrag.cpp) ----
    void beginTrackDrag(synth::TrackId trackId, int screenY);
    void updateTrackDrag(int screenY);
    void endTrackDrag();
    void commitTrackDrag();
    void cancelTrackDrag();  // Esc
    void discardTrackDrag(); // a header rebuild is about to destroy the rows a held drag belongs to
    void startTrackFramesIfNeeded();
    void onTrackReorderFrame();
    float followTrackPointer(int screenY, bool dragging, int pressScreenY);
    void replaceDraggedTrackRows();
    // Undo/redo of a track reorder: the old rows' places, then the glide of the rebuilt rows from them.
    struct GlideRow {
        synth::TrackId id;
        float y = 0.0f;
        float height = 0.0f;
    };
    std::vector<GlideRow> rowsToGlideAfterUndo() const;
    bool canAnimateTrackGlide() const { return isShowing() || trackGlideForcedForTest_; }
    bool trackGlideForcedForTest_ = false;
    void glideTrackRowsFrom(const std::vector<GlideRow>& old);
    float trackPointerY(int screenY) const;
    void placeTrackHeaders(); // every row: static slots, or the animator's positions while a reorder is in flight
    void retargetFolders(bool animate);                // the fold tween follows the doc's collapsed flags
    void applyFolderFold();                            // row heights, header visibility and lane pools follow the tween
    int stepVisibleRow(int from, int direction) const; // the next row not folded away, or -1
    bool isRowHiddenInFolder(int index) const;
    bool handleFolderKey(const juce::KeyPress& key);
    void moveSelectedRows(int direction);        // the move keys (Alt+Up / Down by default) on a track row
    void leaveFoldedRows(synth::TrackId folder); // selection and cursor off rows that fold away, onto `folder`
    bool movingRowsByKey_ = false;
    std::unique_ptr<TrackDropPreview> dropPreview_; // made on the first drag
    std::unique_ptr<TrackFolderFold> folderFold_;   // made on first use (keeps its header out of this one)
    TrackFolderFold& foldState();
    std::unique_ptr<TrackFreezeUi> freezeUi_;      // made on first use (TimelinePanelFreeze.cpp)
    std::unique_ptr<TimelineTakeLanes> takeLanes_; // made on first use (TimelinePanelTakes.cpp)
    std::unique_ptr<TimelineViewFit> viewFit_;     // made on first use (TimelinePanelViewFit.cpp)
    bool handleTakeKey(const juce::KeyPress& key);
    bool handleTakeLaneKey(synth::ClipRow row, const juce::KeyPress& key); // on a lane's header cell
    juce::PopupMenu buildTakeLaneMenu(synth::ClipRow row);
    void placeLaneSeamHandles(const TimelineRowLayout& layout);

    // Delete and undo motion: the picture of the rows taken before a removal, which tracks the last rebuild added and
    // removed, and the overlay that plays them.
    struct TrackListPicture {
        juce::Image image;
        float scale = 1.0f;
        std::vector<synth::ui::ExitEnterListRow> rows;
    };
    std::vector<synth::ui::ExitEnterListRow> trackListRows() const;
    juce::Rectangle<int> trackListMotionArea() const;
    void noteTrackSetChange(const std::vector<synth::Track>& tracks);
    std::optional<TrackListPicture> pendingTrackPicture_;
    std::vector<juce::String> trackRowsAdded_, trackRowsRemoved_;
    bool trackInsertArmed_ = false; // an add or duplicate is under way: the rebuild's new rows grow in
    bool trackSetRestored_ = false; // the last track-set change was an undo or redo
    synth::ui::ExitEnterListMemory trackMotionMemory_; // which track rows are new or copies
    synth::ui::ExitEnterListMotion trackListMotion_{*this};

    ReorderDragAnimator trackReorder_;
    ReorderFramePump trackFrames_{*this};
    ReorderCancelKey trackCancelKey_;
    std::unique_ptr<viewport_drag_scroll::ViewportDragFollower> trackFollower_; // made in the constructor
    int trackFollowScreenY_ = 0, trackPressScreenY_ = 0;
    std::vector<synth::TrackId> reorderTrackIds_; // animator keys -> track ids, at press time
    synth::TrackId liftedTrackId_;                // the row drawn lifted (dragged, then settling)
    unsigned trackGenerationSeen_ = 0;
    float lastDraggedTrackStart_ = 0.0f;
    bool trackDragCancelled_ = false; // Esc pressed in this gesture
    bool committingTrackDrag_ = false;

    // ---- Automation lanes (TimelinePanelAutomation.cpp) ----
    // A header's fold arrow (or its key) lands here.
    void toggleAutomationForTrack(synth::TrackId trackId);
    void toggleAutomationForSelection(synth::TrackId trackId); // bare A: the selection follows the focused row
    // Wires automationLanes_ into the panel (part of the constructor, kept out of its size ratchet).
    void initAutomationLanes();
    void initSongKeyField(); // the transport bar Key field's hooks, part of the constructor
    void fitProjectToSongKey(const MusicalScale& key);
    void syncAutomationLanes();    // re-syncs the lane pools, pushes their row geometry and relayouts
    void pushAutomationGeometry(); // the lane and take extra heights and the section-row override, into the layout
    void layoutAutomationRows();   // pushes fold state into the headers, relayouts and re-clamps the scroll
    void placeLaneBodies();        // repositions the lane and take editors after a scroll, resize or relayout
    // The picker for `track`, wired to create and show the chosen lane; null without a host or doc.
    std::unique_ptr<ModMatrixPicker> buildAddAutomationPickerFor(synth::TrackId track);
    void addAutomationLaneFromPicker(synth::TrackId track, const TrackHeaderHost::AutomatableParameter& parameter);
    std::function<void(std::unique_ptr<ModMatrixPicker>)> addAutomationPickerHook_;

    // ---- Clip clipboard ----
    using ClipboardClip = synth::ui::TimelineClipboardClip;
    std::vector<ClipboardClip> clipClipboard_;
    // For snapBeat's Snap::Bar case; 4.0 with no transport, as in every other timeline sub-component.
    double currentBeatsPerBarForPaste() const;
    synth::ClipRow focusedClipRow() const; // the track or take lane whose header holds the keyboard, else invalid

    // ---- Edit-tool strip ----
    EditTool activeTool_ = EditTool::Select;
    std::unique_ptr<EditToolStrip> toolStrip_;
    bool toolbarLabelsShown_ = true; // the preference; a narrow bar still drops its captions
    void announceTool(EditTool tool);
    void lookAndFeelChanged() override;

    // The Viewport's content: a plain container whose height is (track count * row height). Also
    // draws the track-reorder gap marker -- see its paint() definition in
    // TimelinePanelTrackDrag.cpp.
    struct TrackHeaderList : juce::Component {
        explicit TrackHeaderList(TimelinePanelComponent& owner)
            : owner_(owner) {}
        void paint(juce::Graphics& g) override;
        juce::OwnedArray<TimelineTrackHeaderComponent> headers;

    private:
        TimelinePanelComponent& owner_;
    };

    TimelineViewState viewState_;
    // The panel owns the clip selection; the lane area only holds a reference to it (same
    // relationship it has with viewState_ below).
    synth::ui::ClipSelectionModel clipSelection_;
    TimelineRulerComponent ruler_{viewState_};
    // Above the ruler, same x origin; 0 px while the piano roll or drum editor is open or the setting is off.
    std::unique_ptr<TimelineSectionStrip> sectionStrip_; // built in the constructor
    std::unique_ptr<TempoLane> tempoLane_; // pinned under the ruler; its button on the Add row (tempo-lane.md)
    int sectionStripHeight() const;
    // Over gridLanesBounds_, the rect this panel's paint() fills with the grid; a child added before playhead_, so
    // z-order reads grid -> clips -> playhead with no second place ever painting the grid.
    synth::ui::TimelineClipLaneArea clipLaneArea_{viewState_, clipSelection_};
    // Same rect as clipLaneArea_, added after it, hidden until opened; a LocalPlayheadClient of playhead_.
    synth::ui::PianoRollComponent pianoRoll_{viewState_};
    // The clip lanes and the roll cross-fade as one replaces the other (animation.md, "Fading things in and out").
    synth::ui::FadeVisibility clipLaneFade_{&clipLaneArea_};
    synth::ui::FadeVisibility rollFade_{&pianoRoll_};
    synth::ui::FadeOutPicture rollLeaving_;            // the roll or drum machine as it was, fading away over the lanes
    std::unique_ptr<synth::ui::DrumMachineHost> drum_; // same rect and cross-fade as the roll
    std::unique_ptr<synth::ui::AudioClipEditorHost> audioEditor_; // likewise, for an audio clip
    // Added LAST: over the ruler, lanes and editors; takes no clicks (see TimelinePlayheadOverlay's ctor).
    TimelinePlayheadOverlay playhead_{viewState_};
    NoteLengthBox snapCombo_;
    // Toggles TimelineViewState::snapEnabled; its state mirrors the shared flag via setSnapEnabled(), never owns it.
    // Named "Snap", not by its key (stale on a rebind): the live key is in the tooltip (synth::shortcutHintFor).
    SnapToggleButton snapToggleButton_;
    std::unique_ptr<ClipSizingButton> clipSizingButton_;
    // The one writer for the snap switch: flips the flag, persists, lights the button, repaints every grid painter.
    void setSnapEnabled(bool enabled);
    // Left-aligned in the transport-bar strip, the snap combo stays right of it.
    TimelineTransportBar transportBar_;

    // ---- Follow playhead (see the public accessors above) ----
    FollowPlayheadState follow_;
    void followViewToBeat(double beat);
    void wireFollowPlayheadModes();
    FollowPlayheadButton followPlayheadButton_{"Follow Playhead"};
    void persistFollowPlayheadChoice(), wirePianoRollLoopRequest();
    void wireDrumMachine();
    void wireAudioClipEditor();
    void wireClipPreview();
    void placeRollViewSwitch();
    bool isDrumKitClip(synth::ClipId id) const;
    void auditionClipNote(synth::ClipId clip, int pitch, float velocity01, bool on);
    void auditionNoteOnTrack(synth::TrackId track, int pitch, float velocity01, bool on);
    void showDrumMachine(const std::function<void(synth::ui::DrumMachineComponent&)>& open);

    // The slice of transport state the RULER paints, diffed by updateFromTransport. `hasRulerState_`
    // keeps the very first poll from counting as a change (the default-constructed struct below is
    // not what a live transport reports — its loop end starts at 4 beats).
    struct RulerTransportState {
        int timeSigNumerator = 4;
        int timeSigDenominator = 4;
        bool looping = false;
        double loopStartPpq = 0.0;
        double loopEndPpq = 0.0;
        std::uint32_t tempoRevision = 0;
        bool operator==(const RulerTransportState& other) const noexcept {
            return timeSigNumerator == other.timeSigNumerator && timeSigDenominator == other.timeSigDenominator &&
                   looping == other.looping && loopStartPpq == other.loopStartPpq && loopEndPpq == other.loopEndPpq &&
                   tempoRevision == other.tempoRevision;
        }
    };
    RulerTransportState rulerState_;
    bool hasRulerState_ = false;
    int transportUpdateCount_ = 0;

    juce::ApplicationProperties* appProperties_ = nullptr;
    synth::TimelineDoc* doc_ = nullptr;
    TrackHeaderHost* trackHeaderHost_ = nullptr;
    // Non-owning, set by setTransport(). Every other consumer reads its OWN copy; the panel itself only reads the
    // CURRENT position/time-signature from it at paste time (see pasteClipsAtPlayhead()).
    synth::TransportService* transport_ = nullptr;

    // ---- Cursor glide (TimelinePanelCursorGlide.cpp) ----
    bool handleCursorGlideKey(const juce::KeyPress& key);
    bool handleTempoTapKey(const juce::KeyPress& key); // Return on the ringed tempo field (TopBar.cpp)
    /** Pages the view to show `beat` when it is off screen: the follow-playhead behaviour. */
    void pageViewToShowBeat(double beat);
    synth::ui::TimelineCursorGlide::Host makeCursorGlideHost();
    synth::TransportNudgeState ownNudge_;
    synth::TransportNudgeState* nudge_ = &ownNudge_;
    double lastOutputLatencySeconds_ = 0.0; // as last handed to updateFromTransport
    bool keyedWhileClosed_ = false;
    std::function<double()> glideClockForTest_; // declared before cursorGlide_, whose host reads it
    synth::ui::TimelineCursorGlide cursorGlide_{*this, makeCursorGlideHost()};

    // NOTE AUDITION: the track the sounding preview note was sent TO (invalid = silent); see the onAuditionNote wiring.
    synth::TrackId auditionTrackLatch_;

    // The button opens a MIDI/Audio menu rather than adding a MIDI track outright.
    ToolbarButton addTrackButton_{"Add"};
    EdgeResizeHandle trackHeaderWidthHandle_{EdgeResizeHandle::Axis::Horizontal};
    int trackHeaderWidth_ = 0; // 0 = the themed default
    int trackHeaderWidthAtPress_ = 0;
    void initTrackHeaderWidthHandle();

    // The theme's colour for a NEW marker (see addMarkerAtPlayhead). Falls back to the model's own
    // default with no themed LookAndFeel installed, like every other paint-time resolve here.
    juce::uint32 defaultMarkerColourArgb() const;

    // ---- Vertical track scroll/zoom (shared TimelineViewState::trackScrollY/rowHeightScale) ----
    // The clip lane's layout: the one row-geometry model both surfaces share.
    TimelineRowLayout rowLayout() const { return clipLaneArea_.getRowLayout(); }
    int liftedTrackRowHeight() const;
    // One track's row height (TimelinePanelTrackHeight.cpp).
    void beginTrackHeightDrag(synth::TrackId track);
    void dragTrackHeight(synth::TrackId track, int deltaPx);
    void endTrackHeightDrag(synth::TrackId track);
    void relayoutTrackRows();
    int trackIndexOf(synth::TrackId track) const;
    synth::TrackId heightDragTrack_;
    int heightDragStartPx_ = 0;
    double heightDragScale_ = 1.0;
    double maxTrackScrollPx() const;
    void scrollToRevealedLane(synth::LaneId lane);
    void scrollTrackRows(double deltaPx);
    void scrollByWheel(int axis, double amount, bool eased);
    void applyWheelScroll(int axis, double amount);
    synth::ui::WheelScrollRouter wheel_; // a notch eases, a trackpad is paced per VBlank frame (axis 0 = beats, 1 = px)
    void zoomTrackRows(double factor, double anchorLaneY);
    // Resets every track's own height (one undo step); false when none had one.
    bool clearTrackHeightOverrides();
    // anchorX is in the ruler's coordinate space (== TimelineViewState's x origin) -- see its
    // definition in TimelinePanelLayout.cpp for why this is the ONE horizontal-zoom writer.
    void zoomHorizontalAroundX(double factor, double anchorX);
    // The lanes-region anchors a keyboard zoom uses: the centre of what is on screen, in the same
    // coordinate spaces the wheel/pinch handlers feed their anchors from.
    double visibleCentreXInRuler() const noexcept;
    double visibleCentreYInLanes() const noexcept;

    // App-level scroll inversion — see setScrollInverted(). Every plain-scroll branch in
    // mouseWheelMove goes through synth::ui::scrollAmount with this flag.
    bool scrollInverted_ = false;
    // App-level ZOOM-scroll inversion — see setZoomScrollInverted(). Both Cmd-modified zoom
    // branches in mouseWheelMove XOR this against synth::ui::wheelGestureIsUpward(wheel).
    bool zoomScrollInverted_ = false;

    // Non-owning, may stay null (see setShortcutManager); the destructor's definition has the lifetime contract.
    ShortcutManager* shortcuts_ = nullptr;
    // Mirrors `shortcuts_` (set together in setShortcutManager), used ONLY by the destructor: unlike `shortcuts_`,
    // it turns null on its own once the referenced ShortcutManager is destroyed.
    juce::WeakReference<ShortcutManager> shortcutsWeak_;
    // juce::ChangeListener — rebuilds the tool-strip/snap/follow tooltips on every bindings change.
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    // Rebuilds every dynamic shortcut-hint tooltip this panel owns -- see its definition in
    // TimelinePanelComponent.cpp for the full call-site list.
    void refreshShortcutTooltips();
    // True when `key` is what the user has bound to `actionId`; the fallback applies only with no manager installed.
    bool matchesAction(const juce::KeyPress& key, const juce::String& actionId, const juce::KeyPress& fallback) const;
    // Pushes trackScrollY into the header viewport and repaints the lanes — the ONE place the two
    // columns are brought back in step after any scroll/zoom writer.
    void syncTrackScroll();

    // Forwards scrollbar/drag scrolling of the header column into the shared trackScrollY, so the
    // lanes follow a scrollbar drag exactly like they follow the wheel.
    struct HeaderViewport : juce::Viewport {
        std::function<void(int)> onScrolledY;
        void visibleAreaChanged(const juce::Rectangle<int>& newVisibleArea) override {
            if (onScrolledY)
                onScrolledY(newVisibleArea.getY());
        }
    };
    HeaderViewport trackHeaderViewport_;
    TrackHeaderList trackHeaderList_{*this};
    // One per track whose automation/modulator rows are open: the same resize edge as the row's own, continued
    // along the bottom of the block so the seam above the next track still resizes this track.
    std::map<synth::TrackId, std::unique_ptr<EdgeResizeHandle>> laneSeamHandles_;

    // Declared in this order so the button unbinds from the pane, and the pane lets go of its content, before either
    // is destroyed.
    TimelineRoutingPane routingPane_;
    SidePane sidePane_;
    SidePaneToggleButton sidePaneButton_;

    // The panel's own copy of the undo manager (markers, the add-track menu's marker entry).
    AppUndoManager* undoManager_ = nullptr;

    // After trackHeaderList_, which holds its lane headers and so must outlive it.
    TimelineAutomationLanes automationLanes_{viewState_, trackHeaderList_};
    synth::LaneId selectedAutomationLane_;

    DrawShape drawShape_ = DrawShape::Free;
    std::unique_ptr<TimelineShapePopups> shapePopups_; // the pen's shape list and formula box
    juce::Rectangle<int> transportBarBounds_;
    juce::Rectangle<int> trackHeaderBounds_;
    juce::Rectangle<int> lanesBounds_;
    juce::Rectangle<int> gridLanesBounds_; // lanesBounds_ minus the ruler strip at its top
    std::vector<juce::Component*> topBarStops();
    void initTransportFold();
    std::unique_ptr<class TransportRowFold> fold_;     // TimelinePanelTopBar.cpp
    std::unique_ptr<KeyRing> topBarKeys_;              // the top bar's key ring, built in the constructor
    std::unique_ptr<juce::Component> topBarRingProbe_; // hidden; reports the ring to test mode

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelinePanelComponent)
};

} // namespace synth::ui
