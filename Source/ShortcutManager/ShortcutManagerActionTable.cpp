// Concern: ShortcutManager's rebindable-action table -- the rows (id + category) behind
// getActionIds(). Kept out of ShortcutManager.h so adding an action does not recompile every file
// that includes that header.
#include "ShortcutManager.h"
#include "ShortcutManager/SnapNoteValueActions.h"
#include <algorithm>
#include <string_view>

namespace {

// Render to audio track (Shift+Cmd+R) and Make section (Shift+Cmd+J) sit after the linked-duplicate row;
// TimelineClipLaneArea resolves it.
template <class Entry>
void spliceRenderRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(), [](const Entry& row) {
        return std::string_view(row.id) == "timelineClipDuplicateLinked";
    });
    rows.insert(at + 1, {Entry{"timelineRenderToAudioTrack", ShortcutCategory::Timeline},
                         Entry{"timelineClipReverse", ShortcutCategory::Timeline},
                         Entry{"timelineClipNormalize", ShortcutCategory::Timeline},
                         Entry{"timelineClipNormalizeTo", ShortcutCategory::Timeline},
                         Entry{"timelineClipKeepSelection", ShortcutCategory::Timeline},
                         Entry{"timelineMakeSection", ShortcutCategory::Timeline}}); // Shift+Cmd+J, with a live range
}

// An audio clip's fades and gain by key (the handles on the clip are the mouse side), after Move Clip Later.
template <class Entry>
void spliceClipLevelRows(std::vector<Entry>& rows) {
    std::vector<Entry> levelRows;
    for (const char* id : {"timelineClipFadeInShorter", "timelineClipFadeInLonger", "timelineClipFadeOutLonger",
                           "timelineClipFadeOutShorter", "timelineClipGainUp", "timelineClipGainDown",
                           "timelineClipFadeInCurveUp", "timelineClipFadeInCurveDown", "timelineClipFadeOutCurveUp",
                           "timelineClipFadeOutCurveDown", "timelineClipPitchUp", "timelineClipPitchDown"})
        levelRows.push_back({id, ShortcutCategory::Timeline});
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "timelineClipMoveLater"; });
    rows.insert(at + 1, levelRows.begin(), levelRows.end());
}

// The grid commands follow the other Timeline rows: the straight values, the triplet and dotted ones, then the cycle.
template <class Entry>
void spliceSnapRows(std::vector<Entry>& rows) {
    std::vector<Entry> snapRows;
    for (const char* id : {"snapSetWhole", "snapSetHalf", "snapSetQuarter", "snapSetEighth", "snapSetSixteenth",
                           "snapSetThirtySecond", "snapSetSixtyFourth", "snapSetHundredTwentyEighth"})
        snapRows.push_back({id, ShortcutCategory::Timeline});
    for (const auto& action : snapNoteValueActions())
        snapRows.push_back({action.actionId, ShortcutCategory::Timeline});
    snapRows.push_back({"snapCyclePrev", ShortcutCategory::Timeline});
    snapRows.push_back({"snapCycleNext", ShortcutCategory::Timeline});
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "pianoRollNudgeLeft"; });
    rows.insert(at, snapRows.begin(), snapRows.end());
}

// A drum's own length: shorter and longer by a step, then by a bar, right after Play clip in the Drum Machine section.
template <class Entry>
void spliceDrumRowLengthRows(std::vector<Entry>& rows) {
    std::vector<Entry> lengthRows;
    for (const char* id :
         {"drumMachineRowShorter", "drumMachineRowLonger", "drumMachineRowShorterBar", "drumMachineRowLongerBar",
          "drumMachineCarryRight", "drumMachineCarryLeft", "drumMachineSelectLeft", "drumMachineSelectRight",
          "drumMachineSelectUp", "drumMachineSelectDown"})
        lengthRows.push_back({id, ShortcutCategory::DrumMachine});
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "drumMachinePlayClip"; });
    rows.insert(at + 1, lengthRows.begin(), lengthRows.end());
}

