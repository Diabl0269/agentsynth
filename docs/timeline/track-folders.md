# Track folders

A folder is a row in the track list that groups the tracks right below it. It has a name, a colour, a collapse
chevron, and its own M and S: muting the folder silences every member, soloing it keeps them audible. The model lives
in `Source/Timeline/TimelineDoc/TimelineDocFolders.cpp` and `Source/Timeline/TrackFolders.h`; the row is drawn by the
timeline panel like any other header ([tracks](tracks.md)).

## The model

- A folder is a `Track` of `TrackKind::Folder`. It has no clips, no automation lanes, no instrument and no channel
  strip, and `addClip` / `addLane` refuse it.
- A member is a Midi or Audio track whose `Track::folder` names the folder's id. Members sit **contiguously right
  below** the folder row, in doc order, so the track list stays one flat list and every index-based helper (reorder,
  layout, selection, undo) keeps working.
- **One level only.** A folder cannot be a member, and a drop that would put a folder row inside another folder's
  block is refused (`foldersNest`). Automation rows stay last and are never members.
- `Track::collapsed` lives on the folder. A collapsed folder's members stay in the doc and keep playing; only their
  rows are hidden (`isHiddenByFolder`).
- The folder row's own `muted` / `soloed` flags are the folder's mute and solo. Nothing stores them on the members.

## Membership is repaired, never trusted

`TimelineDoc::settleFolderMembership()` runs inside every reorder and after a load: a track keeps (or gets) the folder
when it already names it or sits strictly inside the block, and leaves it otherwise. So dragging a track out of a block
makes it top level, dragging one into the middle of a block makes it a member, and a damaged or old file loads with
dangling references as top-level tracks. Dragging a folder row moves the whole block (`moveFolderBlock`); a drag of
members passes the dragged ids as `moved` to `setTrackOrder` so they forget their old folder unless the folder row
travels with them.

`groupTracks(members, name, colour)` creates the folder at the first member's position and pulls the members next to
it, as one undo step. `ungroupFolder` removes the row and leaves its members in place. Deleting a folder row from the
UI is an ungroup: it never deletes the members. `setFolderCollapsed` is a doc edit and so one undo step.

## Audio

`TimelineSnapshot::buildFrom` skips folder rows and folds the folder's state into each member: a member is muted when
its own M or its folder's M is on, and soloed when its own S or its folder's S is on (`isMutedWithFolder`,
`isSoloedWithFolder`). The timeline sources already silence a track by `muted || (anySoloed && !soloed)`, so live
playback, offline render, stems and the plugin all honour a folder with no extra wiring (`TimelineE2ETests`).

Known edges: the fold silences the timeline's own notes and clips for the members. Live-played input into a member's
instrument and a mixer strip solo set elsewhere are not part of it. The mixer and the header show a member silenced
only by its folder as muted by the folder (`isMutedByFolderOnly`) with one look and one tooltip.

## Other readers of the track list

- **AI payloads** never contain folder rows (the server contract has no folder kind). The request builder skips them
  but still counts them, so every other track keeps its address.
- `ArrangementContext` skips folder rows when it describes the arrangement.
- **Save format**: `folder` (the folder's id) and `collapsed` are written only when set, so a project with no folder is
  byte-identical to one saved before folders. A file naming a folder that is far away, missing or not a folder loads
  as top level.

## On the timeline

A folder row is one short line (32 px): swatch, chevron, folder glyph, name, S and M. It has no binding, channel, arm
or monitor, and no Duplicate; its menu is Collapse/Expand and Ungroup. The clip lane shows a preview of its members on
the folder's row, so a collapsed folder still reads as music ([the folder row's preview](#the-folder-rows-preview)). A track muted by its folder shows the ringed M
(a lit edge and M, the middle empty; solid stays the track's own mute) with a tooltip naming the folder
(`FolderMuteLook.h`); the mixer strip uses the same look. Its swatch, clips and mixer strip dim and fade like a muted
track's ([tracks.md](tracks.md#muted-looks)).

### The folder row's preview

`FolderRowPreview.h` paints it, called from the clip lane's folder-row fill. The row stays 32 px; inside it each member
gets one thin lane, top to bottom in track order, in the member's own colour: its clip spans at 0.22 alpha, and on them
its notes as 2 px ticks (the clip's own pitch range fills the lane) or its audio as a mini waveform, at full colour. The
colour is the clip's drawn colour (the [drawn-muted rule](tracks.md#muted-looks) and its fade), so a member muted by
its M, its folder or a solo elsewhere drops to 0.1 for the span and 0.3 for the content, and fades there and back.

**Many members.** Up to 8 lanes (`kFolderPreviewMaxLanes`), each at least 3 px. With more, the first 7 keep a lane
each and the last lane carries all the others, every clip still in its own track's colour, and a small "+N" pill (N:
the members in that last lane) is pinned at the row's visible left edge so it reads wherever the song is scrolled.
**Nested folders.** A member that is itself a folder draws its own members (and theirs) in its lane. The model is one
level today (`foldersNest` refuses a folder in a folder), so this only matters once nesting lands. The preview does not
depend on the fold's openness, so it stays on the row through every collapse and expand frame.

**Making a folder.** Group Tracks into Folder (`timelineGroupTracks`, Cmd+G by default, rebindable) is on a track row's
menu and in the Add list (the timeline's + button), where it is greyed with "Select the tracks to put in the folder
first" until tracks are picked; the search also finds it by "stack" (Logic's Track Stack) and "new folder" (Cubase's
Move Selected Tracks to New Folder).

The header column stays index-parallel with the doc: a collapsed folder's members keep their header, with no height and
no visibility (`TimelineRowLayout` takes a negative row height as "hidden"). Keys and drags skip them.

## Motion

Collapse and expand animate: `TrackFolderFold` tweens how open each folder is over 200 ms (ease-out, retargeting from
the current openness, so a second click mid-fold reverses). The member rows shrink or grow together with their lane
extras and fade with the openness, and the rows below slide with them; the clip lanes follow the same factors
(`TimelineClipLaneArea::setTrackFoldFactors`). Grouping uses the add motion (the folder row comes out of the first
member while the rows below make room), ungrouping the delete motion, and undo or redo of either replays them. Reduce
Motion, Animations Off and an off-screen panel land every change at once; a project load never animates.

Dragging a folder row carries its tracks: a collapsed folder is one slot, an open one is one slot as tall as its block.
Dropping a track inside a block makes it a member, dropping it outside makes it top level, and a folder row dropped
inside another folder snaps back.

## Keys

`timelineGroupTracks` (Cmd+G) groups the selected tracks; `timelineUngroupFolder` (Cmd+Shift+G) dissolves the focused
folder. Both are rebindable Timeline actions and claimed only by a focused track row. Left and Right on a folder row
collapse and expand it, the tree-row convention; the chevron is also a Tab stop.
