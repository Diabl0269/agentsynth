#pragma once

// ActionTexts.h (docs/development/accessibility.md#the-rule): the label and tooltip of every action that has a button
// on more than one surface (a module card and the window it opens), so one action reads the same everywhere. A tooltip
// is only the explanation: the label is already on the button (ButtonTooltip.h).
namespace synth::ui::actiontext {

inline constexpr const char* kShowResponseTip = "Draw the filter's response as the picture; off folds it to a strip";
inline constexpr const char* kShowSpectrum = "Show Spectrum";
inline constexpr const char* kShowSpectrumFilterTip = "Draw the filter's output behind the curve";
inline constexpr const char* kShowSpectrumEqTip = "Draw the EQ's live output behind the curve";

inline constexpr const char* kShowEnvelope = "Show Envelope Graph";
inline constexpr const char* kShowEnvelopeTip = "Draw the envelope as a curve you can drag; off folds it away";

inline constexpr const char* kEditFace = "Edit Layout";
inline constexpr const char* kEditFaceTip = "Choose which controls this card shows";
inline constexpr const char* kShowModulesInside = "Show the modules inside";

inline constexpr const char* kShowScope = "Show Scope";
inline constexpr const char* kShowScopeTip = "Show this module's output as a waveform under its controls";
inline constexpr const char* kSnapshots = "Snapshots";
inline constexpr const char* kSnapshotsTip = "Save this module's knobs as dots on a map and blend between them";
inline constexpr const char* kMacroSnapshotsTip =
    "Save the knobs of every module in this macro as dots on a map and blend between them";
inline constexpr const char* kMacroSnapshotsNothingTip = "No module in this macro has knobs to save";
inline constexpr const char* kKeepOutOfSnapshots = "Keep out of snapshots";
inline constexpr const char* kSnapshotsNoPluginTip = "The plugin is not loaded, so it has no knobs to save";

inline constexpr const char* kPickShape = "Pick shape";
inline constexpr const char* kPickShapeTip = "Choose a saved or factory shape (Cmd+Z undoes it)";

inline constexpr const char* kSync = "Sync";
inline constexpr const char* kSyncTip = "Sync: the speed follows the song tempo";

inline constexpr const char* kPlayClip = "Play clip";
inline constexpr const char* kStopClip = "Stop clip";
inline constexpr const char* kPlayClipTip = "Loop this clip so you can hear it, even when the song is stopped";
inline constexpr const char* kStopClipTip = "Stop looping this clip";

inline constexpr const char* kHearNotes = "Hear notes while editing";
inline constexpr const char* kHearNotesTip = "Hear notes while editing: play each note as you add or move it";

inline constexpr const char* kDone = "Done";
inline constexpr const char* kDoneCloseWindowTip = "Close this window (Esc)";

} // namespace synth::ui::actiontext
