#pragma once

// Shared between the split PreferencesSettingsTab*.cpp units: persistence keys the constructor
// (Lifecycle.cpp) writes into controls and the matching getter/setter/persist units read back, plus
// the combo-id <-> enum helpers the constructor and the getter/setter units both need.

#include "Mixer/TrackPresetManager.h"
#include "PreferencesSettingsTab.h"

namespace {

// Height for a muted hint label under a preference row enough for TWO lines at the
// hint's 11.5pt font, so text wider than the row wraps instead of being horizontally squeezed
// (a one-line height would squeeze it, and neither hint's text is short enough to be one line at
// the tab's real width).
constexpr int kHintHeight = 32;

// The light line between the groups inside the AI page (chat switches, agent server, its key rows, agent AI). It is
// the category hairline, started at `left`, and its 10+1+10 gap replaces the plain space between those groups.
inline void addAiGroupLine(std::vector<juce::Rectangle<int>>& lines, int& y, int contentWidth, int left) {
    y += 10;
    lines.push_back({left, y, contentWidth - left, 1});
    y += 11;
}

// Duplicated from the constexpr GraphEditor::requestGroupSelectionIntoMacro() writes through
// propertiesFile_ directly for the "remember my choice" case (that modal can fire before this tab,
// or any Settings window, has ever been constructed) — the same "one-line string not worth a
// header dependency" reasoning kNaturalScrollingKey below documents, and the two writers MUST
// agree on the string values below. DEFAULT "ask" (Unset): a silent default of either
// auto-creating or dropping cables would change existing behaviour with no warning the first time
// this ships (see docs/macros/auto-ports.md).
constexpr const char* kMacroAutoPortPreferenceKey = "macroAutoCreatePorts";

// Settings key for the scroll-direction preference. Duplicated rather than shared with
// MainComponent::kNaturalScrollingKey (which is what READS it) for the same reason
// "timelineLoopSelectionArms" is duplicated between here and TimelinePanelComponent: a one-line
// string constant is not worth a header dependency from a settings tab onto MainComponent. DEFAULT
// TRUE — natural is what every scrolling surface in the app already does, so an install that never
// opens this tab is unaffected.
constexpr const char* kNaturalScrollingKey = "naturalScrolling";

// The wheel-ZOOM direction preference, duplicated from MainComponent::kZoomScrollUpZoomsInKey for
// exactly the reason kNaturalScrollingKey above is. DEFAULT TRUE — "up zooms in" is what both
// wheel-zoom surfaces did before this preference existed, so an install that never opens this tab is
// unaffected.
constexpr const char* kZoomScrollUpZoomsInKey = "zoomScrollUpZoomsIn";

// The piano roll's key-label density (PianoRollComponent::KeyLabelMode), read by
// TimelinePanelComponent::reloadPianoRollAppearancePrefs(). "all" is the default and matches the
// roll's own KeyLabelMode default, so an install that never opens this tab is unaffected.
constexpr const char* kPianoRollKeyLabelsKey = "pianoRollKeyLabels";

// Read at use time by TimelineClipLaneArea::locatorSpanForDoubleClick, and duplicated here for the
// same reason kNaturalScrollingKey above is. DEFAULT TRUE: authoring a clip that fills the loop you
// just set is the whole point of the feature, so it ships on and the toggle exists to turn it OFF
// for anyone who wants the plain one-bar clip back.
constexpr const char* kTimelineDoubleClickSpansLocatorsKey = "timelineDoubleClickSpansLocators";

// Read at use time by MainComponent::removeModulator (kAskBeforeRemovingLfoKey in RemoveLfoConfirm.h is the
// same string, duplicated for the reason above). DEFAULT TRUE: removing the last thing an LFO moves deletes the
// LFO and its settings, so the timeline asks first; the dialog's "Don't ask again" box turns this off too.
constexpr const char* kTimelineAskBeforeRemovingLfoKey = "timelineAskBeforeRemovingLfo";
// The answer the dialog's "Remember my choice" box stored ("keep" or "remove"; kRemoveLastSourceChoiceKey in
// RemoveLfoConfirm.h is the same string). Turning the question back on forgets it.
constexpr const char* kTimelineRemoveLastSourceChoiceKey = "timelineRemoveLastSourceChoice";

// Read at use time by MainComponent::deleteTrackAfterConfirm and deleteMacrosOfTracks (kAskBeforeDeletingTrackKey in
// DeleteTrackConfirm.h is the same string). DEFAULT TRUE: the delete key on a track row, and deleting a track's macro,
// ask first; the dialogs' "Don't ask again" / "Remember my choice" boxes turn this off.
constexpr const char* kTimelineAskBeforeDeletingTrackKey = "timelineAskBeforeDeletingTrack";
// The answer the macro-delete dialog's "Remember my choice" box stored ("keep" or "remove";
// kDeleteMacroChoiceKey in DeleteTrackConfirm.h is the same string). Turning the question back on forgets it.
constexpr const char* kTimelineDeleteMacroChoiceKey = "timelineDeleteMacroChoice";
// Likewise for the track-delete dialog's macro question ("keep" or "remove"; kDeleteTrackMacroChoiceKey in
// DeleteTrackConfirm.h is the same string).
constexpr const char* kTimelineDeleteTrackMacroChoiceKey = "timelineDeleteTrackMacroChoice";

// Read at use time by MainComponent::handleRecordToggle (and the record button's tooltip). DEFAULT TRUE: every major
// DAW's Record also rolls the transport, so an install that never opens this tab is unaffected.
constexpr const char* kRecordStartsPlaybackKey = "recordStartsPlayback";

// Read at use time by TimelinePanelComponent::announceTool (kTimelineToolHintKey in TimelineTransportBar.h is the same
// string). DEFAULT TRUE: picking a timeline tool names it in the status bar for a moment; the toggle turns that off.
constexpr const char* kTimelineToolHintKey = "timelineToolHint";

// Autosave. Read at use time by MainComponent::maybeAutosave every timerCallback() tick,
// duplicated here for the same reason kNaturalScrollingKey above is. DEFAULT ON at 2 minutes:
// autosave is a safety net, not an opt-in, so an install that never opens this tab still gets it.
constexpr const char* kAutosaveEnabledKey = "autosaveEnabled";
constexpr const char* kAutosaveIntervalMinutesKey = "autosaveIntervalMinutes";
constexpr int kDefaultAutosaveIntervalMinutes = 2;
// Cubase-style rotating backup history — see ProjectBundle::saveAutosave. Duplicated from
// MainComponent's own copy of this key/default for the same "one-line string not worth a header
// dependency" reason as kAutosaveEnabledKey above.
constexpr const char* kAutosaveBackupCountKey = "autosaveBackupCount";
constexpr int kDefaultAutosaveBackupCount = 5;

// The per-type default track preset. Value is the preset's sanitised file NAME (no extension), or absent/empty =
// "use the factory chain". Read at use time by MainComponent::addAudioTrack/addInstrumentTrack, duplicated here for
// the same "one-line string not worth a header dependency" reason as kAutosaveEnabledKey above
// (see docs/mixer/track-presets.md#saving-and-setting-a-default).
constexpr const char* kMixerDefaultTrackPresetAudioKey = "mixerDefaultTrackPresetAudio";
constexpr const char* kMixerDefaultTrackPresetInstrumentKey = "mixerDefaultTrackPresetInstrument";
// juce::ComboBox reserves id 0 for "nothing selected", so the "Factory Default" sentinel row (which
// must itself be selectable) takes id 1; every listed preset starts at id 2.
constexpr int kMixerDefaultPresetFactoryComboId = 1;
constexpr int kMixerDefaultPresetComboIdBase = 2;

// Where the Mixer panel lives. Value is "tab"/"ownPanel"/ "window", default "tab" --
// read at use time by MixerPlacementController, duplicated here for
// the same "one-line string not worth a header dependency" reason as kAutosaveEnabledKey
// above (see docs/mixer/panel.md).
constexpr const char* kMixerPlacementKey = "mixerPlacement";
constexpr int kMixerPlacementTabComboId = 1;
constexpr int kMixerPlacementOwnPanelComboId = 2;
constexpr int kMixerPlacementWindowComboId = 3;

// "When a panel opens in its own window" -- move it there (the default: the tab leaves the strip)
// or show it in both places (a second live view opens in the window; the tab stays). Value is
// "move"/"both", default "move" -- read at use time by BottomDockComponent, duplicated here for
// the same "one-line string not worth a header dependency" reason as kMixerPlacementKey above.
// Only the Mixer honours this today (see BottomDockComponent::usesMixerMirrorForDetach) --
// Timeline/Controllers still always move
// (see docs/mixer/panel.md#placement-and-detachable-windows).
constexpr const char* kPanelDetachModeKey = "detachedPanelBothPlaces";
constexpr int kPanelDetachModeMoveComboId = 1;
constexpr int kPanelDetachModeBothComboId = 2;

} // namespace

// Combo-id <-> enum helpers, defined in PreferencesSettingsTabLifecycle.cpp (where the constructor
// first needs them) and called from the getter/setter/persist units too. Deliberately NOT in the
// anonymous namespace above: an unnamed namespace is uniqued per translation unit, so a declaration
// inside one here could never actually resolve to the single definition living in another .cpp.
extern int comboIdFromMode(GraphEditor::SmartConnectionMode mode);
extern GraphEditor::SmartConnectionMode modeFromComboId(int id);
extern int comboIdFromSideBySide(SmartConnectionEngine::SideBySideMode mode);
extern SmartConnectionEngine::SideBySideMode sideBySideFromComboId(int id);
extern int comboIdFromMacroAutoPortPreference(GraphEditor::MacroAutoPortPreference pref);
extern GraphEditor::MacroAutoPortPreference macroAutoPortPreferenceFromComboId(int id);
extern GraphEditor::MacroAutoPortPreference macroAutoPortPreferenceFromString(const juce::String& s);
// Defined in PreferencesSettingsTabMixerDefaults.cpp, called from the constructor.
extern void populateMixerDefaultPresetCombo(juce::ComboBox& combo, synth::TrackPresetKind kind);
