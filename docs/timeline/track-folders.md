# Track folders

A folder is a row in the track list that groups the tracks and folders right below it, to any depth. It has a name, a
colour, a collapse chevron, and its own M and S: muting the folder silences everything inside it, soloing it keeps it
audible. The tree lives in `Source/Timeline/TrackFolderNesting.h` (who holds whom, and what a move does to it), the
edits in `Source/Timeline/TimelineDoc/TimelineDocFolders.cpp`, mute, solo and hiding in `Source/Timeline/TrackFolders.h`;
the row is drawn by the timeline panel like any other header ([tracks](tracks.md)).

## The model

- A folder is a `Track` of `TrackKind::Folder`. It has no clips, no automation lanes, no instrument and no channel
  strip, and `addClip` / `addLane` refuse it.
- A member is a Midi, Audio or Folder track whose `Track::folder` names the folder's id. A folder's whole block (its
  members, theirs, and so on) sits **contiguously right below** the folder row, in doc order, so the track list stays
  one flat list and every index-based helper (reorder, layout, selection, undo) keeps working.
- **One walk up the tree.** Every "is it inside, hidden, muted, how deep" question goes through `findAncestor`, which is
  iterative and bounded, so a damaged file cannot hang it. Do not write a second one.
- Automation rows stay last and are never members.
- `Track::collapsed` lives on the folder. A row is hidden while **any** folder around it is collapsed
  (`isHiddenByFolder`); it stays in the doc and keeps playing. Reopening an outer folder shows an inner one as it was
  left.
- The folder row's own `muted` / `soloed` flags are the folder's mute and solo. Nothing stores them on the members.

## Membership is repaired, never trusted

`TimelineDoc::settleFolderMembership()` (`settleTrackRows`) runs inside every reorder and after a load. It walks the
list once with the stack of folders whose blocks are open: a row keeps its folder while that folder is open above it, a
stray row strictly inside a block joins it, and every other reference (a missing folder, a member far from its folder,
folders that name each other in a circle) becomes top level. A list that is already a tree is left exactly as it is.

Edits are planned first and applied as one undo step. The planners are pure, so a drag previews the very answer its drop
commits:

- `setTrackOrder(order, moved)` (`planTrackOrder`): **a moved row joins the deepest folder that holds both the row above
  it and the row below it.** Dropped at the end of a folder's block it is therefore outside that folder. It is refused
  when a moved folder's block does not follow it.
- `placeTracks(moved, spot)` (`planTrackPlacement`): into a named folder, ahead of a named member or at its end. Refused
  inside a folder that is itself moving.