// Group tracks into a folder row and dissolve it (Cmd+G / Cmd+Shift+G), filed right after Paste Tracks.
template <class Entry>
void spliceFolderRows(std::vector<Entry>& rows) {
    const std::vector<Entry> folderRows{{"timelineGroupTracks", ShortcutCategory::Timeline},
                                        {"timelineUngroupFolder", ShortcutCategory::Timeline},
                                        {"timelineFreezeTrack", ShortcutCategory::Timeline}};
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "timelinePasteTracks"; });
    rows.insert(at + 1, folderRows.begin(), folderRows.end());
}

// Take lanes: show them, move between them, swipe a bar into the composite, keep it. Filed after the folder rows.
template <class Entry>
void spliceTakeRows(std::vector<Entry>& rows) {
    const std::vector<Entry> takeRows{{"timelineToggleTakeLanes", ShortcutCategory::Timeline},
                                      {"timelineTakeLaneUp", ShortcutCategory::Timeline},
                                      {"timelineTakeLaneDown", ShortcutCategory::Timeline},
                                      {"timelineSoloTake", ShortcutCategory::Timeline},
                                      {"timelineMakeSound", ShortcutCategory::Timeline},
                                      {"timelineCompBar", ShortcutCategory::Timeline},
                                      {"timelineKeepComposite", ShortcutCategory::Timeline},
                                      {"timelineInsertTakeLane", ShortcutCategory::Timeline}};
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "timelineUngroupFolder"; });
    rows.insert(at + 1, takeRows.begin(), takeRows.end());
}

// Cuts the selected clips (every clip the playhead is inside when none is selected) at the playhead (Opt+X), filed
// right after the linked duplicate.
template <class Entry>
void spliceSplitAtPlayheadRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(), [](const Entry& row) {
        return std::string_view(row.id) == "timelineClipDuplicateLinked";
    });
    rows.insert(at + 1, Entry{"timelineSplitAtPlayhead", ShortcutCategory::Timeline});
}

// The four fit-the-view keys (Z, Shift+Z, Alt+Z, Alt+Shift+Z), filed right after the split at playhead row.
template <class Entry>
void spliceZoomFitRows(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(), [](const Entry& row) {
        return std::string_view(row.id) == "timelineSplitAtPlayhead";
    });
    const std::vector<Entry> zoomRows = {Entry{"timelineZoomToSelection", ShortcutCategory::Timeline},
                                         Entry{"timelineZoomToSong", ShortcutCategory::Timeline},
                                         Entry{"timelineZoomToLoop", ShortcutCategory::Timeline},
                                         Entry{"timelineZoomPrevious", ShortcutCategory::Timeline}};
    rows.insert(at + 1, zoomRows.begin(), zoomRows.end());
}

template <class Entry>
void spliceTimelineRows(std::vector<Entry>& rows) {
    spliceSnapRows(rows);
    spliceFolderRows(rows);
    spliceTakeRows(rows);
    spliceRenderRow(rows);
    spliceClipLevelRows(rows);
    spliceDrumRowLengthRows(rows);
    spliceSplitAtPlayheadRow(rows);
    spliceZoomFitRows(rows);
}

// The positional dock keys sit right before the per-view show actions they replace as the digit owners: show the tab
// at a place of the tab order (default Cmd+1/2/3, so a reorder re-keys them), focus the main view (Cmd+0), and swap
// the tab at a place into the main area (default Opt+Cmd+1..3), and detach the view in the main area (unbound).
template <class Entry>
void spliceDockKeyRows(std::vector<Entry>& rows) {
    std::vector<Entry> dockRows;
    for (const char* id : {"showDockTab1", "showDockTab2", "showDockTab3", "focusMainView", "swapDockTab1ToMain",
                           "swapDockTab2ToMain", "swapDockTab3ToMain", "detachMainView"})
        dockRows.push_back({id, ShortcutCategory::General});
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "toggleTimelinePanel"; });
    rows.insert(at, dockRows.begin(), dockRows.end());
}

