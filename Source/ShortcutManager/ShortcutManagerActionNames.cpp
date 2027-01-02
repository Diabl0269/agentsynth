// Concern: ShortcutManager::getActionDescription's action-id -> display-name table. Split out of
// ShortcutManager.h purely to keep that header under the 1,000-line cap
// (scripts/file-size-baseline.txt) as new actions are added -- see the header's own doc comment
// on the declaration.
#include "ShortcutManager.h"
#include "ShortcutManager/SnapNoteValueActions.h"

namespace {

// The transport family, and the selection-stepping actions, split out of getActionDescription to keep
// that function under the function-size cap. Empty when `actionId` is not one of them.
juce::String transportAndSelectionActionName(const juce::String& actionId) {
    // The transport family (docs/control/midi-remote.md#action-targets). "Play"/"Stop" name the direction
    // outright; the alias reuses togglePlayback's "Play / Stop" verbatim since it IS togglePlayback's
    // command (see AppCommands::getCommandForAction) and must read as the same action, not a rival
    // one. The label sorts next to "Play" and "Stop" in the MIDI Remote action picker.
    if (actionId == "transportPlay")
        return "Play";
    if (actionId == "transportStop")
        return "Stop";
    if (actionId == "transportTogglePlayStop")
        return "Play / Stop";
    if (actionId == "transportToggleLoop")
        return "Toggle Looping";
    if (actionId == "transportRecord")
        return "Record";
    if (actionId == "transportToggleMetronome")
        return "Toggle Metronome";
    if (actionId == "transportReturnToStart")
        return "Return to Start";
    if (actionId == "setSongKey")
        return "Set Song Key";
    if (actionId == "transportMetronomeOptions")
        return "Metronome Options";
    if (actionId == "transportTogglePunch")
        return "Toggle Punch In/Out";
    if (actionId == "transportPunchToLoop")
        return "Set Punch Range to Loop";
    if (actionId == "transportPunchToSelection")
        return "Set Punch Range to Selection";
    if (actionId == "transportClearPunch")
        return "Clear Punch Range";
    if (actionId == "transportTapTempo")
        return "Tap Tempo";
    if (actionId == "transportCycleTimeDisplay")
        return "Cycle Time Display";
    // Cursor moves and loop-locator jumps.
    if (actionId == "transportNudgeBackBeat")
        return "Move Cursor Back (Beat)";
    if (actionId == "transportNudgeForwardBeat")
        return "Move Cursor Forward (Beat)";
    if (actionId == "transportNudgeBackBar")
        return "Move Cursor Back (Bar)";
    if (actionId == "transportNudgeForwardBar")
        return "Move Cursor Forward (Bar)";
    if (actionId == "transportJumpToLoopStart")
        return "Jump to Loop Start";
    if (actionId == "transportJumpToLoopEnd")
        return "Jump to Loop End";
    if (actionId == "transportEditTempoAtPlayhead")
        return "Tempo / Time Signature Change at Playhead";
    if (actionId == "transportToggleTempoLane")
        return "Show / Hide Tempo Lane";
    // Jump to the next/previous timeline marker relative to the current position.
    if (actionId == "transportJumpToNextMarker")
        return "Jump to Next Marker";
    if (actionId == "transportJumpToPreviousMarker")
        return "Jump to Previous Marker";
    // Hold-to-glide cursor moves (Timeline category).
    if (actionId == "timelineGlideBack")
        return "Glide Cursor Back (Hold)";
    if (actionId == "timelineGlideForward")
        return "Glide Cursor Forward (Hold)";
    // Selection stepping.
    if (actionId == "selectNextModule")
        return "Select Next Module";
    if (actionId == "selectPreviousModule")
        return "Select Previous Module";
    if (actionId == "selectNextTrack")
        return "Select Next Track";
    if (actionId == "selectPreviousTrack")
        return "Select Previous Track";
    return {};
}

// The Drum Machine category, split out of getActionDescription to keep that function under the function-size
// cap. Empty when `actionId` is not a Drum Machine action.
juce::String drumMachineActionName(const juce::String& actionId) {
    if (actionId == "drumMachineToggleHit")
        return "Toggle Hit at Focused Step";
    if (actionId == "drumMachineToggleAccent")
        return "Toggle Accent at Focused Step";
    if (actionId == "drumMachineLouder")
        return "Make Focused Hit Louder";
    if (actionId == "drumMachineSofter")
        return "Make Focused Hit Softer";
    if (actionId == "drumMachineCarryRight")
        return "Carry the Focused Cell's Hit Right";
    if (actionId == "drumMachineCarryLeft")
        return "Carry the Focused Cell's Hit Left";
    if (actionId == "drumMachineSelectLeft")
        return "Extend Step Selection Left";
    if (actionId == "drumMachineSelectRight")
        return "Extend Step Selection Right";
    if (actionId == "drumMachineSelectUp")
        return "Extend Step Selection Up";
    if (actionId == "drumMachineSelectDown")
        return "Extend Step Selection Down";
    if (actionId == "drumMachinePlayClip")
        return "Play or Stop the Clip";
    if (actionId == "drumMachineRowShorter")
        return "Shorten Focused Drum by a Step";
    if (actionId == "drumMachineRowLonger")
        return "Lengthen Focused Drum by a Step";
    if (actionId == "drumMachineRowShorterBar")
        return "Shorten Focused Drum by a Bar";
    if (actionId == "drumMachineRowLongerBar")
        return "Lengthen Focused Drum by a Bar";
    return {};
}

// The EQ category: the Parametric EQ curve's keys. Empty when `actionId` is not an EQ action.
juce::String eqActionName(const juce::String& actionId) {
    if (actionId == "allEqsPrevious")
        return "Edit Previous EQ";
    if (actionId == "allEqsNext")
        return "Edit Next EQ";
    if (actionId == "eqSelectPrev")
        return "Select Previous EQ Band";
    if (actionId == "eqSelectNext")
        return "Select Next EQ Band";
    if (actionId == "eqMoveLeft")
        return "Move EQ Band Down in Frequency";
    if (actionId == "eqMoveRight")
        return "Move EQ Band Up in Frequency";
    if (actionId == "eqMoveUp")
        return "Raise EQ Band Gain";
    if (actionId == "eqMoveDown")
        return "Lower EQ Band Gain";
    if (actionId == "eqWidthUp")
        return "Widen EQ Band";
    if (actionId == "eqWidthDown")
        return "Narrow EQ Band";
    if (actionId == "eqSolo")
        return "Solo EQ Band";
    if (actionId == "eqTypeMenu")
        return "Open EQ Band Type Menu";
    if (actionId == "eqAddBand")
        return "Add EQ Band";
    if (actionId == "eqRemoveBand")
        return "Remove EQ Band";
    if (actionId == "eqDuplicateBand")
        return "Duplicate EQ Band";
    return {};
}

juce::String mixerActionName(const juce::String& actionId) {
    if (actionId == "mixerToggleInserts")
        return "Show or Hide Mixer Inserts";
    if (actionId == "mixerToggleSends")
        return "Show or Hide Mixer Sends";
    if (actionId == "mixerToggleEq")
        return "Show or Hide Mixer EQ";
    if (actionId == "mixerResetLoudness")
        return "Reset Whole-Song Loudness";
    if (actionId == "mixerEnterRows")
        return "Enter Mixer Insert, Send, EQ and Loudness Rows";
    if (actionId == "mixerOpenEq")
        return "Open Mixer EQ";
    if (actionId == "mixerOpenColour")
        return "Change Mixer Channel Colour";
    if (actionId == "mixerPanLeft")
        return "Pan Mixer Channel Left";
    if (actionId == "mixerPanRight")
        return "Pan Mixer Channel Right";
    if (actionId == "mixerToggleChannelHidden")
        return "Hide or Show Mixer Channel";
    if (actionId == "mixerToggleChannelLink")
        return "Link or Unlink Mixer Channels";
    if (actionId == "mixerToggleRowBypass")
        return "Bypass Mixer Send or Insert";
    if (actionId == "mixerToggleEqBypass")
        return "Bypass Mixer EQ";
    if (actionId == "mixerMoveRowUp")
        return "Move Mixer Send or Insert Up";
    if (actionId == "mixerMoveRowDown")
        return "Move Mixer Send or Insert Down";
    if (actionId == "mixerFocusTopBar")
        return "Focus the Mixer Top Bar";
    if (actionId == "mixerNudgeFaderUp")
        return "Raise Mixer Fader";
    if (actionId == "mixerNudgeFaderDown")
        return "Lower Mixer Fader";
    return {};
}

// The card layout editor's list keys and the on-card editor's nudge keys. Empty when `actionId` is not one of them.
juce::String layoutEditorActionName(const juce::String& actionId) {
    if (actionId == "layoutEditorToggleShown")
        return "Show or Hide the Control on the Card";
    if (actionId == "layoutEditorMoveUp")
        return "Move the Control Up";
    if (actionId == "layoutEditorMoveDown")
        return "Move the Control Down";
    if (actionId == "layoutEditorRename")
        return "Rename the Control";
    if (actionId == "layoutEditorNudgeLeft")
        return "Nudge the Control Left";
    if (actionId == "layoutEditorNudgeRight")
        return "Nudge the Control Right";
    if (actionId == "layoutEditorNudgeUp")
        return "Nudge the Control Up";
    if (actionId == "layoutEditorNudgeDown")
        return "Nudge the Control Down";
    if (actionId == "layoutEditorNudgeLeftBig")
        return "Nudge the Control Left by 8 Pixels";
    if (actionId == "layoutEditorNudgeRightBig")
        return "Nudge the Control Right by 8 Pixels";
    if (actionId == "layoutEditorNudgeUpBig")
        return "Nudge the Control Up by 8 Pixels";
    if (actionId == "layoutEditorNudgeDownBig")
        return "Nudge the Control Down by 8 Pixels";
    if (actionId == "layoutEditorRemoveControl")
        return "Remove the Control from the Card";
    if (actionId == "layoutEditorLanePrevSlot")
        return "Move the Control to the Previous Lane Slot";
    if (actionId == "layoutEditorLaneNextSlot")
        return "Move the Control to the Next Lane Slot";
    if (actionId == "layoutEditorLaneSlotUp")
        return "Move the Control Up a Slot in Its Lane";
    if (actionId == "layoutEditorLaneSlotDown")
        return "Move the Control Down a Slot in Its Lane";
    if (actionId == "layoutEditorLaneNudgeLeft")
        return "Place the Lane Control Freely: Left";
    if (actionId == "layoutEditorLaneNudgeRight")
        return "Place the Lane Control Freely: Right";
    if (actionId == "layoutEditorLaneNudgeUp")
        return "Place the Lane Control Freely: Up";
    if (actionId == "layoutEditorLaneNudgeDown")
        return "Place the Lane Control Freely: Down";
    if (actionId == "layoutEditorLaneNudgeReset")
        return "Put the Lane Control Back at Its Slot";
    return {};
}

// The canvas's card keys (CanvasCardKeyboard). Empty when `actionId` is not one of them.
juce::String canvasCardActionName(const juce::String& actionId) {
    if (actionId == "canvasSelectCardLeft")
        return "Select Card to the Left";
    if (actionId == "canvasSelectCardRight")
        return "Select Card to the Right";
    if (actionId == "canvasSelectCardUp")
        return "Select Card Above";
    if (actionId == "canvasSelectCardDown")
        return "Select Card Below";
    if (actionId == "canvasMoveCardLeft")
        return "Move Selected Cards Left";
    if (actionId == "canvasMoveCardRight")
        return "Move Selected Cards Right";
    if (actionId == "canvasMoveCardUp")
        return "Move Selected Cards Up";
    if (actionId == "canvasMoveCardDown")
        return "Move Selected Cards Down";
    if (actionId == "canvasEnterCard")
        return "Enter Card / Knob's Modulation Menu";
    if (actionId == "cardOpenEditor")
        return "Open Card Editor / Macros Controller Settings";
    if (actionId == "cardTogglePolarity")
        return "Switch Macro Between Unipolar and Bipolar";
    if (actionId == "cardTogglePolarityY")
        return "Switch XY Pad Y Axis Between Unipolar and Bipolar";
    return {};
}

// The actions on the focused track header row, split out of getActionDescription to keep that
// function under the function-size cap.
juce::String focusedTrackActionName(const juce::String& actionId) {
    if (actionId == "samplerMapPlaySelected")
        return "Play the selected recording";
    if (actionId == "aiNewChat")
        return "AI Panel: New Chat";
    if (actionId == "aiHistory")
        return "AI Panel: Open or Close History";
    if (actionId == "aiExportChat")
        return "AI Panel: Export Chat";
    if (actionId == "aiAskAboutSelection")
        return "AI Panel: Ask About Selection";
    if (actionId == "aiPoint")
        return "AI Panel: Point at Something";
    if (actionId == "aiEditLastMessage")
        return "AI Panel: Edit Last Message";
    if (actionId == "trackHeaderTogglePoly")
        return "Poly On or Off for Focused Track";
    // Deliberately NOT "Mute"/"Solo"/"Arm" — the Settings tab's search matches this text,
    // and "timelineToolMute" is already "Mute Tool" (a bare-7 edit-tool mode, unrelated). Spelling
    // out "Focused Track" keeps the two from reading as the same feature in a filtered list.
    if (actionId == "timelineMuteFocusedTrack")
        return "Mute Focused Track";
    if (actionId == "timelineSoloFocusedTrack")
        return "Solo Focused Track";
    if (actionId == "timelineArmFocusedTrack")
        return "Arm Focused Track";
    if (actionId == "timelineMonitorFocusedTrack")
        return "Monitor Focused Track";
    if (actionId == "timelineDeleteFocusedTrack")
        return "Delete Focused Track";
    if (actionId == "timelineToggleTrackAutomation")
        return "Show/Hide Track Automation";
    if (actionId == "timelineDuplicateFocusedTrack")
        return "Duplicate Focused Track";
    if (actionId == "timelineCopyFocusedTracks")
        return "Copy Selected Tracks";
    if (actionId == "timelineSelectAllTracks")
        return "Select All Tracks";
    if (actionId == "timelinePasteTracks")
        return "Paste Tracks";
    if (actionId == "timelineGroupTracks")
        return "Group Tracks into Folder";
    if (actionId == "timelineUngroupFolder")
        return "Ungroup Folder";
    if (actionId == "timelineFreezeTrack")
        return "Freeze or Unfreeze Track";
    if (actionId == "timelineInsertTakeLane")
        return "Insert Take Lane";
    if (actionId == "timelineToggleTakeLanes")
        return "Show or Hide Take Lanes";
    if (actionId == "timelineTakeLaneUp")
        return "Select Take Lane Above";
    if (actionId == "timelineTakeLaneDown")
        return "Select Take Lane Below";
    if (actionId == "timelineSoloTake")
        return "Solo Focused Take";
    if (actionId == "timelineMakeSound")
        return "Make a Sound";
    if (actionId == "timelineCompBar")
        return "Swipe Bar into Composite";
    if (actionId == "timelineKeepComposite")
        return "Keep Composite";
    if (actionId == "timelineShowFocusedTrackModule")
        return "Show Focused Track Module";
    if (actionId == "timelineToggleFocusedTrackPluginWindow")
        return "Toggle Focused Track Plugin Window";
    if (actionId == "timelineIncreaseTrackHeight")
        return "Increase Track Height";
    if (actionId == "timelineDecreaseTrackHeight")
        return "Decrease Track Height";
    if (actionId == "timelineResetTrackHeight")
        return "Reset Track Height";
    return {};
}

// The timeline's Draw shapes (Shift+1..6), split out of getActionDescription for the function-size cap.
// Free is "Free Draw Shape" so it does not read as a free-standing verb in a filtered list.
juce::String drawShapeActionName(const juce::String& actionId) {
    if (actionId == "timelineShapeFree")
        return "Free Draw Shape";
    if (actionId == "timelineShapeLine")
        return "Line Shape";
    if (actionId == "timelineShapeSine")
        return "Sine Shape";
    if (actionId == "timelineShapeTriangle")
        return "Triangle Shape";
    if (actionId == "timelineShapeSaw")
        return "Saw Shape";
    if (actionId == "timelineShapeSquare")
        return "Square Shape";
    if (actionId == "timelineShapeNoise")
        return "Noise Shape";
    if (actionId == "timelineShapeMenu")
        return "Open shape menu";
    return {};
}

// The point editor windows' own keys: the shape window's tools, named apart from the timeline's tools and shapes in a
// filtered list, and the way back from a zoom.
juce::String pointEditorWindowActionName(const juce::String& actionId) {
    if (actionId == "pointEditorZoomFit")
        return "Show the Whole Curve (Curve and EQ Windows)";
    if (!actionId.startsWith("shapeEditorTool"))
        return {};
    const auto tool = actionId.fromFirstOccurrenceOf("shapeEditorTool", false, false);
    return "Shape Editor " + tool + (tool == "Select" ? " Cursor" : " Pen");
}

// The four views' own "show" actions (the three bottom-panel tabs and the canvas) and their "show in the main area"
// twins.
juce::String dockViewActionName(const juce::String& actionId) {
    if (actionId == "showDockTab1")
        return "Show Tab 1";
    if (actionId == "showDockTab2")
        return "Show Tab 2";
    if (actionId == "showDockTab3")
        return "Show Tab 3";
    if (actionId == "focusMainView")
        return "Focus Main View";
    if (actionId == "swapDockTab1ToMain")
        return "Show Tab 1 in the Main Area";
    if (actionId == "swapDockTab2ToMain")
        return "Show Tab 2 in the Main Area";
    if (actionId == "swapDockTab3ToMain")
        return "Show Tab 3 in the Main Area";
    if (actionId == "toggleTimelinePanel")
        return "Show Timeline Tab";
    if (actionId == "toggleMixerPanel")
        return "Show Mixer Tab";
    if (actionId == "toggleMidiRemotePanel")
        return "Show Controllers Tab";
    if (actionId == "showCanvas")
        return "Show Canvas";
    if (actionId == "swapTimelineToMain")
        return "Show Timeline in the Main Area";
    if (actionId == "swapMixerToMain")
        return "Show Mixer in the Main Area";
    if (actionId == "swapMidiRemoteToMain")
        return "Show Controllers in the Main Area";
    if (actionId == "swapCanvasToMain")
        return "Show Canvas in the Main Area";
    if (actionId == "detachMainView")
        return "Detach Main View";
    return {};
}

// Add Track and the selected-module Rename / Replace actions.
juce::String addRenameReplaceActionName(const juce::String& actionId) {
    if (actionId == "foldAndPackMacros")
        return "Fold and Pack Macros";
    if (actionId == "openAddTrackMenu")
        return "Add...";
    if (actionId == "openFeedback")
        return "Send Feedback";
    if (actionId == "openCommandPalette")
        return "Search Everything";
    if (actionId == "renameSelectedModule")
        return "Rename";
    if (actionId == "renameSelectedModuleAlt")
        return "Rename (second key)";
    if (actionId == "replaceSelectedModule")
        return "Replace Module With...";
    return {};
}

// Clip keyboard mode. "Next Clip" also carries a track header into that track's clips.
// Show Undo History and the two project-template actions.
juce::String historyAndTemplateActionName(const juce::String& actionId) {
    if (actionId == "toggleUndoHistory")
        return "Show Undo History";
    if (actionId == "saveProjectAsTemplate")
        return "Save Project as Template";
    if (actionId == "newFromTemplate")
        return "New Project from Template";
    return {};
}

juce::String clipKeyboardActionName(const juce::String& actionId) {
    if (actionId == "timelineClipPrevious")
        return "Previous Clip";
    if (actionId == "timelineClipNext")
        return "Next Clip";
    if (actionId == "timelineClipAbove")
        return "Clip on Track Above";
    if (actionId == "timelineClipBelow")
        return "Clip on Track Below";
    if (actionId == "timelineClipOpen")
        return "Open Clip in Editor";
    if (actionId == "timelineClipMoveEarlier")
        return "Move Clip Earlier by One Grid Step";
    if (actionId == "timelineClipMoveLater")
        return "Move Clip Later by One Grid Step";
    if (actionId == "timelineClipFadeInShorter")
        return "Shorten Clip Fade In";
    if (actionId == "timelineClipFadeInLonger")
        return "Lengthen Clip Fade In";
    if (actionId == "timelineClipFadeOutLonger")
        return "Lengthen Clip Fade Out";
    if (actionId == "timelineClipFadeOutShorter")
        return "Shorten Clip Fade Out";
    if (actionId == "timelineClipGainUp")
        return "Raise Clip Gain";
    if (actionId == "timelineClipGainDown")
        return "Lower Clip Gain";
    if (actionId == "timelineClipFadeInCurveUp")
        return "Bend Clip Fade In Up";
    if (actionId == "timelineClipFadeInCurveDown")
        return "Bend Clip Fade In Down";
    if (actionId == "timelineClipFadeOutCurveUp")
        return "Bend Clip Fade Out Up";
    if (actionId == "timelineClipFadeOutCurveDown")
        return "Bend Clip Fade Out Down";
    if (actionId == "timelineClipPitchUp")
        return "Raise Audio Clip Pitch by a Semitone";
    if (actionId == "timelineClipPitchDown")
        return "Lower Audio Clip Pitch by a Semitone";
    if (actionId == "timelineClipDuplicateLinked")
        return "Duplicate Selected Clips as Linked Copies";
    if (actionId == "pianoRollMidiFunctions")
        return "MIDI Functions Menu";
    if (actionId == "pianoRollLegato")
        return "Legato (Notes Reach the Next Note)";
    if (actionId == "pianoRollFixedLength")
        return "Fixed Length (Notes One Grid Step Long)";
    if (actionId == "pianoRollDeleteOverlaps")
        return "Delete Overlapping Notes";
    if (actionId == "pianoRollDeleteDuplicates")
        return "Delete Duplicate Notes";
    if (actionId == "pianoRollVelocityUp")
        return "Velocity Louder (110 Percent)";
    if (actionId == "pianoRollVelocityDown")
        return "Velocity Softer (90 Percent)";
    if (actionId == "timelineSplitAtPlayhead")
        return "Split Clips at Playhead";
    if (actionId == "timelineZoomToSelection")
        return "Zoom to Selection";
    if (actionId == "timelineZoomToSong")
        return "Zoom to Song";
    if (actionId == "timelineZoomToLoop")
        return "Zoom to Loop";
    if (actionId == "timelineZoomPrevious")
        return "Previous Zoom";
    if (actionId == "timelineMakeSection")
        return "Make Section from Range";
    if (actionId == "timelineClipReverse")
        return "Reverse Selected Audio Clips";
    if (actionId == "timelineClipNormalize")
        return "Normalize Selected Audio Clips";
    if (actionId == "timelineClipNormalizeTo")
        return "Normalize Selected Audio Clips to a Level...";
    if (actionId == "timelineClipKeepSelection")
        return "Keep Only the Selected Part of the Clip";
    if (actionId == "timelineRenderToAudioTrack")
        return "Render Range or Selected Clips to Audio Track";
    return {};
}

// The strip under the piano roll's notes.
juce::String noteStripActionName(const juce::String& actionId) {
    if (actionId == "pianoRollToggleVelocityLane")
        return "Show or Hide Velocity Strip";
    if (actionId == "pianoRollNextLane")
        return "Next Lane Under Notes (Velocity, CC)";
    return {};
}

// The Drum Machine, Mixer, Layout Editor and EQ categories, tried in turn.
juce::String nonTimelineActionName(const juce::String& actionId) {
    for (const auto& name : {drumMachineActionName(actionId), mixerActionName(actionId),
                             layoutEditorActionName(actionId), eqActionName(actionId), noteStripActionName(actionId)})
        if (name.isNotEmpty())
            return name;
    return {};
}

} // namespace

