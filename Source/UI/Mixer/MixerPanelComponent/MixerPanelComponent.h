#pragma once

#include "MacroSet.h"
#include "Mixer/MixerViewDoc.h"
#include "Mixer/PeakMeterLatch.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/DetachablePanelHost/DockBackSlot.h"
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/ReorderDrag/ReorderCancelKey.h"
#include "UI/Layout/ReorderDrag/ReorderDragAnimator.h"
#include "UI/Layout/ReorderDrag/ReorderFramePump.h"
#include "UI/Layout/SidePane/SidePane.h"
#include "UI/Mixer/MixerDirectColumn.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelToolbar.h"
#include "UI/Mixer/MixerRowFocus.h"
#include "UI/Mixer/MixerRowsMotion.h"
#include "UI/Mixer/MixerSections/MixerSectionLayout.h"
#include "UI/Mixer/MixerZonesPane/MixerZonesPane.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace synth::ui::viewport_drag_scroll {
class ViewportDragFollower;
}

class AppUndoManager;
class GraphEditor;
class AudioEngine;
class ShortcutManager;

namespace synth {
class MidiRemoteProjectDoc; // Forward declaration (Source/MidiRemote/RemoteModel.h)
struct MixerColumn;         // Forward declaration (Source/Mixer/MixerModel/MixerModel.h)
struct MixerSnapshot;
} // namespace synth

namespace synth::ui {

class ColourPickerPopup;
class MixerColumnComponent;
class MixerSendList;
} // namespace synth::ui