- `stepTracks(moved, direction)` (`planTrackStep`): one place up or down, see [Keys](#keys).

A folder always travels with its whole block, and a track picked together with a folder around it counts once
(`movedRoots`). `groupTracks(members, name, colour)` creates the folder where the first member stood, inside the folder
the members share (the top level when they come from different ones). `ungroupFolder` removes the row and leaves its
members in place, in the folder that held it. Deleting a folder row from the UI is an ungroup: it never deletes the
members. `setFolderCollapsed` is a doc edit and so one undo step. A duplicated or pasted track lands in the folder of the
row it goes below.

## Audio

`TimelineSnapshot::buildFrom` skips folder rows and folds the folders' state into each track: a track is muted when
its own M or the M of any folder around it is on, and soloed when its own S or the S of any folder around it is on (`isMutedWithFolder`,
`isSoloedWithFolder`). The timeline sources already silence a track by `muted || (anySoloed && !soloed)`, so live
playback, offline render, stems and the plugin all honour a folder with no extra wiring (`TimelineE2ETests`).

Known edges: the fold silences the timeline's own notes and clips for the members. Live-played input into a member's
instrument and a mixer strip solo set elsewhere are not part of it. The mixer and the header show a member silenced
only by a folder as muted by that folder (`mutingFolderOf`, the nearest one) with one look and one tooltip. The mixer
shows no folder rows, so however deep they nest its strips stay one flat row in track order.

## Other readers of the track list

- **AI payloads** never contain folder rows (the server contract has no folder kind). The request builder skips them
  but still counts them, so every other track keeps its address.
- `ArrangementContext` skips folder rows when it describes the arrangement.
- **Save format**: `folder` (the folder's id) and `collapsed` are written only when set, so a project with no folder is
  byte-identical to one saved before folders. A folder inside a folder writes
  the same `folder` field a track does.

## On the timeline

**The indent.** A row inside a folder starts further in from the left, one step per folder around it, and its lane rows
start where it does; the column's right edge stays straight. A thin line per folder runs down the space that leaves. The
step is 5 px in the narrowest column and grows to 10 where there is room (7 at the default width), and rows deeper than four folders line up with the
fourth (`TrackFolderIndent.h`). In a narrow column an indented row gives up its kind badge before its name: whole or not at all, fading between.
A screen reader hears the same as the row's description, "In folder Drums".

A folder row is one short line (32 px): swatch, chevron, folder glyph, name, S and M. It has no binding, channel, arm
or monitor, and no Duplicate; its menu is Collapse/Expand, Group Tracks into Folder and Ungroup. The clip lane shows a preview of its members on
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
**Nested folders.** A member that is itself a folder draws its own members (and theirs) in its lane. The preview does not
depend on the fold's openness, so it stays on the row through every collapse and expand frame.

**Making a folder.** Group Tracks into Folder (`timelineGroupTracks`, Cmd+G by default, rebindable) is on a track row's
menu and in the Add list (the timeline's + button), where it is greyed with "Select the tracks to put in the folder
first" until tracks are picked; the search also finds it by "stack" (Logic's Track Stack) and "new folder" (Cubase's
Move Selected Tracks to New Folder).

The header column stays index-parallel with the doc: a collapsed folder's members keep their header, with no height and
no visibility (`TimelineRowLayout` takes a negative row height as "hidden"). Keys and drags skip them.

## Motion

Collapse, expand and a change of depth animate: `TrackFolderFold` tweens how open each row is and how deep it sits over
200 ms (ease-out, retargeting from the current pose, so a second click mid-fold reverses). The rows inside shrink or grow together with their lane
extras and fade with the openness, and the rows below slide with them; the clip lanes follow the same factors
(`TimelineClipLaneArea::setTrackFoldFactors`). Grouping uses the add motion (the folder row comes out of the first
member while the rows below make room), ungrouping the delete motion, and undo or redo of either replays them. Reduce
Motion, Animations Off and an off-screen panel land every change at once; a project load never animates.

A row that also moves (a drop settling, a move key, an undone reorder) or grows in does that first; its indent and fold
follow once the picture of the move is done (`holdFor`), so two motions never pull at one row.

## Dragging

Dragging a folder row carries everything inside it: a collapsed folder is one slot, an open one is one slot as tall as
its block, and it can never be dropped into itself. Where the rows would land is shown the whole time, and what is shown
is what letting go does (`TrackDropPlan.h` answers both):

- **Between two rows** the list makes room there. The held row moves in or out to the indent it would have, and the
  folder it would join is lit (an accent ring and wash on its row). Nothing is lit when it would land at the top level.
- **On a folder row** (the middle half of its height) nothing makes room: the folder is lit, the held row turns
  see-through over it, and the drop puts it inside, at the end. That works on a collapsed folder too; the row then folds
  away and the folder takes the selection and the keyboard.
- **Back in its own place** nothing changes. Esc puts everything back.

The light and the indent ease (`TrackDropPreview`); there is never more than one lit folder.

## Keys

`timelineGroupTracks` (Cmd+G) groups the selected rows, folders included; `timelineUngroupFolder` (Cmd+Shift+G) dissolves
the focused folder, or the one around a focused track. Left and Right on a folder row collapse and expand it, the
tree-row convention; Left on a track, or on a collapsed folder inside another, goes to the folder around it. The chevron
is also a Tab stop.

`timelineMoveLaneUp` / `timelineMoveLaneDown` (Alt+Up / Alt+Down, "Move Track or Lane Up / Down") move the focused row, or
the whole selection it is in, one place: past its neighbour, into an open folder it meets (a collapsed one is passed
whole), and at the end of a folder out of it by one level, so a row three folders deep takes three presses to reach the
top level. Up undoes Down. The rows glide with their clips, the keyboard stays on the row, and each press is one undo step. All of these
are rebindable Timeline actions, claimed only by a focused track row.