// Set Song Key, Metronome Options and the four punch rows follow Return to Start, the last of the transport verbs;
// Show / Hide Tempo Lane follows the tempo change editor.
template <class Entry>
void spliceSongKeyRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "transportReturnToStart"; });
    const std::vector<Entry> added = {Entry{"setSongKey", ShortcutCategory::General},
                                      Entry{"transportMetronomeOptions", ShortcutCategory::General},
                                      Entry{"transportTogglePunch", ShortcutCategory::General},
                                      Entry{"transportPunchToLoop", ShortcutCategory::General},
                                      Entry{"transportPunchToSelection", ShortcutCategory::General},
                                      Entry{"transportClearPunch", ShortcutCategory::General},
                                      Entry{"transportTapTempo", ShortcutCategory::General},
                                      Entry{"transportCycleTimeDisplay", ShortcutCategory::General}};
    rows.insert(at + 1, added.begin(), added.end());
    rows.insert(
        std::find_if(rows.begin(), rows.end(),
                     [](const Entry& row) { return std::string_view(row.id) == "transportEditTempoAtPlayhead"; }) +
            1,
        Entry{"transportToggleTempoLane", ShortcutCategory::General});
}

// Toggle Knowledge follows Toggle AI Panel: both belong to the assistant.
template <class Entry>
void spliceKnowledgeRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "toggleAiPanel"; });
    rows.insert(at + 1, Entry{"toggleKnowledge", ShortcutCategory::General});
}

// Show Undo History follows Redo, the key it shares.
template <class Entry>
void spliceUndoHistoryRow(std::vector<Entry>& rows) {
    const auto at =
        std::find_if(rows.begin(), rows.end(), [](const Entry& row) { return std::string_view(row.id) == "redo"; });
    rows.insert(at + 1, Entry{"toggleUndoHistory", ShortcutCategory::General});
}

// The two template actions follow New Patch, the other way a project starts.
template <class Entry>
void spliceTemplateRows(std::vector<Entry>& rows) {
    const auto at =
        std::find_if(rows.begin(), rows.end(), [](const Entry& row) { return std::string_view(row.id) == "newPatch"; });
    rows.insert(at + 1, {Entry{"newFromTemplate", ShortcutCategory::General},
                         Entry{"saveProjectAsTemplate", ShortcutCategory::General}});
}

// Focus Transport Bar follows Focus Timeline: the same "open it, then go there" key, one step further.
template <class Entry>
void spliceFocusTransportRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "focusTimeline"; });
    rows.insert(at + 1, Entry{"focusTransportBar", ShortcutCategory::General});
}

// The focused column's own keys follow Open Mixer EQ: its EQ bypass, colour picker, pan, hiding it and its fader nudge.
template <class Entry>
void spliceMixerColumnRows(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "mixerOpenEq"; });
    std::vector<Entry> columnRows;
    for (const char* id :
         {"mixerToggleEqBypass", "mixerOpenColour", "mixerPanLeft", "mixerPanRight", "mixerToggleChannelHidden",
          "mixerToggleChannelLink", "mixerNudgeFaderUp", "mixerNudgeFaderDown"})
        columnRows.push_back({id, ShortcutCategory::Mixer});
    rows.insert(at + 1, columnRows.begin(), columnRows.end());
}

// Search Everything (the command palette) follows Send Feedback, the last of the General app verbs.
template <class Entry>
void spliceCommandPaletteRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "openFeedback"; });
    rows.insert(at + 1, Entry{"openCommandPalette", ShortcutCategory::General});
}

