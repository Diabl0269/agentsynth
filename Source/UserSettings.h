#pragma once

#include "Branding.h"
#include <juce_data_structures/juce_data_structures.h>

namespace synth {

namespace detail {

// Settings-dir override, rationale in test-patterns.md's "on-disk path" section. Only Tests/TestMain.cpp and an
// automation launch (--settings-dir, AutomationLaunch.h) ever set this.
inline juce::String& settingsDirOverride() {
    static juce::String dir;
    return dir;
}

inline bool& automationUserFolders() {
    static bool on = false;
    return on;
}

} // namespace detail

/** Redirects every later synth::userSettingsOptions()/userSettingsRootDirectory() call in this process under `dir`.
 *  Call once, before any ApplicationProperties is constructed (Tests/TestMain.cpp before RUN_ALL_TESTS(), an
 *  automation launch's applySettingsDirForLaunch, or `agent-synth --settings-dir`). Empty string restores it. */
inline void setSettingsDirOverride(const juce::String& dir) { detail::settingsDirOverride() = dir; }
/** True while a settings-dir override is in force (tests, or an automation launch). */
inline bool hasSettingsDirOverride() { return detail::settingsDirOverride().isNotEmpty(); }
/** True only in an automation launch (--automation): the per-user folders other than the settings file (default
 *  projects folder, stretched-loop cache) then live under the settings directory too. Tests, which also run under a
 *  settings-dir override, leave it false so those folders keep their normal places. */
inline void setAutomationUserFolders(bool on) { detail::automationUserFolders() = on; }
inline bool automationUserFolders() { return detail::automationUserFolders(); }
/** The same, named for the tests that call it. */
inline void setSettingsDirOverrideForTests(const juce::String& dir) { setSettingsDirOverride(dir); }

/**
 * The ONE user settings file this product reads and writes, plus the keys more than one owner
 * touches.
 *
 * Three owners open it independently: Main.cpp (first, to migrate a renamed folder forward),
 * MainComponent (the editor's own persistence) and AgentSynthAudioProcessor (the hosted-plugin scan
 * list, which a plugin instance must restore whether or not the host ever opens our editor). They
 * have to agree field for field: a copy that drifts means a plugin instance silently reading a
 * DIFFERENT file from the app that wrote it.
 *
 * This is storage LOCATION, not a settings reader — Core still never touches
 * juce::ApplicationProperties (see AudioEngine's device-state comment and PluginScanService's).
 */
inline juce::PropertiesFile::Options userSettingsOptions() {
    juce::PropertiesFile::Options options;
    options.applicationName = branding::kProductName;
    options.filenameSuffix = "settings";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    // Options::folderName accepts an absolute path (see test-patterns.md for why); the
    // tests-only override rides on that.
    const auto& overrideDir = detail::settingsDirOverride();
    options.folderName = overrideDir.isNotEmpty() ? overrideDir : juce::String(branding::kSettingsFolderName);
    return options;
}

/** The app-data root Themes/Snippets/AI history/device id/feedback logs/track presets/unsaved-
 *  project Recordings nest a named subfolder under. NOT the settings file's own parent directory
 *  (see test-patterns.md for why these are different real locations) — every one of those stores
 *  must resolve its root through this function rather than reconstructing the path itself, so the
 *  Tests-only override above reaches it too. */
inline juce::File userSettingsRootDirectory() {
    const auto& overrideDir = detail::settingsDirOverride();
    if (overrideDir.isNotEmpty())
        return juce::File(overrideDir);
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile(branding::kSettingsFolderName);
}

/** The scan list (PluginScanService::toXml) that the app writes after a scan and BOTH the app and
 *  the plugin processor restore on startup. */
inline constexpr const char* kPluginScanListSettingKey = "pluginScanList";

/** The recent-projects list (RecentProjects::toXml) the Load menu's "Recent Projects" section
 *  shows. Single-owner (MainComponent only — the plugin editor shares the same MainComponent, and
 *  a hosted plugin never opens its own Load dialog), unlike the scan list above. */
inline constexpr const char* kRecentProjectsSettingKey = "recentProjects";

/** MIDI Remote's Default takeover (docs/control/midi-remote-ui.md#settings): "jump" / "pickup" /
 *  "scale", the same spellings a Takeover takes in the project's "midiRemote" JSON. Absent or
 *  unrecognised reads as "scale". Written by PreferencesSettingsTab, read by MainComponent (which
 *  hands it to RemoteEngine::setDefaultTakeover) through MidiRemotePreferences.h. */
inline constexpr const char* kMidiRemoteDefaultTakeoverSettingKey = "midiRemoteDefaultTakeover";

/** MIDI Remote's "Show MIDI badges on mapped controls" (bool, default true). Written by
 *  PreferencesSettingsTab, read by MainComponent, which hands it to the badge painter. */
inline constexpr const char* kMidiRemoteShowBadgesSettingKey = "midiRemoteShowBadges";

/** One-time "Drop it on any knob to modulate that parameter" status-bar hint: shown the
 *  first time a cable drag starts from a modulation source's output, never again once set. Bool,
 *  default false (unshown). Read/written by GraphEditor::beginConnectionDrag through
 *  GraphEditor::propertiesFile_ -- the same juce::PropertiesFile the macro recolour favourites and
 *  the piano roll's scale assist persist through (see those members' own comments). */
inline constexpr const char* kModDropHintShownSettingKey = "modDropHintShown";

/** "Share anonymous usage statistics" (bool, default false). The one source of truth for whether usage
 *  statistics are recorded and sent: written by PreferencesSettingsTab, read by MainComponent, which hands
 *  it to TelemetryService (docs/development/usage-statistics.md). */
inline constexpr const char* kShareUsageStatsSettingKey = "shareUsageStats";

/** The Welcome screen's usage statistics card has been answered (bool, default false). Set by the card's two
 *  buttons and by the Preferences toggle (synth::telemetry::applyShareUsageStatsChoice); the card shows only
 *  while this and kShareUsageStatsSettingKey are both false, so it asks once. */
inline constexpr const char* kUsageStatsAskedSettingKey = "usageStatsAsked";

/** The folders of the user's own sounds the sound index scans besides the installed packs: absolute paths, one per
 *  line. Written by whoever adds a folder, read by the Sounds view's owner (docs/layout/sound-browser.md). */
inline constexpr const char* kSoundBrowserFoldersSettingKey = "soundBrowserFolders";

/** The names the user gave those folders (display only): a JSON object from absolute path to name, left out while
 *  none is renamed. */
inline constexpr const char* kSoundBrowserFolderNamesSettingKey = "soundBrowserFolderNames";

/** The favourite sounds and the sounds used recently (the newest 50): file paths, one per line, newest first for
 *  the recent list. */
inline constexpr const char* kSoundBrowserFavouritesSettingKey = "soundBrowserFavourites";
inline constexpr const char* kSoundBrowserRecentSettingKey = "soundBrowserRecent";

/** The command palette's recent picks (row keys, one per line, newest first) and where its bar was last dragged
 *  ("x,y" in the main window). */
inline constexpr const char* kCommandPaletteRecentSettingKey = "commandPaletteRecent";
inline constexpr const char* kCommandPalettePositionSettingKey = "commandPalettePosition";

/** Which view the left sidebar shows: "modules" (default) or "sounds". Persisted next to librarySidebarVisible. */
inline constexpr const char* kLibrarySidebarViewSettingKey = "librarySidebarView";

/** The sidebar's width while the Sounds view shows, in pixels (default 280, clamped 200 to 400). */
inline constexpr const char* kSoundBrowserWidthSettingKey = "soundBrowserWidth";

/** Whether selecting a sound in the Sounds view plays it ("1", the default, or "0"), and the preview's own level in dB
 *  (default -6, clamped to -60..+6). */
inline constexpr const char* kSoundBrowserAutoPlaySettingKey = "soundBrowserAutoPlay";
inline constexpr const char* kSoundBrowserPreviewGainDbSettingKey = "soundBrowserPreviewGainDb";

/** Whether the Sounds view shows the packs under "Get more" ("1", the default) or has folded them away ("0"). */
inline constexpr const char* kSoundBrowserGetMoreOpenSettingKey = "soundBrowserGetMoreOpen";

/** Whether the Sounds view plays and drops loops in the song's key ("1") or leaves their pitch alone ("0", the
 *  default); the tempo always follows the song. */
inline constexpr const char* kSoundBrowserMatchKeySettingKey = "soundBrowserMatchKey";

/** Whether the AI chat offers follow-up suggestions under its latest reply ("1", the default) or not ("0"). */
inline constexpr const char* kShowFollowUpSuggestionsSettingKey = "showFollowUpSuggestions";
// Settings, AI: an edit plan with nothing in its way goes into the project as it arrives. Off to begin with.
inline constexpr const char* kApplyPlansByThemselvesSettingKey = "applyPlansByThemselves";

// Settings > AI "Keep added context after sending" (on by default): pinned chips stay until removed or a new chat.
inline constexpr const char* kKeepAddedContextSettingKey = "keepAddedContextAfterSending";

} // namespace synth
