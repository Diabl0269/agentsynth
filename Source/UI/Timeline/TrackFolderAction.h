#pragma once

// What a track row asks of its folder (docs/timeline/track-folders.md#keys). Kept apart from TrackFolderFold.h so the
// widely included track header needs none of the motion headers.
namespace synth::ui {

/** What a folder item of a track row's menu or key asks the panel for. */
enum class FolderAction { Group, Ungroup, ToggleCollapsed };

// A track row's menu items for folders (the id space of TimelineTrackHeaderComponent's k*MenuId constants).
constexpr int kGroupTracksMenuId = 2009;
constexpr int kUngroupFolderMenuId = 2010;
constexpr int kToggleFolderMenuId = 2011;
// The Add list's entry for the same Group (its id space is TimelinePanelComponent's kAdd*MenuId, kept clear of these).
constexpr int kAddFolderMenuId = 2012;

} // namespace synth::ui