// The Parametric EQ curve's keys, consulted by EQCurveComponent::keyPressed only. Appended last so the
// category stays contiguous at the end of the table.
template <class Entry>
void appendEqRows(std::vector<Entry>& rows) {
    for (const char* id : {"eqSelectPrev", "eqSelectNext", "eqMoveLeft", "eqMoveRight", "eqMoveUp", "eqMoveDown",
                           "eqWidthUp", "eqWidthDown", "eqSolo", "eqTypeMenu", "eqAddBand", "eqRemoveBand",
                           "eqDuplicateBand", "allEqsPrevious", "allEqsNext"})
        rows.push_back(Entry{id, ShortcutCategory::EQ});
}

// Track Header -- keys read only while a track's header row holds focus (TimelineTrackHeaderComponent); last section.
template <class Entry>
void spliceTrackHeaderRow(std::vector<Entry>& rows) {
    rows.push_back(Entry{"trackHeaderTogglePoly", ShortcutCategory::TrackHeader});
}

// Sampler Map -- keys read only while the Sampler's instrument map window holds focus (SamplerMapBlocks).
template <class Entry>
void spliceSamplerMapRow(std::vector<Entry>& rows) {
    rows.push_back(Entry{"samplerMapPlaySelected", ShortcutCategory::SamplerMap});
}

// The Edit Layout keys of a lane card (move by slot, nudge, reset), filed right after the other LayoutEditor rows.
template <class Entry>
void spliceLaneRows(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(), [](const Entry& row) {
        return std::string_view(row.id) == "layoutEditorRemoveControl";
    });
    std::vector<Entry> lane;
    for (const char* id : {"layoutEditorLanePrevSlot", "layoutEditorLaneNextSlot", "layoutEditorLaneSlotUp",
                           "layoutEditorLaneSlotDown", "layoutEditorLaneNudgeLeft", "layoutEditorLaneNudgeRight",
                           "layoutEditorLaneNudgeUp", "layoutEditorLaneNudgeDown", "layoutEditorLaneNudgeReset"})
        lane.push_back(Entry{id, ShortcutCategory::LayoutEditor});
    rows.insert(at + 1, lane.begin(), lane.end());
}

// AI Panel -- keys read only while keyboard focus is inside the AI panel (AIChatComponent).
template <class Entry>
void appendAIChatRows(std::vector<Entry>& rows) {
    for (const char* id :
         {"aiNewChat", "aiHistory", "aiExportChat", "aiAskAboutSelection", "aiPoint", "aiEditLastMessage"})
        rows.push_back(Entry{id, ShortcutCategory::AIChat});
}

// Shape Editor -- the tool keys read only by the shape window (ShapeToolKeys); last section.
template <class Entry>
void appendShapeEditorRows(std::vector<Entry>& rows) {
    for (const char* id :
         {"shapeEditorToolSelect", "shapeEditorToolFree", "shapeEditorToolLine", "shapeEditorToolSine",
          "shapeEditorToolTriangle", "shapeEditorToolSaw", "shapeEditorToolSquare", "shapeEditorToolSteps"})
        rows.push_back(Entry{id, ShortcutCategory::ShapeEditor});
}

// Open Card Editor follows Enter Card, the other key that goes into the selected card. A command, so the command
// palette lists it; CanvasCardKeyboard keeps it to the canvas.
template <class Entry>
void spliceCardEditorRow(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(),
                                 [](const Entry& row) { return std::string_view(row.id) == "canvasEnterCard"; });
    rows.insert(at + 1,
                {Entry{"cardOpenEditor", ShortcutCategory::Graph}, Entry{"cardTogglePolarity", ShortcutCategory::Graph},
                 Entry{"cardTogglePolarityY", ShortcutCategory::Graph}});
}

