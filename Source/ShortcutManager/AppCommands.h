#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace AppCommands {
// New enumerators are appended at the end so existing values never move (nothing persists a raw CommandID).
enum CommandIDs {
    openSettings = 0x100,
    savePreset,
    // Save with a chooser, always.
    saveProjectAs,
    // Legacy patch-only `.json` export; a side export, not "the project got saved".
    exportPatchOnly,
    // Offline audio bounce of the arrangement or loop range to WAV/AIFF.
    exportAudio,
    // Offline stem export, one file per mixer channel strip. Menu-only.
    exportStems,
    // Standard MIDI File export of the arrangement or loop range. Menu-only.
    exportMidi,
    // Menu-only patch open (a `.json`); asks whether to replace or add on top.
    openPreset,
    openProject,
    newPatch,
    undo,
    redo,
    toggleModMatrix,
    toggleMinimap,
    toggleAiPanel,
    // Switches the AI Knowledge notes on or off for the open song (the AI panel's "Use Knowledge" switch).
    toggleKnowledge,
    autoArrange,
    // Group (smart: groups, or toggles already-grouped macros) / dissolve the selection's macro.
    groupSelection,
    ungroupSelection,
    // Toggles a macro between its collapsed card and expanded form.
    collapseMacro,
    toggleLibrary,
    // The left column's Sounds view: open on it, switch to it from Modules, or close it.
    toggleSoundBrowser,
    selectAllModules,
    saveSnippet,
    copySelection,
    pasteSelection,
    duplicateSelection,
    cutSelection,
    // Repeat-with-a-count; only the two timeline surfaces act on it.
    repeatSelection,
    // Space play/stop; inactive when there is no transport to toggle.
    togglePlayback,
    // The one bottom-dock open/close toggle; the three below only show their tab.
    toggleBottomPanel,
    toggleTimelinePanel,
    toggleMixerPanel,
    toggleMidiRemotePanel,
    // Shows or hides the active bottom-panel tab's side pane.
    toggleSidePane,
    // Grid division set outright (Ctrl+Shift+1..8).
    snapSetWhole,
    snapSetHalf,
    snapSetQuarter,
    snapSetEighth,
    snapSetSixteenth,
    snapSetThirtySecond,
    snapSetSixtyFourth,
    snapSetHundredTwentyEighth,
    // Step the grid coarser/finer.
    snapCyclePrev,
    snapCycleNext,
    // Zoom, routed per focused surface.
    zoomInHorizontal,
    zoomOutHorizontal,
    zoomInVertical,
    zoomOutVertical,
    // Check for Updates menu item (macOS only; no chord).
    checkForUpdates,
    // Reopens the welcome screen overlay. Menu-only.
    showWelcomeScreen,
    // Shows the build-time "What's New" dialog. Menu-only.
    whatsNew,
    // Focus-region framework: Tab / Shift+Tab cycle open regions; the Focus* pair open then focus one.
    focusNextRegion,
    focusPrevRegion,
    focusTimeline,
    focusLibrary,
    // Opens the Library if closed and focuses its search field.
    focusLibrarySearch,
    // Opens the right-click menu of whatever holds keyboard focus.
    openContextMenu,
    // Opens the colour picker of whatever holds keyboard focus (a track, a channel, a macro card, a morph dot).
    recolourFocusedItem,
    // Selects Master (or Audio Output) and pans it into view.
    locateMaster,
    // Transport verbs as command targets; unbound by default except Loop (bare L).
    transportPlay,
    transportStop,
    // Toggles loop from any focus region (bare L by default).
    transportToggleLoop,
    // Same as the transport bar's record button, including the armed-track gate.
    transportRecord,
    // Same as the transport bar's metronome button.
    transportToggleMetronome,
    transportReturnToStart,
    // Cursor moves and loop-locator jumps; unbound by default.
    transportNudgeBackBeat,
    transportNudgeForwardBeat,
    transportNudgeBackBar,
    transportNudgeForwardBar,
    transportJumpToLoopStart,
    transportJumpToLoopEnd,
    // Jump to the next/previous timeline marker; unbound by default.
    transportJumpToNextMarker,
    transportJumpToPreviousMarker,
    // Opens the site's contribute page in the default browser. Menu-only.
    contribute,
    // Step the selection to the next/previous module on the canvas or track on the timeline.
    selectNextModule,
    selectPreviousModule,
    selectNextTrack,
    selectPreviousTrack,
    // Copies external samples/wavetables into the project, saves, optionally zips. Menu-only.
    collectAndArchive,
    // Folds every selected macro and, with the "pack" preference on, tidies their cards into a grid.
    foldAndPackMacros,
    // Opens the Add list: from the canvas toolbar when the canvas has focus, else via the Timeline's Add button.
    openAddTrackMenu,
    // On the one selected module card: opens the inline title editor / the "Replace with..." search.
    renameSelectedModule,
    replaceSelectedModule,
    // Opens the Send feedback window (the top bar's Feedback button). Appended, like every id above.
    openFeedback,
    // Shows the Canvas: focuses it while it is the main view, else shows its bottom-panel tab.
    showCanvas,
    // Swap a view into the main area: the Timeline, the Mixer, the Controllers (MIDI Remote) or the Canvas.
    swapTimelineToMain,
    swapMixerToMain,
    swapMidiRemoteToMain,
    swapCanvasToMain,
    // Positional dock keys: the tab at a place of the tab order (Cmd+1..3), the same swapped into the main area
    // (Opt+Cmd+1..3), and the main view itself (Cmd+0).
    showDockTab1,
    showDockTab2,
    showDockTab3,
    swapDockTab1ToMain,
    swapDockTab2ToMain,
    swapDockTab3ToMain,
    focusMainView,
    // Grid division set outright to a triplet or dotted value; unbound by default.
    snapSetWholeTriplet,
    snapSetHalfTriplet,
    snapSetQuarterTriplet,
    snapSetEighthTriplet,
    snapSetSixteenthTriplet,
    snapSetThirtySecondTriplet,
    snapSetSixtyFourthTriplet,
    snapSetHundredTwentyEighthTriplet,
    snapSetWholeDotted,
    snapSetHalfDotted,
    snapSetQuarterDotted,
    snapSetEighthDotted,
    snapSetSixteenthDotted,
    snapSetThirtySecondDotted,
    snapSetSixtyFourthDotted,
    snapSetHundredTwentyEighthDotted,
    // Opens the transport bar's song key picker.
    setSongKey,
    // Opens the community Discord page (branding::kDiscordUrl) in the default browser. Menu-only.
    joinDiscord,
    // Opens the Timeline if needed and puts its top bar ring on the transport's Play button.
    focusTransportBar,
    // Opens the command palette, the one search bar over actions, views, modules, tracks and settings.
    openCommandPalette,
    // Opens the view in the main area (the canvas too) in its own window; active only while another view could fill it.
    detachMainView,
    // Paste in the focused editor; on the timeline clips a paste that runs past its section's end makes the section
    // longer to hold it (Option+Cmd+V), where plain Paste trims the clip.
    pasteGrowSection,
    // Opens the editor window of the card that holds focus, else the selected one (EQ, instrument map, shapes, plugin).
    openCardEditor,
    // Flips the Macros controller that holds focus between Unipolar and Bipolar (one undo step).
    toggleMacroPolarity,
    // Opens the tempo / time signature change editor for the playhead's bar; unbound by default.
    editTempoAtPlayhead,
    // Opens the metronome's options popover (click volume, sound, accent, only while recording, half beats).
    transportMetronomeOptions,
    // The same flip for the Y axis of the focused Macros XY pad.
    toggleMacroPolarityY,
    // Shows or hides the Undo History panel: every recorded step, newest on top; a click jumps there.
    toggleUndoHistory,
    // Punch in and out: switch it on or off, set its range from the loop or the selection, forget it.
    transportTogglePunch,
    transportPunchToLoop,
    transportPunchToSelection,
    transportClearPunch,
    // Opens or folds the timeline's tempo lane; unbound by default.
    toggleTempoLane,
    // Import a Standard MIDI File as clips (File > Import MIDI...); unbound by default.
    importMidi,
    // Asks for a name and "Keep clips", then saves the open project as a template for new projects.
    saveProjectAsTemplate,
    // Opens the searchable template list; a pick starts a new untitled project from that template.
    newFromTemplate,
    // Taps the tempo: from the second tap of a series the tempo follows the taps; unbound by default.
    transportTapTempo,
    // Cycles the position readout (and the ruler's bar labels) through bars, clock time and both; unbound by default.
    transportCycleTimeDisplay
};

/** What getCommandForAction() answers for a SURFACE action — an id that is rebindable and appears
 *  in the Settings list, but is consulted directly by a component's keyPressed() rather than
 *  dispatched through the command manager. Zero is juce::ApplicationCommandManager's own "not a
 *  command" value, so every existing `== 0` check keeps working; the name exists so call sites read
 *  as a deliberate check rather than as a magic number. */
inline constexpr juce::CommandID kNoCommand = 0;

/** Maps an action id to the command it dispatches, or kNoCommand for a SURFACE action (and any
 *  unknown id). Defined in AppCommands.cpp: a new command action is one branch there. */
juce::CommandID getCommandForAction(const juce::String& actionId);

/** True for a command whose job is to take the keys somewhere else, so the focus ring should show there. */
bool movesKeyFocus(juce::CommandID command);
} // namespace AppCommands