// MixerPanelComponent.h (docs/mixer/panel.md#what-the-mixer-shows): the columns container -- a
// horizontally scrolling row of columns built from synth::buildMixerSnapshot(), rebuilt on every
// graph/timeline/macro change notification. Pure layout + rebuild-on-change; owns nothing
// audio-specific itself.
//
// Also the mixer's own keyboard-focus region ROOT (docs/control/shortcuts.md's "Mixer column
// navigation") -- a region ROOT, not per-column leaves: MixerColumnComponent/MixerMasterColumn/
// MixerDirectColumn's own controls all give up keyboard focus (setWantsKeyboardFocus(false)), so
// this panel is the single focusable leaf and keyPressed() (MixerPanelKeyboard.cpp) owns Left/
// Right column walk, Up/Down fader nudge, Enter select-on-canvas, the rebindable M/S/R actions, and
// Tab into the focused column's send and insert rows (MixerPanelRowKeyboard.cpp).
namespace synth::ui {

struct MixerTrackSelectionHost;
enum class TrackSwitch;

class MixerPanelComponent
    : public juce::Component
    , public DockBackSlot
    , public KeyboardContextMenuProvider
    , public KeyboardColourProvider {
public:
    MixerPanelComponent();
    ~MixerPanelComponent() override;

    /** An insert row's "Show on canvas" or a send row menu's "Show <bus> on canvas": selects THE module (never its
     * channel's macro), unfolding any collapsed macro that hides it first, then centres its card once the unfold has
     * landed. */
    void revealModuleOnCanvas(const juce::String& moduleUuid);

    // `meterReader` -- own consume-on-read latch slot per live view (see .cpp).
    void configure(juce::AudioProcessorGraph& graph, synth::TimelineDoc& doc, synth::MacroSet& macros,
                   AppUndoManager& undoManager, GraphEditor& graphEditor, AudioEngine& audioEngine,
                   synth::MeterReader meterReader = synth::MeterReader::Mixer);

    // Call once, right after configure() -- see .cpp for exactly what this copies.
    void copyWiringFrom(const MixerPanelComponent& other);

    /** Where the shared section heights persist (nullable; must outlive this panel). Loads them now. */
    void setSettingsStore(juce::PropertiesFile* settings);

    /** Whether the panel's host can grow taller right now (null or false: the content scrolls instead). */
    std::function<bool()> canGrowHost;
    /** Grows the host by `extraPx` (0 with `commit` only persists); message thread only. */
    std::function<void(int extraPx, bool commit)> growHost;

    /** Grows the host (only grows) so every section fits beside a minimum-height fader. */
    void growHostToFitSections();

    /** The panel height at which the toolbar and every column at its full section heights fit. */
    int requiredPanelHeight() const noexcept;

    // ---- Side pane, zones and visibility (docs/mixer/panel.md#side-pane-zones-and-visibility) ----

    /** The pane at the left of the panel, which travels with it into a detached window. */
    SidePane& getSidePane() noexcept { return sidePane_; }
    void setDockBackButton(juce::Button* button) override { toolbar_.setDockBackButton(button); }
    /** The toolbar button that shows and hides it. */
    SidePaneToggleButton& getSidePaneButton() noexcept { return toolbar_.getSidePaneButton(); }
    /** The toolbar's Inserts / Sends / EQ toggle and the shortcut action it mirrors (shortcut hints). */
    juce::Button& getSectionToggle(MixerSection section) noexcept { return toolbar_.getSectionToggle(section); }
    static juce::String sectionToggleActionId(MixerSection section);
    /** The "Show button labels" preference for the toolbar's buttons: names beside the icons, or icons only. */
    void setToolbarLabelsShown(bool shown) { toolbar_.setLabelsShown(shown); }
    /** Shows or hides the side pane; `forceOpen` only ever opens it. Always true (the mixer has a pane). */
    bool toggleSidePane(bool forceOpen = false);

    /** The project's pin / hide document; the panel owns a default until setViewDoc() shares another. */
    synth::MixerViewDoc& getViewDoc() noexcept { return *viewDoc_; }
    /** `doc` (null restores the panel's own) must outlive this panel; the docked panel and its mirror share one. */
    void setViewDoc(synth::MixerViewDoc* doc) noexcept { viewDoc_ = doc != nullptr ? doc : &ownedViewDoc_; }
    /** Fired after a pin / hide edit and after its undo or redo; the owner rebuilds every live mixer view. */
    std::function<void()> onMixerViewChanged;

    /** Each of these is one undo step and rebuilds the mixer. `channelId` is a MixerViewDoc id. */
    void pinChannel(const juce::String& channelId, synth::MixerZone zone);
    /** A side-pane drop into another group: `channelId` joins `zone` just before `beforeId` (last when empty), as one
     *  undo step. A pinned group saves the slot in the view document; Scrolling follows the tracks' order, so a track
     *  or bus drop there moves it in that order within the same step. */
    void dropChannelInZone(const juce::String& channelId, synth::MixerZone zone, const juce::String& beforeId);
    /** Moves `channelId` to the place `targetId` holds: in a pinned group, in that group's saved order; otherwise
     * tracks via onMoveTrack and buses in the saved bus order. */
    void moveChannelWithinZone(const juce::String& channelId, const juce::String& targetId);
    void setChannelHidden(const juce::String& channelId, bool hidden);
    /** Channel link (docs/mixer/channel-link.md, MixerPanelLink.cpp). Links the selected strips, `channelId` among
     *  them, so their faders, mute and solo move together: one undo step. False (nothing changed) when fewer than two
     *  strips are selected or `channelId` is not one of them. */
    bool linkSelectedChannels(const juce::String& channelId);
    /** Takes `channelId` out of its link group, one undo step; false when it was in none. */
    bool unlinkChannel(const juce::String& channelId);
    /** The ids of the shown strips whose track is selected in the mixer, in column order. */
    std::vector<juce::String> selectedStripIds() const;
    /** Opens the All EQs window on the selected channel's EQ, else the channel that last held the keys, else the first
     *  EQ of the list. `opener` is the control it grows from, when one was pressed. */
    void openAllEqs(juce::Component* opener = nullptr);
    void showAllChannels();
    /** Shows only this channel, or restores the previous hidden set when it already is the only one. */
    void soloShowChannel(const juce::String& channelId);

    MixerZonesPane& getZonesPaneForTest() noexcept { return zonesPane_; }
    int getColumnIndexContainingForTest(const juce::Component* focused) const { return columnIndexContaining(focused); }
    juce::Viewport& getLeftZoneViewportForTest() noexcept { return leftZone_.viewport; }
    juce::Viewport& getRightZoneViewportForTest() noexcept { return rightZone_.viewport; }
    /** The zone the Nth laid-out column (see getFocusedColumnIndexForTest) sits in. */
    synth::MixerZone getColumnZoneForTest(int index) const {
        return index >= 0 && index < (int)columnEntries_.size() ? columnEntries_[(size_t)index].zone
                                                                : synth::MixerZone::Scrolling;
    }
    /** The header context menu's "Pin left / Pin right / Unpin" items are driven through this seam. */
    void setShowZoneMenuHookForTest(std::function<void(juce::PopupMenu&)> hook) { showZoneMenuHook_ = std::move(hook); }
    void showChannelMenuForTest(const juce::String& channelId) { showChannelMenu(channelId); }

    MixerSectionLayout& getSectionLayout() noexcept { return sectionLayout_; }
    MixerPanelToolbar& getToolbarForTest() noexcept { return toolbar_; }
    /** The drag bubble's text ("5 rows"), empty while no divider is being dragged. */
    juce::String getDragBubbleTextForTest() const;
    juce::Viewport& getViewportForTest() noexcept { return viewport_; }

    /** Forwarded from MixerDirectColumn -- BottomDockComponent wires this to
     *  MainComponent::makeChannelForNode, the same "Make channel" entry point every other trigger
     *  (header menu, canvas menu, module-card menu) already uses. */
    std::function<void(juce::AudioProcessorGraph::NodeID)> onMakeChannelForNode;

    /** Forwarded from every column's insert list after an add/reorder/remove mutation --
     *  BottomDockComponent wires this to MainComponent::reconcileTimelineAfterGraphChange. */
    std::function<void()> onGraphMutated;
    /** Fired before a column or insert selects its card on the canvas, so the canvas is on screen first. */
    std::function<void()> onRevealCanvas;

    /** Fired after a real interactive mute/solo/pan-law change -- see the .cpp wiring. */
    std::function<void()> onLiveMixerStateChanged;

    /** Creates a group/send bus channel -- bypassed EQ -> bypassed Compressor -> Stereo Strip ->
     *  Master(Mix), boxed in a macro named "Bus N" -- as ONE recordGraphAndMacroChange step, and
     *  returns its strip's node id (invalid on failure). Wired to the toolbar's "Add Bus" button and
     *  to every send row's "New bus..." item (see docs/mixer/sends-and-buses.md). */
    juce::AudioProcessorGraph::NodeID createBus();

    // Drag-reorders a send row, one undo step (see docs/mixer/sends-and-buses.md#reordering-sends).
    bool moveSendRow(juce::AudioProcessorGraph::NodeID stripNodeId, int fromRow, int toRow);

    // A dropped send row's settle, kept across the rebuild its commit causes (the send list is
    // destroyed with its column): rebuild() hands it to the new column of the same strip, then clears it.
    struct PendingSendSettle {
        juce::AudioProcessorGraph::NodeID strip;
        int row = -1;
        float fromY = 0.0f;
    };
    PendingSendSettle pendingSendSettle_;

    // The same for a moved insert row: set by the list just before its commit, played on the rebuilt column.
    PendingSendSettle pendingInsertSettle_;
    // Hands `list` (of the column whose strip or Master node is `columnNode`) the panel's rebuild hold and settle.
    void playInsertSettle();
    void wireInsertReorder(MixerInsertList& list, juce::AudioProcessorGraph::NodeID columnNode);

    // Nullable MidiRemoteProjectDoc moveSendRow swaps a moved send's mappings on; unset == does less.
    void setMidiRemoteDoc(synth::MidiRemoteProjectDoc* doc) noexcept { midiRemoteDoc_ = doc; }

    // Republishes MIDI Remote assignments; called after moveSendRow's edit and as its undo/redo postRestore.
    std::function<void()> onPublishMidiRemoteAssignments;

    /** Fires when the Arm key (rebindable "timelineArmFocusedTrack") is pressed with a
     *  linked strip focused -- BottomDockComponent wires this to
     *  MainComponent::performTrackEdit([&doc,id]{ doc.setTrackArmed(id, !doc.getTrack(id)->armed); }),
     *  never a direct TimelineDoc write (that would skip timelineChanged/reconcile -- root
     *  CLAUDE.md's "every graph change must reach MainComponent::timelineChanged" invariant, which
     *  this ISN'T a graph change of, but the undo-bracket convention every other track edit goes
     *  through regardless). */
    std::function<void(synth::TrackId)> onArmTrack;

    /** Builds the colour picker of one track -- the one its Timeline swatch opens. MainComponent wires it through
     *  BottomDockComponent; left null, a track column's dot is a plain swatch (a column with a macro still opens the
     *  macro's picker). */
    std::function<std::unique_ptr<ColourPickerPopup>(synth::TrackId)> buildTrackColourPicker;

    /** What a column's colour dot recolours: its one feeding track, its channel macro, or nothing. */
    enum class ColourRoute { None, Track, Macro };
    /** Test seam: the route the strip column `uuid` would take; None when there is no such column. */
    ColourRoute getColourRouteForTest(const juce::String& uuid) const;
    /** Test seam: receives the picker a dot click built (null when there is none) instead of opening a CallOutBox,
     *  the same split ColourPickerPopup's own seams use. A null hook restores the real launch. */
    void setShowColourPickerHookForTest(
        std::function<void(ColourRoute, std::unique_ptr<ColourPickerPopup>, juce::Rectangle<int>)> hook) {
        showColourPickerHook_ = std::move(hook);
    }

    /** Fired when a track column is dropped in a new place: moves `trackId` to timeline index
     *  `newIndex`. BottomDockComponent wires this to MainComponent::performTrackEdit(moveTrack) --
     *  one undo step -- and rebuilds the mixer; never a direct TimelineDoc write. */
    std::function<void(synth::TrackId, int newIndex)> onMoveTrack;

    /** The strip menu's "Duplicate Track": the same action as the timeline row's menu and Cmd+D. BottomDockComponent
     *  wires this to MainComponent::duplicateTrack. */
    std::function<void(synth::TrackId)> onDuplicateTrack;

    /** The timeline's track selection, shared with the mixer, and the actions that work on it.
     *  BottomDockComponent::setTrackSelectionHost wires it to MainComponent. */
    void setTrackSelectionHost(MixerTrackSelectionHost host);
    const MixerTrackSelectionHost& selectionHost() const;
    /** Every strip's selected look follows the host's selection (after a change there, and after each rebuild). */
    void syncTrackSelectionVisuals();
    /** Test seam: a press and release on strip column `index`'s header with `mods`, in the order JUCE delivers them
     *  (the header's own handler, then this panel's listener). */
    void pressStripHeaderForTest(int index, juce::ModifierKeys mods);
    /** Test seam: the same press at `localPoint` of strip column `index`, on whatever part of the strip is there. */
    void pressStripAtForTest(int index, juce::Point<int> localPoint, juce::ModifierKeys mods);

    /** The ShortcutManager the M/S/R keys resolve their rebindable bindings against
     *  ("timelineMuteFocusedTrack"/"timelineSoloFocusedTrack"/"timelineArmFocusedTrack" -- the
     *  SAME action ids the Timeline track header row already binds, deliberately: a new id would
     *  not inherit a user's existing rebind). Null (the default) falls back to the hardcoded bare
     *  letters, same "no manager installed" contract every other surface action in this app
     *  follows. Safe to call before or after columns exist -- keyPressed() always reads the
     *  member, never a value captured at bind time. */
    void setShortcutManager(ShortcutManager* manager) {
        shortcuts_ = manager;
        refreshShortcutHints();
    }
    /** Re-reads the section toggles' and the colour dots' shortcut hints after a rebind. */
    void refreshShortcutHints();

    /** Re-runs buildMixerSnapshot() and brings the column set in line with it, keeping every strip column whose
     *  column did not change (MixerPanelColumnReuse.cpp). Also re-resolves focusedColumnIndex_ by NodeID/uuid across
     *  the rebuild -- see MixerPanelKeyboard.cpp's resolveFocusAfterRebuild() for the by-identity match rule. */
    void rebuild();

    /** Unbinds every strip column's + Master's fader/pan/mute/solo/meter from whatever
     *  processor/parameters they currently reference, WITHOUT destroying or rebuilding anything --
     *  wired to GraphEditor::onBeforeDetachAllModuleComponents (MainComponent's own setup), so it
     *  runs before every graph-replacing mutation (undo/redo restore, New Patch, Load, AI patch
     *  apply) frees the nodes those bindings point at. rebuild()'s own stripColumns_.clear() (which
     *  destroys the strip columns' MixerFaders, calling their now-safe idempotent unbind() again)
     *  and buildMixerSnapshot()'s eventual re-bind against the NEW graph both then run afterwards,
     *  from the after-restore hook -- see docs/mixer/panel.md#unbinding-before-a-graph-change. */
    void unbindAllColumns();
    /** unbindAllColumns() for a restore that frees only `doomed`: only the strip columns (and Master) bound to one of
     *  them are unbound, and only those are rebuilt. */
    void unbindColumnsFor(const std::vector<juce::AudioProcessorGraph::NodeID>& doomed);

    /** Rebuild ONLY when what is shown no longer matches the graph: the columns are detached (unbindAllColumns()
     *  or unbindColumnsFor() since the last rebuild), or a fresh snapshot differs from the one the last rebuild
     *  showed (a module patched into or out of a track's chain, a cable moved). Edits that rebuild nothing of
     *  their own reach it: a single-node removal (deleteSelection(), requestDeleteModule(), replaceModule()),
     *  whose only post-apply hook is reconcileTimelineBindingsOnly(), and a cable patched on the canvas, which
     *  fires no component rebuild at all. Wired to GraphEditor::onGraphStructureChanged and to every recorded
     *  edit (MainComponent's undo-manager broadcast). Unchanged graph: one snapshot build and compare, no
     *  rebuild; and rebuild() itself keeps every column that did not change. */
    void rebuildIfStale();

    /** Catches up on the rebuildIfStale() calls skipped while this panel was hidden (docs/layout/rendering.md, "A
     *  closed panel does no work"). */
    void visibilityChanged() override;
    /** rebuild() now when shown; when hidden, only remembers to rebuild once shown. For the callers that rebuild on
     *  every graph change rather than on a known mixer edit. */
    void rebuildWhenShown();
    /** How many times rebuild() has laid the columns out. */
    int getRebuildCountForTest() const noexcept { return rebuildCount_; }

    /** Column motion (MixerPanelColumnMotion.cpp), the horizontal twin of the timeline's rows. A rebuild of a
     *  showing panel that adds or removes one scrolling column animates it by itself, in every mixer instance and
     *  whichever path made the change; a load, a catch-up on becoming visible and a change that adds and removes
     *  together land at once. noteColumnsLeaving() before a change that may remove a track's column and
     *  finishColumnChange() once it and its rebuilds have landed group several rebuilds into one motion. The columns
     *  after a removed one close the gap; a column an undo brings back is made room for, grows back and gets a fading
     *  outline. Only the scrolling group moves; no-ops off screen. */
    void noteColumnsLeaving();
    /** Before an add or duplicate that spans several rebuilds: the column that arrives grows in once they have all
     *  landed. The arm lasts until the next finishColumnChange(). */
    void armColumnInsertMotion(); // call before the add: it pictures the columns as they stand
    void finishColumnChange();
    /** `copy` is a duplicate of `source`: the copy's column comes out of the source's column (and, on undo, goes back
     *  into it) in one movement with the others. Call before finishColumnChange(). */
    void noteDuplicateOrigin(synth::TrackId copy, synth::TrackId source);
    /** Test seam: animate even though the panel is not showing. */
    void forceColumnMotionForTest(bool on) noexcept { columnMotionForced_ = on; }
    synth::ui::ExitEnterListMotion& getColumnMotionForTest() noexcept { return columnMotion_; }

    int getColumnCount() const noexcept { return (int)columnEntries_.size(); }

    /** The Nth strip column (in the same track order buildMixerSnapshot returns), or null out of
     *  range -- a stable handle for a test to drive real mouse events against without depending on
     *  juce::Viewport's own internal child layout (scrollbars, the viewed-content wrapper). */
    MixerColumnComponent* getStripColumnForTest(int index) const {
        return index >= 0 && index < (int)stripColumns_.size() ? stripColumns_[(size_t)index].get() : nullptr;
    }
    MixerDirectColumn* getDirectColumnForTest() const { return directColumn_.get(); }
    /** Strip columns constructed since this panel was made (a kept column is not counted). */
    int getStripColumnsBuiltForTest() const noexcept { return stripColumnsBuilt_; }
    MixerMasterColumn* getMasterColumnForTest() const { return masterColumn_.get(); }
    void pressEmptySpaceForTest();
    void pressMasterForTest();
    /** True from the first drag step of a column reorder until its drop has finished settling. */
    /** A dropped send row's settle is waiting for the rebuild that will consume it. */
    bool hasPendingSendSettleForTest() const noexcept { return pendingSendSettle_.row >= 0; }
    bool isColumnReorderActiveForTest() const noexcept { return columnReorder_.isReordering(); }
    /** One display frame of the edge follow, as the pump would run it (off screen no display frame comes). */
    void edgeFollowFrameForTest();
    /** The Esc key press a real column drag would receive from the window. */
    bool sendEscapeToColumnDragForTest() {
        return columnCancelKey_.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey), this);
    }

    /** The empty-state hint (see emptyHint_). */
    const juce::Label& getEmptyHintForTest() const noexcept { return emptyHint_; }

    /** -1 when nothing is focused, else an index into the same left-to-right order
     *  rebuild() lays out (strips, then Direct if visible, then Master if visible). */
    int getFocusedColumnIndexForTest() const noexcept { return focusedColumnIndex_; }
    /** The focused column's outline shows (a column has the keys, which are in the panel and were used last). */
    bool isFocusedColumnOutlineShownForTest() const;

    /** The component setFocusedColumnIndex() would call grabAccessibilityFocus()
     *  toward for the CURRENTLY focused column -- null when nothing is focused. Lets a test assert
     *  WHICH control (a strip/Master's fader slider, or the Direct column itself) the arrow-walk
     *  points real accessibility focus at, without needing the native peer real focus movement
     *  itself needs (getAccessibilityHandler() returns null headless regardless -- see
     *  MixerAccessibilityTests.cpp's own header comment for this suite's established gap). */
    juce::Component* getAccessibilityFocusTargetForTest() const;

    /** Scrolls the column for `stripId` into view; with `takeKeys` (the channel chip's reveal) it also becomes the
     *  focused column and the panel takes the keys, so its ring shows. False when no column matches (nothing to
     *  reveal -- the caller falls back to the canvas). */
    bool revealColumn(juce::AudioProcessorGraph::NodeID stripId, bool takeKeys = false);

    /** One 10 Hz tick while the mixer tab is showing -- measures the elapsed time since the last
     *  call (juce::Time::getMillisecondCounterHiRes()) and ticks every column's meter with
     *  it, so the ballistics stay rate-independent of this poll's actual cadence (gated on tab
     *  visibility, so ticks are not always exactly 100 ms apart). The first call after a period of
     *  not ticking (tab just became visible) measures a implausibly large gap and clamps it, so the
     *  very first tick back doesn't snap every bar's release/peak-hold decay instantly to silence. */
    void refreshMeters();

    /** How many times refreshMeters() has actually run -- the one deterministic
     *  way to prove MainComponent::timerCallback()'s gate (isMixerShowing() ||
     *  mixerPlacement_.isOwnPanelShowing()) did or didn't call it on a given tick, without needing
     *  to render real audio through the graph just to observe a meter move. */
    int getRefreshMetersCallCountForTest() const noexcept { return refreshMetersCallCount_; }

    /** The toolbar's "Reset Meters" action, and an Option/Alt-click on ANY
     *  column's own clip readout -- resets every strip/Master readout to "-inf", not clipped. */
    void resetAllMeterReadouts();

    /** No-op if no visible column has `nodeId`. */
    void setMidiLearnArmed(juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId);
    /** Idempotent -- a no-op if nothing is armed. */
    void clearMidiLearnArmed();

    /** Same contract as setMidiLearnArmed()/clearMidiLearnArmed() above, for Solo. */
    void setMidiLearnArmedSolo(juce::AudioProcessorGraph::NodeID nodeId);
    /** Idempotent -- a no-op if nothing is armed. */
    void clearMidiLearnArmedSolo();
    void collectPickCandidates(std::vector<PickCandidate>& out) const;

    /** Forwarded to every strip column -- wired once by MainComponent to
     *  MidiLearnController::armNodeCommand/forgetNodeCommand/queryNodeCommandMappings. */
    std::function<void(juce::AudioProcessorGraph::NodeID)> onSoloMidiLearnRequested;
    std::function<void(juce::AudioProcessorGraph::NodeID)> onSoloMidiForgetRequested;
    std::function<juce::String(juce::AudioProcessorGraph::NodeID)> onQuerySoloMidiMapping;

    /** Re-syncs every column's + Master's mute/solo/pan-law visuals -- see the .cpp definition. */
    void refreshLiveMixerVisuals();

    void refreshTrackColours(); // see the .cpp definition

    /** Opens the Parametric EQ window of the EQ insert at `nodeId` (the "mixerOpenEq" key). The default
     *  finds the node's card on the canvas and opens its pop-out editor; a test replaces it. */
    std::function<void(juce::AudioProcessorGraph::NodeID)> onOpenEqWindow;

    /** The send or insert row the keyboard focus sits on, or none while it is on a column
     *  ("mixerEnterRows" moves into the rows, Esc back out). See MixerPanelRowKeyboard.cpp. */
    std::optional<MixerRowRef> getFocusedRowForTest() const noexcept { return rowFocus_; }
    std::optional<std::pair<int, int>> getSelectedRowRangeForTest() const { return selectedRowRange(); }
    /** What a screen reader hears for the focused row ("Send to Reverb Bus, -6.0 dB"); empty in column mode. */
    juce::String getFocusedRowDescriptionForTest() const { return getDescription(); }
    /** The focused row's ring rectangle in this panel's coordinates; empty when none or scrolled out of view. */
    juce::Rectangle<int> getFocusedRowBoundsForTest() const { return focusedRowBounds(); }
    juce::Rectangle<float> getRowRingBoundsForTest() const { return rowRingBounds(); }

    bool keyPressed(const juce::KeyPress& key) override;
    /** The top bar's key ring (docs/mixer/top-bar-keys.md). */
    KeyRing& getTopBarRingForTest() noexcept { return topBarRing_; }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return topBarRing_.createAccessibilityHandler();
    }
    /** Leaving the panel (another control or region takes focus) ends row mode and the top-bar ring. */
    void focusLost(FocusChangeType cause) override;
    /** Coming back shows the focused column's ring again (focusLost hid it). */
    void focusGained(FocusChangeType cause) override;
    void focusOfChildComponentChanged(FocusChangeType cause) override;
    /** Opens the focused column's header right-click menu, anchored at that column. False with no column focused. */
    bool showContextMenuForKeyboardFocus() override;
    /** The focused strip's colour picker, as the colour key opens it. False on a column with nothing to recolour. */
    bool openColourForKeyboardFocus() override { return openFocusedColour(); }
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