// The Functions chip's menu key and its six verbs, filed right after the Groove row.
template <class Entry>
void splicePianoRollFunctionRows(std::vector<Entry>& rows) {
    const auto at = std::find_if(rows.begin(), rows.end(), [](const Entry& row) {
        return std::string_view(row.id) == "pianoRollQuantiseGroove";
    });
    const std::vector<Entry> added = {Entry{"pianoRollMidiFunctions", ShortcutCategory::PianoRoll},
                                      Entry{"pianoRollLegato", ShortcutCategory::PianoRoll},
                                      Entry{"pianoRollFixedLength", ShortcutCategory::PianoRoll},
                                      Entry{"pianoRollDeleteOverlaps", ShortcutCategory::PianoRoll},
                                      Entry{"pianoRollDeleteDuplicates", ShortcutCategory::PianoRoll},
                                      Entry{"pianoRollVelocityUp", ShortcutCategory::PianoRoll},
                                      Entry{"pianoRollVelocityDown", ShortcutCategory::PianoRoll}};
    rows.insert(at + 1, added.begin(), added.end());
}

// Layout Editor -- the card layout editor's list and the on-card nudge keys, while one is open.
template <class Entry>
void appendLayoutEditorRows(std::vector<Entry>& rows) {
    for (const char* id :
         {"layoutEditorToggleShown", "layoutEditorMoveUp", "layoutEditorMoveDown", "layoutEditorRename",
          "layoutEditorNudgeLeft", "layoutEditorNudgeRight", "layoutEditorNudgeUp", "layoutEditorNudgeDown",
          "layoutEditorNudgeLeftBig", "layoutEditorNudgeRightBig", "layoutEditorNudgeUpBig", "layoutEditorNudgeDownBig",
          "layoutEditorRemoveControl"})
        rows.push_back(Entry{id, ShortcutCategory::LayoutEditor});
}

template <class Entry>
void spliceRows(std::vector<Entry>& rows) {
    appendLayoutEditorRows(rows);
    spliceCommandPaletteRow(rows);
    spliceFocusTransportRow(rows);
    spliceMixerColumnRows(rows);
    spliceTimelineRows(rows);
    splicePianoRollFunctionRows(rows);
    spliceDockKeyRows(rows);
    spliceSongKeyRow(rows);
    spliceKnowledgeRow(rows);
    appendEqRows(rows);
    spliceTrackHeaderRow(rows);
    spliceSamplerMapRow(rows);
    spliceLaneRows(rows);
    appendAIChatRows(rows);
    appendShapeEditorRows(rows);
    spliceCardEditorRow(rows);
    spliceUndoHistoryRow(rows);
    spliceTemplateRows(rows);
}

} // namespace

/** One row per rebindable action: the persisted id, and the category that decides both its
 *  Settings section and its conflict scope. THE source of truth for both the id list and the
 *  categories.
 *
 *  ORDER IS LOAD-BEARING, twice over. It is getActionIds()' order, which ShortcutsSettingsTab
 *  indexes its rows by (and ShortcutsSettingsTabTests pins row i to ids[i]), and the categories
 *  must therefore stay CONTIGUOUS -- the tab draws one section header per run of same-category
 *  rows, so an id filed out of place would split its section in two. */