juce::String ShortcutManager::getActionDescription(const juce::String& actionId) {
    for (const auto& action : snapNoteValueActions())
        if (actionId == action.actionId)
            return juce::String("Set Grid to ") + action.label;
    if (actionId == "openSettings")
        return "Open Settings";
    if (actionId == "savePreset")
        return "Save Project";
    if (actionId == "saveProjectAs")
        return "Save Project As";
    if (actionId == "exportAudio")
        return "Export Audio";
    if (actionId == "exportPatchOnly")
        return "Export Patch Only";
    if (actionId == "importMidi")
        return "Import MIDI";
    if (actionId == "openProject")
        return "Open Project";
    if (actionId == "newPatch")
        return "New Patch";
    if (actionId == "undo")
        return "Undo";
    if (actionId == "redo")
        return "Redo";
    if (actionId == "toggleModMatrix")
        return "Toggle Mod Matrix";
    if (actionId == "toggleMinimap")
        return "Toggle Minimap";
    if (actionId == "toggleAiPanel")
        return "Toggle AI Panel";
    if (actionId == "toggleKnowledge")
        return "Toggle Knowledge for this song";
    if (actionId == "autoArrange")
        return "Auto Arrange";
    if (actionId == "groupSelection")
        return "Group / Toggle Macro";
    if (actionId == "ungroupSelection")
        return "Ungroup Macro";
    if (actionId == "collapseMacro")
        return "Collapse / Expand Macro";
    if (actionId == "locateMaster")
        return "Go to Output";
    if (const auto name = addRenameReplaceActionName(actionId); name.isNotEmpty())
        return name;
    if (actionId == "toggleLibrary")
        return "Toggle Module Library";
    if (actionId == "toggleSoundBrowser")
        return "Toggle Sound Browser";
    // Kept as "selectAllModules" (actionId and AppCommands name) so a binding saved under it keeps working; only
    // the label widened.
    if (actionId == "selectAllModules")
        return "Select All in Focused Editor";
    if (actionId == "saveSnippet")
        return "Save Selection as Snippet";
    if (actionId == "copySelection")
        return "Copy Selected Modules";
    if (actionId == "pasteSelection")
        return "Paste Modules";
    if (actionId == "pasteGrowSection")
        return "Paste and Grow Section";
    if (actionId == "duplicateSelection")
        return "Duplicate Selected Modules";
    if (actionId == "cutSelection")
        return "Cut Selection";
    if (actionId == "repeatSelection")
        return "Repeat Selection";
    if (actionId == "togglePlayback")
        return "Play / Stop";
    if (actionId == "toggleBottomPanel")
        return "Toggle Bottom Panel";
    if (const auto name = dockViewActionName(actionId); name.isNotEmpty())
        return name;
    if (actionId == "toggleSidePane")
        return "Show/Hide Side Pane";
    if (const auto name = historyAndTemplateActionName(actionId); name.isNotEmpty())
        return name;
    if (actionId == "zoomInHorizontal")
        return "Zoom In";
    if (actionId == "zoomOutHorizontal")
        return "Zoom Out";
    if (actionId == "zoomInVertical")
        return "Zoom In Vertically";
    if (actionId == "zoomOutVertical")
        return "Zoom Out Vertically";
    if (actionId == "focusNextRegion")
        return "Focus Next Region";
    if (actionId == "focusPrevRegion")
        return "Focus Previous Region";
    if (actionId == "focusTimeline")
        return "Focus Timeline";
    if (actionId == "focusTransportBar")
        return "Focus Transport Bar";
    if (actionId == "focusLibrary")
        return "Focus Library";
    if (actionId == "focusLibrarySearch")
        return "Focus Library Search";
    if (actionId == "openContextMenu")
        return "Open Context Menu";
    if (actionId == "recolourFocusedItem")
        return "Recolour Focused Item";
    if (actionId == "soundPreviewToggle")
        return "Play or Stop the Sound Preview";
    if (const auto name = canvasCardActionName(actionId); name.isNotEmpty())
        return name;
    if (const auto name = transportAndSelectionActionName(actionId); name.isNotEmpty())
        return name;
    if (actionId == "timelineSnapToggle")
        return "Toggle Snap";
    if (actionId == "timelineLoopSelection")
        return "Loop the Selection";
    if (actionId == "timelineFollowPlayheadToggle")
        return "Toggle Follow Playhead";
    if (actionId == "timelineFollowModeCycle")
        return "Cycle Follow Playhead Mode (Page / Smooth)";
    if (actionId == "timelineToolSelect")
        return "Select Tool";
    if (actionId == "timelineToolRange")
        return "Range Tool";
    if (actionId == "timelineToolSplit")
        return "Split Tool";
    if (actionId == "timelineToolGlue")
        return "Glue Tool";
    if (actionId == "timelineToolErase")
        return "Erase Tool";
    if (actionId == "timelineToolMute")
        return "Mute Tool";
    if (actionId == "timelineToolDraw")
        return "Draw Tool";
    if (const auto name = pointEditorWindowActionName(actionId); name.isNotEmpty())
        return name;
    if (const auto name = drawShapeActionName(actionId); name.isNotEmpty())
        return name;
    // "Locator 1"/"Locator 2" rather than "loop start"/"loop end": the two are the same pair of
    // numbers, and every DAW that has this key calls them locators.
    if (actionId == "timelineJumpToLocator1")
        return "Jump to Locator 1";
    if (actionId == "timelineJumpToLocator2")
        return "Jump to Locator 2";
    if (const auto name = focusedTrackActionName(actionId); name.isNotEmpty())
        return name;
    if (const auto clip = clipKeyboardActionName(actionId); clip.isNotEmpty())
        return clip;
    if (actionId == "timelineMoveLaneUp")
        return "Move Track or Lane Up";
    if (actionId == "timelineMoveLaneDown")
        return "Move Track or Lane Down";
    // Labelled with the same note values the snap combo shows ("1", "1/2", …) rather than
    // "Whole"/"Half", so the shortcut list and the selector name the grid identically.
    if (actionId == "snapSetWhole")
        return "Set Grid to 1/1";
    if (actionId == "snapSetHalf")
        return "Set Grid to 1/2";
    if (actionId == "snapSetQuarter")
        return "Set Grid to 1/4";
    if (actionId == "snapSetEighth")
        return "Set Grid to 1/8";
    if (actionId == "snapSetSixteenth")
        return "Set Grid to 1/16";
    if (actionId == "snapSetThirtySecond")
        return "Set Grid to 1/32";
    if (actionId == "snapSetSixtyFourth")
        return "Set Grid to 1/64";
    if (actionId == "snapSetHundredTwentyEighth")
        return "Set Grid to 1/128";
    if (actionId == "snapCyclePrev")
        return "Grid Coarser";
    if (actionId == "snapCycleNext")
        return "Grid Finer";
    if (actionId == "pianoRollNudgeLeft")
        return "Nudge Notes Left";
    if (actionId == "pianoRollNudgeRight")
        return "Nudge Notes Right";
    if (actionId == "pianoRollTransposeUp")
        return "Transpose Up a Semitone";
    if (actionId == "pianoRollTransposeDown")
        return "Transpose Down a Semitone";
    if (actionId == "pianoRollTransposeOctaveUp")
        return "Transpose Up an Octave";
    if (actionId == "pianoRollTransposeOctaveDown")
        return "Transpose Down an Octave";
    if (actionId == "pianoRollNavPrevNote")
        return "Select Previous Note";
    if (actionId == "pianoRollNavNextNote")
        return "Select Next Note";
    if (actionId == "pianoRollQuantise")
        return "Quantise Selected Notes";
    if (actionId == "pianoRollQuantiseLength")
        return "Quantise Selected Note Lengths";
    if (actionId == "pianoRollQuantiseGroove")
        return "Quantise with Groove (Swing, Drift, Feel)";
    if (actionId == "pianoRollQuantisePitches")
        return "Fit Notes to Key";
    if (actionId == "pianoRollToggleScaleFilter")
        return "Show Only Scale Notes";
    if (actionId == "pianoRollToggleScalePanel")
        return "Toggle Scale Panel";
    if (const auto other = nonTimelineActionName(actionId); other.isNotEmpty())
        return other;
    return actionId;
}