private:
    /** What a column's canvas target resolves to: a macro to select, else a bare node. */
    struct CanvasTarget {
        juce::String macroId;
        juce::AudioProcessorGraph::NodeID nodeId;
    };
    std::optional<CanvasTarget> resolveCanvasTarget(const juce::String& targetId) const;
    void selectOnCanvas(const juce::String& targetId);
    void revealOnCanvas(const juce::String& targetId);
    // ---- Colour dot -- implemented in MixerPanelColour.cpp ----
    ColourRoute colourRouteFor(const std::vector<synth::TrackId>& feedingTracks, const juce::String& uuid) const;
    void openColourPicker(const juce::String& uuid, juce::Rectangle<int> dotScreenBounds);
    juce::String bypassShortcutText() const;
    juce::String eqBypassShortcutText() const;
    juce::String colourShortcutText() const;
    bool openFocusedColour();
    bool panFocused(float delta);
    bool hideFocusedChannel();
    juce::String panShortcutText() const;
    juce::String faderShortcutText() const;
    static constexpr float kPanStep = 0.1f; // a tenth of the way to one side
    void wireSectionLayout();
    void onSectionGeometryChanged();
    void wireSectionFades();
    void onSectionAppearanceChanged();
    void onSectionLayoutCommitted();
    bool contentScrollsVertically() const;
    void paintDragBubble(juce::Graphics& g) const;
    void repaintDragBubbleStrip();

    /** True between an unbindAllColumns() and the rebuild() that re-binds -- see
     *  rebuildIfStale(). */
    bool columnsUnbound_ = false;
    /** A rebuildIfStale() came in while the panel was hidden and did nothing; visibilityChanged() runs it. */
    bool staleCheckPending_ = false;
    bool rebuildPending_ = false; // a rebuildWhenShown() came in while hidden
    /** Above 0 while a column's own mutation is mid-flight: rebuildIfStale() / rebuildWhenShown() do nothing, because
     *  they would destroy the list that is still committing. The mutation's own onMutated() does the one rebuild. */
    int rebuildHoldDepth_ = 0;
    /** The rows of the strip columns the running rebuildFrom() replaced, by column uuid (MixerRowsMotion). */
    std::vector<std::pair<juce::String, MixerRowsMotion::Snapshot>> pendingRowMotions_;
    std::map<juce::String, MixerRowArrivals> rowArrivals_; // by column uuid; outlives the columns it describes
    /** Where the replaced columns' insert and send lists were scrolled, by column uuid (restored after layout). */
    std::vector<std::pair<juce::String, MixerScrollCarry>> pendingScrollCarries_;
    /** True for a rebuild an undo or redo caused (see rebuildFrom); its rows and strip names glide. */
    bool restoredRebuild_ = false;
    int restoreSerialSeen_ = 0;
    RestoreWatch colourWatch_; // whether a track colour refresh is an undo or redo (the header colour eases)
    std::shared_ptr<const MixerTrackSelectionHost> selectionHost_;
    int rebuildCount_ = 0;                       // backs getRebuildCountForTest()
    std::vector<juce::uint32> trackColoursSeen_; // track and macro colours at the last rebuild()/refreshTrackColours()
    int colourPickSeen_ = -1;                    // ColourPick::takeSince()
    bool pickedRebuild_ = false; // the running rebuild is the first since a colour pick: replaced dots go on easing
    /** rebuild() with the snapshot already built (and its saved bus order applied) by the caller. */
    void rebuildFrom(synth::MixerSnapshot snapshot);
    synth::MixerSnapshot snapshotShown_; // what the last rebuild() laid out; rebuildIfStale() compares to it

    /** One entry per column rebuild() lays out, in the same left-to-right order -- the
     *  panel's own model of "what can be focused", kept separate from MixerColumnComponent so
     *  that header stays uninvolved in feeding-track bookkeeping it has no other use for (plan's
     *  own file-size budget). */
    struct ColumnEntry {
        enum class Kind { Strip, Direct, Master };
        Kind kind = Kind::Strip;
        juce::Component* component = nullptr;
        juce::AudioProcessorGraph::NodeID nodeId; // invalid for Direct
        juce::String uuid;                        // stable re-resolve key; empty for Direct
        juce::String channelId;                   // MixerViewDoc's id for this column
        synth::MixerZone zone = synth::MixerZone::Scrolling;
        int zoneIndex = 0;                         // position among the columns of the same zone
        bool linkedToTrack = false;                // Strip only
        std::vector<synth::TrackId> feedingTracks; // Strip only
    };
    struct FocusIdentity {
        ColumnEntry::Kind kind;
        juce::String uuid;
    };
    std::optional<FocusIdentity> focusFallback_; // where focus goes when the focused column is gone after a rebuild

    // ---- Incremental column rebuild -- implemented in MixerPanelColumnReuse.cpp -------------------
    /** What the panel itself gave a strip column; with MixerColumnComponent::showsColumn it decides reuse. */
    struct StripColumnState {
        bool colourEditable = false;
        synth::MixerZone zone = synth::MixerZone::Scrolling;
        bool unbound = false;         // released by unbindColumnsFor(): rebuilt, never kept
        juce::StringArray linkedWith; // the other strips in this one's link group (the header's chip)
    };
    using StripColumnsByUuid = std::map<juce::String, std::unique_ptr<MixerColumnComponent>>;
    /** Moves every strip column out of stripColumns_, keyed by uuid, for rebuild() to take back. */
    StripColumnsByUuid releaseStripColumns();
    /** The column rebuild() shows for `column`: the one in `previous` when it is still bound and was built from the
     *  same inputs, else a fresh one. */
    std::unique_ptr<MixerColumnComponent> takeOrBuildStripColumn(StripColumnsByUuid& previous,
                                                                 const synth::MixerColumn& column,
                                                                 const juce::String& channelId);
    std::unique_ptr<MixerColumnComponent> buildStripColumn(const synth::MixerColumn& column,
                                                           const juce::String& channelId, const juce::String& sources,
                                                           const StripColumnState& state);
    juce::String sourcesTextFor(const synth::MixerColumn& column) const;
    juce::String mutedByFolderFor(const synth::MixerColumn& column) const;
    bool anyStripColumnUnbound() const;
    std::unordered_map<const MixerColumnComponent*, StripColumnState> stripColumnState_;
    int stripColumnsBuilt_ = 0;
    bool masterColumnUnbound_ = false; // released by unbindColumnsFor(); the next rebuild() re-binds it

    // ---- Keyboard dispatch -- implemented in MixerPanelKeyboard.cpp ----------------------------
    bool matchesAction(const juce::KeyPress& key, const juce::String& actionId, const juce::KeyPress& fallback) const;
    static juce::KeyPress defaultSectionToggleKey(MixerSection section);
    juce::String sectionToggleShortcutText(MixerSection section) const;
    bool moveFocus(int direction);
    bool nudgeFocusedFader(float deltaDb);
    /** The dB step the fader nudge keys give `key`: +-1 dB, +-0.1 dB with Alt added, else 0. */
    float faderNudgeFor(const juce::KeyPress& key) const;
    bool selectFocusedOnCanvas();
    bool toggleFocusedLink(); // the link key: unlinks the focused strip, or links it with the selected strips
    juce::StringArray linkedNamesFor(const juce::String& channelId) const;
    juce::String linkShortcutText() const;
    juce::String loudnessShortcutText() const;
    bool toggleFocusedMuted();
    bool toggleFocusedSoloed();
    bool armFocusedTrack();
    int columnIndexContaining(const juce::Component* focused) const;
    int columnIndexOf(const juce::Component* c) const; // the column holding `c`, or -1
    /** A press anywhere in a column (a control, the header or empty space) focuses that column. */
    void focusColumnFromClick(const juce::MouseEvent& e);
    void pressRow(juce::Component& list, MixerRowKind kind, int row, bool keepSelection);
    void pressRowOfControl(juce::Component& control);
    void pressPartRow(const juce::MouseEvent& e);
    bool popupHoldsKeys() const;
    bool duplicateFocusedTrack(); // the Duplicate key: the focused strip's one feeding track
    // Selection, delete and move (MixerPanelTrackSelection.cpp): the timeline's conventions on the strips.
    bool deleteFocusedTracks(); // Backspace or Delete
    bool mayDeleteTrackFrom(const juce::Component* focused) const;
    bool enterTopBar();                 // the ring onto the top bar: Up on a strip, Cmd+Up from anywhere in the mixer
    bool toggleFocusedTrackSelection(); // Cmd+Space
    bool moveSelectedStrips(int direction); // Option+Left / Option+Right
    void selectFocusedStripTrack();         // arrow keys: the selection follows the focused strip
    void dropTrackSelection();              // nothing washed
    void collapseSelectionTo(int columnIndex);
    bool collapseMultiSelection(); // Escape
    bool isEmptyMixerSpace(const juce::Component* pressed) const;
    std::vector<synth::TrackId> tracksToMove() const;
    void settleColumnsAfterMove(const std::vector<juce::String>& uuids);
    // A rebuild that only reorders strips (MixerPanelColumnDrag.cpp): where they stood, then their glide.
    struct StripPlace {
        juce::String uuid;
        float x = 0.0f;
        bool trackless = false;
    };
    std::vector<StripPlace> stripPlaces() const;
    void glideReorderedStrips(const std::vector<StripPlace>& before);
    void selectFromStripPress(const juce::MouseEvent& e, int index);
    bool extendStripSelection(int direction);       // Shift+Left / Shift+Right
    void claimTrackSelection(synth::TrackId track); // the strip's track becomes the mixer's own selection if not yet
    /** M, S or Arm on the strip `column`: to every selected track when its track is one of them, else `actHere` only.
     */
    void switchOnSelection(const juce::Component* column, TrackSwitch which, const std::function<void()>& actHere);
    bool switchFromKey_ = false;       // set around M, S and R on the focused strip, unlike a press on its button
    bool modifiedHeaderPress_ = false; // a Cmd/Ctrl/Shift press on a strip edits the selection, never selects the macro
    void noteKeyboardMoved();          // shows or hides the focused column's ring as the keyboard leaves or returns
    bool handlePanelKey(const juce::KeyPress& key); // keyPressed's body, before the keys come back from a control
    void followFocusedStripPart();                  // the column holding the focused control becomes the focused column
    bool isKeyboardAwayNow() const; // the keyboard is not on the panel, read from real focus and visibility now
    bool renameFocusedColumn();     // the Rename key: the focused column's header name editor

    // ---- Row focus -- implemented in MixerPanelRowKeyboard.cpp ---------------------------------
    /** The focused column's insert / send lists while their sections are shown; null otherwise. */
    MixerInsertList* focusedInsertList() const;
    MixerSendList* focusedSendList() const;
    /** The focused column's rows in walk order: its inserts, then its sends. */
    std::vector<MixerRowRef> focusedRows() const;
    MixerColumnComponent* focusedEqColumn() const;
    MixerColumnComponent* focusedOutputColumn() const;
    MixerMasterColumn* focusedLoudnessColumn() const;
    bool enterRows();
    void exitRows();
    bool handleRowKey(const juce::KeyPress& key);
    bool stepRow(int direction);
    bool nudgeFocusedSend(float deltaDb);
    /** On an insert split row, opens (Right) or folds (Left) it; Left on a path row steps up to its split row. */
    bool foldFocusedRow(bool open);
    bool removeFocusedRow();
    bool toggleFocusedRowBypass();
    bool toggleFocusedEqBypass();
    bool resetWholeSongLoudness(); // its key, from any focus
    bool moveFocusedRow(int delta);
    bool openFocusedRow();
    bool openFocusedEq();
    void openEqWindowOnCanvas(juce::AudioProcessorGraph::NodeID nodeId);
    /** Puts the keys on `row` alone: a selection of several rows ends. */
    void setRowFocus(std::optional<MixerRowRef> row);
    // Several rows at once -- implemented in MixerPanelRowSelection.cpp
    bool extendRowSelection(int direction); // Shift+Up / Shift+Down
    void setRowSpan(MixerRowKind kind, int anchor, int end, int focus);
    bool restoreRowSpan();
    /** The selected rows, first and last; empty when there are none or the rows are no longer neighbours. */
    std::optional<std::pair<int, int>> selectedRowRange() const;
    juce::String rowKeyOf(MixerRowKind kind, int row) const;
    int rowWithKey(MixerRowKind kind, const juce::String& key) const;
    int selectableRowCount(MixerRowKind kind) const;
    juce::String rowKeysText() const;
    /** Keeps the row focus valid after the rows or the sections shown changed under it. */
    void reconcileRowFocus();
    /** After a rebuild: puts the keys on the row an add just made (set by noteRowAdded), once. */
    void applyPendingAddedRow();
    void noteRowAdded(ColumnEntry::Kind column, const juce::String& uuid, MixerRowKind kind, int key);
    void syncRowVisuals();
    void refreshRowAccessibility();
    juce::Rectangle<int> focusedRowBounds() const;
    juce::Rectangle<float> rowRingBounds() const; // focusedRowBounds(), where a running row motion draws it
    void paintRowFocusRing(juce::Graphics& g) const;
    /** Re-resolves focusedColumnIndex_ after a rebuild by IDENTITY, never by raw index -- a
     *  strip insert/removal elsewhere in the column order would otherwise silently reattach focus
     *  to the wrong column. `hadFocus` is false when nothing was focused before the rebuild (then
     *  this is a no-op, focusedColumnIndex_ already reset to -1 by rebuild()). Direct matches by
     *  kind alone (there is only ever one, and it carries no uuid); Strip/Master match by uuid. */
    void resolveFocusAfterRebuild(bool hadFocus, ColumnEntry::Kind previousKind, const juce::String& previousUuid);
    void setFocusedColumnIndex(int index);
    void syncFocusVisuals();
    void revealFocusedColumn();
    /** Moves REAL accessibility focus (VoiceOver's cursor) onto whatever
     *  getAccessibilityFocusTargetForTest() currently resolves to. Called ONLY from
     *  setFocusedColumnIndex() -- i.e. real user navigation -- never from rebuild()'s
     *  resolveFocusAfterRebuild() path, which writes focusedColumnIndex_ directly and calls
     *  syncFocusVisuals() on its own: an unrelated graph/timeline/macro change re-running rebuild()
     *  must never yank VoiceOver's cursor into the mixer from wherever the user actually is. */
    void grabAccessibilityFocusForFocusedColumn();

    // ---- Zones -- implemented in MixerPanelZones.cpp ------------------------------------------
    struct Zone;
    /** Sorts columnEntries_ into left / scrolling / right zone order, numbers each zone and parents
     *  every column to its zone's content. */
    void assignZones();
    Zone& zoneFor(synth::MixerZone zone) noexcept;
    juce::Component& zoneContentFor(synth::MixerZone zone) noexcept;
    std::vector<juce::String> zoneChannelIds(synth::MixerZone zone) const;
    /** Lays the zone viewports, dividers and scrolling viewport out inside `area`; returns the column height. */
    int layoutZones(juce::Rectangle<int> area, bool scrollsVertically);
    void syncVerticalScroll(juce::Viewport& source);
    void scrollToColumn(const ColumnEntry& entry);
    void publishChannelsToPane(const synth::MixerSnapshot& snapshot);
    static juce::String channelIdFor(const synth::MixerColumn& column);
    /** `anchor` (screen coordinates) places the menu at a column; empty opens it at the mouse. */
    void showChannelMenu(const juce::String& channelId, std::optional<juce::Rectangle<int>> anchor = {});
    /** "Ask Synthy about this" for a channel's menu: a strip fed by tracks asks about them; Direct, Master and a bus
     *  with no track ask about the strip by name. */
    void appendAskSynthyItem(juce::PopupMenu& menu, const juce::String& channelId);
    void wireHeaderMenus();

    // ---- View edits (pin / hide) -- implemented in MixerPanelViewEdits.cpp ---------------------
    void applyViewEdit(const std::function<void(synth::MixerViewDoc&)>& edit, bool keepSoloRestore = false);
    void refreshAfterViewChange();

    // ---- Column drag-reorder (track strips among themselves, buses among themselves) --------------
    // ---- implemented in MixerPanelColumnDrag.cpp -------------------------------------------------
    /** Reorders the snapshot's track-less columns by the view document's saved bus order. */
    void applySavedBusOrder(synth::MixerSnapshot& snapshot);
    /** True for a scrolling-zone strip/bus column of the group the active drag moves. */
    bool inActiveReorderGroup(const ColumnEntry& entry) const;
    std::vector<juce::String> mergeBusOrder(const std::vector<juce::String>& visibleBefore,
                                            const std::vector<juce::String>& visibleAfter) const;
    void wireColumnReorder(MixerColumnComponent& column, const juce::String& uuid);
    void beginColumnDrag(const juce::String& uuid, const juce::MouseEvent& e);
    void dragColumn(const juce::MouseEvent& e);
    /** True when the gesture was a drag (the header must not also treat the release as a click). */
    bool endColumnDrag();
    void commitColumnDrag();
    void cancelColumnDrag();
    void discardColumnDrag();
    void onColumnReorderFrame();
    void startColumnFramesIfNeeded();
    void placeLiftedColumns();
    float pointerXInContent(const juce::MouseEvent& e);
    /** Positions every column; a reorder in flight shifts the track strips to their animated places. */
    void placeColumns(int columnHeight, bool relayout);
    void paintColumnDragChrome(juce::Graphics& g);

    struct ColumnsContent : juce::Component {
        std::function<void(juce::Graphics&)> onPaint;
        void paint(juce::Graphics& g) override {
            if (onPaint)
                onPaint(g);
        }
    };

    struct ScrollReportingViewport : SmoothWheelViewport {
        std::function<void()> onScrolled;
        void visibleAreaChanged(const juce::Rectangle<int>&) override {
            if (onScrolled)
                onScrolled();
        }
    };

    struct ZoneDivider : juce::Component {
        void paint(juce::Graphics& g) override;
    };

    /** A pinned zone: its own viewport (so a zone wider than its cap scrolls inside itself), the content
     *  its columns live in, and the 2 px divider that sets it off from the scrolling middle. */
    struct Zone {
        ScrollReportingViewport viewport;
        ColumnsContent content;
        ZoneDivider divider;
        FadeVisibility fade{{&viewport, &divider}}; // a zone fades in when a column is pinned to it, out when empty
    };

    MixerSectionLayout sectionLayout_;
    // Declared before toolbar_ so it is destroyed after it: the toolbar's toggle button unbinds from
    // this pane in its destructor (SidePaneToggleButton: the pane must outlive the button).
    SidePane sidePane_;
    MixerPanelToolbar toolbar_;
    MixerZonesPane zonesPane_;
    std::vector<juce::Component*> topBarStops();
    std::unique_ptr<juce::Component> topBarRingProbe_; // hidden; reports the ring to test mode
    // Hidden; reports `focusedColumn` to test mode (the title of the column whose focus ring shows, empty when none),
    // so this widely included header stays free of TestModeStateSource.h.
    std::unique_ptr<juce::Component> focusedColumnProbe_;
    void fillFocusedColumnState(juce::DynamicObject& into) const;
    KeyRing topBarRing_{*this, [this] { return topBarStops(); }, KeyRing::Order::given};
    bool handleTopBarTab(const juce::KeyPress& key); // Tab enters the top bar as one group (MixerPanelKeyboard.cpp)
    // Hears every press inside the panel (a nested listener), so a click on any control in a column focuses it.
    struct ClickFocus : juce::MouseListener {
        explicit ClickFocus(MixerPanelComponent& o)
            : owner(o) {}
        void mouseDown(const juce::MouseEvent& e) override { owner.focusColumnFromClick(e); }
        void mouseUp(const juce::MouseEvent&) override { owner.modifiedHeaderPress_ = false; }
        MixerPanelComponent& owner;
    };
    ClickFocus clickFocus_{*this};
    bool keyboardAway_ = false; // the keyboard left the panel: the focused column keeps its place, not its ring
    Zone leftZone_;
    Zone rightZone_;
    synth::MixerViewDoc ownedViewDoc_ = synth::MixerViewDoc::forNewProject();
    synth::MixerViewDoc* viewDoc_ = &ownedViewDoc_;
    std::function<void(juce::PopupMenu&)> showZoneMenuHook_; // empty = show the real menu
    std::vector<juce::String> channelIds_;                   // every channel of the last rebuild, hidden ones too
    juce::String soloShownId_;                               // the channel an Alt-click is showing alone
    std::vector<juce::String> soloRestoreHidden_;            // the hidden set to bring back
    bool syncingScroll_ = false;
    juce::PropertiesFile* settings_ = nullptr; // See setSettingsStore
    bool grewHostThisDrag_ = false;
    std::array<bool, MixerSectionLayout::kSectionCount> lastHidden_{}; // detects a re-show
    ScrollReportingViewport viewport_;
    ColumnsContent content_;

    /** Shown only while there are no columns; see the ctor and rebuild(). */
    juce::Label emptyHint_;
    FadeVisibility emptyHintFade_{&emptyHint_};

    /** One empty, zero-size probe per section whose fade carries the section's open amount (1 open, 0 the strip):
     *  FadeVisibility's progress() is what every column lays its section height out from, so the shared geometry
     *  and Master slide together (onSectionGeometryChanged, MixerPanelSections.cpp). */
    std::array<juce::Component, MixerSectionLayout::kSectionCount> sectionProbes_;
    std::array<std::unique_ptr<FadeVisibility>, MixerSectionLayout::kSectionCount> sectionFades_;

    juce::AudioProcessorGraph* graph_ = nullptr;
    synth::TimelineDoc* doc_ = nullptr;
    synth::MacroSet* macros_ = nullptr;
    AppUndoManager* undoManager_ = nullptr;
    GraphEditor* graphEditor_ = nullptr;
    synth::MidiRemoteProjectDoc* midiRemoteDoc_ = nullptr; // See setMidiRemoteDoc
    AudioEngine* audioEngine_ = nullptr;
    ShortcutManager* shortcuts_ = nullptr;
    std::function<void(ColourRoute, std::unique_ptr<ColourPickerPopup>, juce::Rectangle<int>)> showColourPickerHook_;
    synth::MeterReader meterReader_ = synth::MeterReader::Mixer; // See configure()

    std::vector<std::unique_ptr<MixerColumnComponent>> stripColumns_;
    std::unique_ptr<MixerDirectColumn> directColumn_;
    std::unique_ptr<MixerMasterColumn> masterColumn_;
    // Declared after the columns, so a fade is gone before the column it drives.
    std::unique_ptr<FadeVisibility> directFade_;
    std::unique_ptr<FadeVisibility> masterFade_;

    std::vector<ColumnEntry> columnEntries_;
    int focusedColumnIndex_ = -1;
    juce::String lastFocusedStrip_;       // outlives the column focus (openAllEqs)
    std::optional<MixerRowSpan> rowSpan_; // several rows selected; rowFocus_ is one of them
    bool rowsMoved_ = false;              // a one-step row move is committing: the next rebuild glides its rows
    std::optional<MixerRowRef> rowFocus_; // set only while the focused column's rows hold the keys
    struct AddedRow {
        ColumnEntry::Kind column = ColumnEntry::Kind::Strip;
        juce::String uuid;
        MixerRowKind kind = MixerRowKind::Insert;
        int key = 0; // an insert's node id, a send's slot
    };
    std::optional<AddedRow> pendingAddedRow_;

    // Delete and undo motion: the picture of the columns taken before a removal, which channels the rebuilds added and
    // removed, and the overlay that plays them.
    struct ColumnPicture {
        juce::Image image;
        float scale = 1.0f;
        std::vector<synth::ui::ExitEnterListRow> rows;
        std::map<juce::String, std::vector<synth::TrackId>> feeders; // column key -> tracks it carried
    };
    std::vector<synth::ui::ExitEnterListRow> scrollingColumnRows() const;
    synth::ui::ExitEnterListPlan::SourceOf
    columnSources(const std::vector<juce::String>& keys,
                  const std::map<juce::String, std::vector<synth::TrackId>>& feeders) const;
    bool canAnimateColumnMotion() const { return isShowing() || columnMotionForced_; }
    void noteColumnSetChange(const std::vector<juce::String>& added, const std::vector<juce::String>& removed);
    void noteColumnSetComing(const synth::MixerSnapshot& snapshot);
    std::optional<ColumnPicture> pendingColumnPicture_;
    std::vector<juce::String> columnsAdded_, columnsRemoved_;
    std::map<std::int64_t, std::int64_t> duplicateOrigins_; // copy track id -> source track id
    std::set<juce::String> newColumns_;                     // added by the user: each grows and shrinks with its space
    bool columnSetRestored_ = false;                        // the last column-set change was an undo or redo
    bool columnInsertArmed_ = false; // an add or duplicate is under way: the rebuild's new columns grow in
    bool columnMotionForced_ = false;
    bool autoColumnFinish_ = false;      // this rebuild started the motion itself and ends it
    bool catchingUp_ = false;            // a rebuild that only catches up on edits made while hidden
    std::int64_t replaceCountSeen_ = -1; // the doc's replace count at the last rebuild: a move means a load
    synth::ui::ExitEnterListMotion columnMotion_{*this};

    ReorderDragAnimator columnReorder_;
    ReorderFramePump columnFrames_{*this};
    ReorderCancelKey columnCancelKey_;
    /// Keeps the viewport scrolling while a column is held at its left or right edge (the zone is wider than a list's:
    /// a column is a broad target).
    std::unique_ptr<viewport_drag_scroll::ViewportDragFollower> makeColumnFollower();
    std::unique_ptr<viewport_drag_scroll::ViewportDragFollower> columnFollower_; // made in the constructor
    std::vector<juce::String> reorderUuids_;         // animator keys -> strip uuids, at press time
    std::vector<juce::String> busUuidsInOrder_;      // every track-less strip/bus uuid (hidden too), in shown order
    bool reorderingBuses_ = false;                   // the active drag moves track-less columns
    bool reorderingAll_ = false;                     // the glide moves every scrolling strip, of both groups
    std::vector<synth::TrackId> reorderFirstTracks_; // animator keys -> first feeding track
    juce::String liftedUuid_;                        // the column drawn lifted (dragged, then settling)
    unsigned columnGenerationSeen_ = 0;
    float lastDraggedStart_ = 0.0f;
    int lastScrollX_ = 0;
    bool columnDragCancelled_ = false; // Esc pressed in this gesture: the release must not click
    bool committingColumnDrag_ = false;

    juce::AudioProcessorGraph::NodeID midiLearnArmedNodeId_;     // Invalid = nothing armed
    juce::AudioProcessorGraph::NodeID midiLearnArmedSoloNodeId_; // Invalid = nothing armed

    /** juce::Time::getMillisecondCounterHiRes() as of the last refreshMeters() call, or 0.0
     *  before the first one -- lets refreshMeters() measure real elapsed time for the ballistics
     *  rather than assuming a fixed 100 ms step. */
    double lastMeterRefreshMs_ = 0.0;
    // Backs getRefreshMetersCallCountForTest() -- test-only, never read in
    // production.
    int refreshMetersCallCount_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerPanelComponent)
};

} // namespace synth::ui