const std::vector<ShortcutManager::ActionEntry>& ShortcutManager::getActionTable() {
    static const std::vector<ActionEntry> table = [] {
        std::vector<ActionEntry> rows{
            {"openSettings", ShortcutCategory::General},
            {"savePreset", ShortcutCategory::General},
            {"saveProjectAs", ShortcutCategory::General},
            {"exportAudio", ShortcutCategory::General},
            {"exportPatchOnly", ShortcutCategory::General},
            {"importMidi", ShortcutCategory::General},
            {"openProject", ShortcutCategory::General},
            {"newPatch", ShortcutCategory::General},
            {"undo", ShortcutCategory::General},
            {"redo", ShortcutCategory::General},
            {"toggleModMatrix", ShortcutCategory::General},
            {"toggleMinimap", ShortcutCategory::General},
            {"toggleAiPanel", ShortcutCategory::General},
            {"toggleLibrary", ShortcutCategory::General},
            {"toggleSoundBrowser", ShortcutCategory::General},
            {"toggleBottomPanel", ShortcutCategory::General}, // the one bottom-dock open/close; rows below show or swap
            {"toggleTimelinePanel", ShortcutCategory::General},
            {"toggleMixerPanel", ShortcutCategory::General},
            {"toggleMidiRemotePanel", ShortcutCategory::General},
            {"showCanvas", ShortcutCategory::General},
            {"swapTimelineToMain", ShortcutCategory::General},
            {"swapMixerToMain", ShortcutCategory::General},
            {"swapMidiRemoteToMain", ShortcutCategory::General},
            {"swapCanvasToMain", ShortcutCategory::General},
            {"toggleSidePane", ShortcutCategory::General},
            {"selectAllModules", ShortcutCategory::General},
            {"copySelection", ShortcutCategory::General},
            {"pasteSelection", ShortcutCategory::General},
            {"pasteGrowSection", ShortcutCategory::General},
            {"duplicateSelection", ShortcutCategory::General},
            {"cutSelection", ShortcutCategory::General},
            {"repeatSelection", ShortcutCategory::General},
            {"togglePlayback", ShortcutCategory::General},
            {"zoomInHorizontal", ShortcutCategory::General},
            {"zoomOutHorizontal", ShortcutCategory::General},
            {"zoomInVertical", ShortcutCategory::General},
            {"zoomOutVertical", ShortcutCategory::General},
            {"pointEditorZoomFit", ShortcutCategory::General},
            {"focusNextRegion", ShortcutCategory::General},
            {"focusPrevRegion", ShortcutCategory::General},
            {"focusTimeline", ShortcutCategory::General},
            {"focusLibrary", ShortcutCategory::General},
            {"focusLibrarySearch", ShortcutCategory::General},
            {"openContextMenu", ShortcutCategory::General},
            {"recolourFocusedItem", ShortcutCategory::General},
            {"soundPreviewToggle", ShortcutCategory::General},
            {"openAddTrackMenu", ShortcutCategory::General},
            {"openFeedback", ShortcutCategory::General},
            // Transport verbs (midi-remote.md#action-targets): UNBOUND by default; transportTogglePlayStop is an alias.
            {"transportPlay", ShortcutCategory::General},
            {"transportStop", ShortcutCategory::General},
            {"transportToggleLoop", ShortcutCategory::General},
            {"transportRecord", ShortcutCategory::General},
            {"transportToggleMetronome", ShortcutCategory::General},
            {"transportReturnToStart", ShortcutCategory::General},
            // Cursor moves, loop and marker jumps and selection stepping, all unbound by default.
            {"transportNudgeBackBeat", ShortcutCategory::General},
            {"transportNudgeForwardBeat", ShortcutCategory::General},
            {"transportNudgeBackBar", ShortcutCategory::General},
            {"transportNudgeForwardBar", ShortcutCategory::General},
            {"transportJumpToLoopStart", ShortcutCategory::General},
            {"transportJumpToLoopEnd", ShortcutCategory::General},
            {"transportJumpToNextMarker", ShortcutCategory::General},
            {"transportJumpToPreviousMarker", ShortcutCategory::General},
            {"transportEditTempoAtPlayhead", ShortcutCategory::General},
            {"selectNextModule", ShortcutCategory::General},
            {"selectPreviousModule", ShortcutCategory::General},
            {"selectNextTrack", ShortcutCategory::General},
            {"selectPreviousTrack", ShortcutCategory::General},
            // Graph — the verbs that mean nothing on any other surface.
            {"autoArrange", ShortcutCategory::Graph},
            {"saveSnippet", ShortcutCategory::Graph},
            {"groupSelection", ShortcutCategory::Graph},
            {"ungroupSelection", ShortcutCategory::Graph},
            {"collapseMacro", ShortcutCategory::Graph},
            {"foldAndPackMacros", ShortcutCategory::Graph},
            {"locateMaster", ShortcutCategory::Graph},
            {"renameSelectedModule", ShortcutCategory::Graph},
            {"renameSelectedModuleAlt", ShortcutCategory::Graph},
            {"replaceSelectedModule", ShortcutCategory::Graph},
            // The canvas's card keys -- consulted by CanvasCardKeyboard::keyPressed only.
            {"canvasSelectCardLeft", ShortcutCategory::Graph},
            {"canvasSelectCardRight", ShortcutCategory::Graph},
            {"canvasSelectCardUp", ShortcutCategory::Graph},
            {"canvasSelectCardDown", ShortcutCategory::Graph},
            {"canvasMoveCardLeft", ShortcutCategory::Graph},
            {"canvasMoveCardRight", ShortcutCategory::Graph},
            {"canvasMoveCardUp", ShortcutCategory::Graph},
            {"canvasMoveCardDown", ShortcutCategory::Graph},
            {"canvasEnterCard", ShortcutCategory::Graph},
            // Timeline — the panel's own keys (TimelinePanelComponent / TimelineClipLaneArea) plus the grid commands.
            {"timelineSnapToggle", ShortcutCategory::Timeline},
            {"timelineLoopSelection", ShortcutCategory::Timeline},
            {"timelineFollowPlayheadToggle", ShortcutCategory::Timeline},
            {"timelineFollowModeCycle", ShortcutCategory::Timeline},
            {"timelineGlideBack", ShortcutCategory::Timeline},
            {"timelineGlideForward", ShortcutCategory::Timeline},
            {"timelineToolSelect", ShortcutCategory::Timeline},
            {"timelineToolRange", ShortcutCategory::Timeline},
            {"timelineToolSplit", ShortcutCategory::Timeline},
            {"timelineToolGlue", ShortcutCategory::Timeline},
            {"timelineToolErase", ShortcutCategory::Timeline},
            {"timelineToolMute", ShortcutCategory::Timeline},
            {"timelineToolDraw", ShortcutCategory::Timeline},
            {"timelineShapeFree", ShortcutCategory::Timeline},
            {"timelineShapeLine", ShortcutCategory::Timeline},
            {"timelineShapeSine", ShortcutCategory::Timeline},
            {"timelineShapeTriangle", ShortcutCategory::Timeline},
            {"timelineShapeSaw", ShortcutCategory::Timeline},
            {"timelineShapeSquare", ShortcutCategory::Timeline},
            {"timelineShapeNoise", ShortcutCategory::Timeline},
            {"timelineShapeMenu", ShortcutCategory::Timeline},
            {"timelineJumpToLocator1", ShortcutCategory::Timeline},
            {"timelineJumpToLocator2", ShortcutCategory::Timeline},
            {"timelineMuteFocusedTrack", ShortcutCategory::Timeline},
            {"timelineSoloFocusedTrack", ShortcutCategory::Timeline},
            {"timelineArmFocusedTrack", ShortcutCategory::Timeline},
            {"timelineMonitorFocusedTrack", ShortcutCategory::Timeline},
            {"timelineToggleTrackAutomation", ShortcutCategory::Timeline}, // folds the focused row's lanes (bare A)
            {"timelineIncreaseTrackHeight", ShortcutCategory::Timeline},
            {"timelineDecreaseTrackHeight", ShortcutCategory::Timeline},
            {"timelineResetTrackHeight", ShortcutCategory::Timeline},
            // Duplicate / copy / paste from a track row (Cmd+D / Cmd+C / Cmd+V, the General actions' chords).
            {"timelineDuplicateFocusedTrack", ShortcutCategory::Timeline},
            {"timelineCopyFocusedTracks", ShortcutCategory::Timeline},
            {"timelineSelectAllTracks", ShortcutCategory::Timeline},
            {"timelinePasteTracks", ShortcutCategory::Timeline},
            // Shows the focused track's module on the canvas, and opens or closes an instrument's window (Ctrl+E).
            {"timelineShowFocusedTrackModule", ShortcutCategory::Timeline},
            // Opens or closes the focused plugin track's own window (Ctrl+Cmd+E; Ctrl+Alt+E off the Mac).
            {"timelineToggleFocusedTrackPluginWindow", ShortcutCategory::Timeline},
            {"timelineClipPrevious", ShortcutCategory::Timeline},
            {"timelineClipNext", ShortcutCategory::Timeline},
            {"timelineClipAbove", ShortcutCategory::Timeline},
            {"timelineClipBelow", ShortcutCategory::Timeline},
            {"timelineClipOpen", ShortcutCategory::Timeline},
            {"timelineClipMoveEarlier", ShortcutCategory::Timeline},
            {"timelineClipMoveLater", ShortcutCategory::Timeline},
            // Linked copies of the selected clips (Shift+Cmd+D), resolved by TimelineClipLaneArea.
            {"timelineClipDuplicateLinked", ShortcutCategory::Timeline},
            // The focused track row, or automation lane within its track, up or down (Alt+Up / Down).
            {"timelineMoveLaneUp", ShortcutCategory::Timeline},
            {"timelineMoveLaneDown", ShortcutCategory::Timeline},
            // Deletes the focused track, after a question that can be turned off (Backspace or Delete).
            {"timelineDeleteFocusedTrack", ShortcutCategory::Timeline},
            // Piano roll — consulted by PianoRollComponent::keyPressed only.
            {"pianoRollNudgeLeft", ShortcutCategory::PianoRoll},
            {"pianoRollNudgeRight", ShortcutCategory::PianoRoll},
            {"pianoRollTransposeUp", ShortcutCategory::PianoRoll},
            {"pianoRollTransposeDown", ShortcutCategory::PianoRoll},
            {"pianoRollTransposeOctaveUp", ShortcutCategory::PianoRoll},
            {"pianoRollTransposeOctaveDown", ShortcutCategory::PianoRoll},
            {"pianoRollNavPrevNote", ShortcutCategory::PianoRoll},
            {"pianoRollNavNextNote", ShortcutCategory::PianoRoll},
            {"pianoRollQuantise", ShortcutCategory::PianoRoll},
            {"pianoRollQuantiseLength", ShortcutCategory::PianoRoll},
            {"pianoRollQuantisePitches", ShortcutCategory::PianoRoll},
            {"pianoRollQuantiseGroove", ShortcutCategory::PianoRoll},
            {"pianoRollToggleScalePanel", ShortcutCategory::PianoRoll},
            {"pianoRollToggleVelocityLane", ShortcutCategory::PianoRoll},
            {"pianoRollNextLane", ShortcutCategory::PianoRoll},
            {"pianoRollToggleScaleFilter", ShortcutCategory::PianoRoll},
            // Drum machine -- consulted by DrumMachineComponent::keyPressed only.
            {"drumMachineToggleHit", ShortcutCategory::DrumMachine},
            {"drumMachineToggleAccent", ShortcutCategory::DrumMachine},
            {"drumMachineLouder", ShortcutCategory::DrumMachine},
            {"drumMachineSofter", ShortcutCategory::DrumMachine},
            {"drumMachinePlayClip", ShortcutCategory::DrumMachine},
            // Mixer -- consulted by MixerPanelComponent::keyPressed only.
            {"mixerToggleInserts", ShortcutCategory::Mixer},
            {"mixerToggleSends", ShortcutCategory::Mixer},
            {"mixerToggleEq", ShortcutCategory::Mixer},
            {"mixerResetLoudness", ShortcutCategory::Mixer},
            {"mixerEnterRows", ShortcutCategory::Mixer},
            {"mixerOpenEq", ShortcutCategory::Mixer},
            {"mixerToggleRowBypass", ShortcutCategory::Mixer},
            {"mixerMoveRowUp", ShortcutCategory::Mixer},
            {"mixerMoveRowDown", ShortcutCategory::Mixer},
            {"mixerFocusTopBar", ShortcutCategory::Mixer},
        };
        spliceRows(rows);
        return rows;
    }();
    return table;
}
