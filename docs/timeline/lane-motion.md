# Lane motion

How the automation lanes under an open track move when something in them comes, goes or is put back. The general
rules are in [animation](../layout/animation.md#motion-rules); the lanes themselves in [automation](automation.md).

## Lane blocks and modulator rows

A lane block (a lane row plus its modulator rows) never jumps in or out of an open track: `TimelineAutomationLanes`
runs one shared grow / shrink tween for them (`TimelineAutomationLanesBlockMotion.cpp`, one `AnimationDriver`, 160 ms
`easeOutCubic`, every tween in flight retargeted from where it stands when another starts).

- **Arriving.** A lane that appears in a track that was already open (Duplicate, Move to track, Add automation, an undo
  bringing one back) grows from no height to its full height; its header, rows and curve are cut at the block's
  growing bottom edge, never squashed. A new routing's modulator row (Add modulator, a row dropped on this lane) grows
  the same way while it fades in.
- **Leaving.** A lane that leaves an open track (Delete lane, Move to track, an undo taking it away) is replaced by a
  picture of its block taken just before it went (`BlockPicture`), which shrinks and fades in its old place and is
  dropped when the gap has closed. A modulator row whose routing went (Remove modulator, an undo) goes at once and is
  replaced the same way: pictures of its header row and band (`pictureOf`) fade out in a gap that closes in its old
  slot, cut by the gap rather than squashed, and the rows below slide up with it. A live row shrunk with the gap laid
  its controls out again every frame, squashing its menus and pushing its Sync toggle out of the row. The pictures are
  deleted as soon as both have ended: the gap's end (`landBlockMotion`) or, where only the fade runs (Reduce Motion),
  the fade's end on the next message-loop turn (`leavingSweep_`). Each move and the hiding repaint where they last
  stood, so nothing of them stays on screen.
- **A row dropped on another lane** (the modulator row drag) is both at once: it grows in at the slot it was dropped in,
  and its old lane's gap closes, so neither lane block and nothing below jumps. Its old row is not drawn fading in the
  old slot (`droppedRoutingKey_` hides it at once): it is the row growing in the new one. The undo moves it back the
  same way.
- **A row's height changing.** A lane row's or modulator row's height scale set by a key step (Alt+= / Alt+-, or
  Left / Right on a modulator row), the double-click reset or an undo or redo eases to the new height on the same block clock (`heightTweens_`, from the
  height drawn now, 160 ms `easeOutCubic`; `noteRowHeightChanges` in `TimelineAutomationLanesHeight.cpp`), so the rows
  and tracks below glide instead of popping. A drag's own preview follows the pointer and its release eases nothing; a
  project load, Reduce Motion and Animations Off land at once. A modulator row's second line fades with the height drawn,
  so it has no motion of its own.
- A track's empty **+ Add automation…** row gives up its height on the same clock as the first lane grows in, and
  takes it back as the last one leaves, so the rows below never step.
- Every height feeds `extraHeights()`, so the track headers and lanes below glide through the usual `onLayoutChanged`
  layout, frame by frame.
- Loading a project, a lane turning into a modulator's amount band, or a lane that comes and
  goes within one change (never drawn) lands at once. (A track opening or folding has [its own motion](#opening-and-folding-a-track).) So does everything under Reduce Motion, Animations Off or with
  the timeline not showing (`canAnimateBlocks`).
- Tests force the path with `FadeAnimateGuard` and step it with `stepBlockMotionForTest`
  (`AutomationLanesBlockMotionTests.cpp`).

## Opening and folding a track

A track's fold arrow, the A key and anything that opens a track to show a lane (`setExpanded`) grow its fold-out open
and fold it shut (`TimelineAutomationLanesFold.cpp`, the block clock). The track's extra height is its full height
times the share shown, and everything in it (lane and modulator headers, headings, the add row, curves and bands) is cut
at that bottom edge, so the rows below glide. The small "+" fades instead of being cut. A folding track keeps its rows
until it has closed; a second press mid-motion turns round from where it is. The signal is the asked-for fold itself,
never a track missing from the last sync, so a project load lands at once and a folder's tracks keep the folder's own
fold.

**A lane made where it cannot be seen yet.** Automate with the dock closed, or on the Mixer tab, adds the lane before
the Timeline shows. A new lane on a track that is already open is held at no height (`holdLane`) and released by
`showAutomationLane` once the dock has settled and the Timeline tab has faded in, so it grows in view; a dock closed again first releases it too.

**Scroll.** `showAutomationLane` measures where the lane will end up (`setMeasuringAtRest`) and, while rows are still
growing, steps the scroll on the same tween (`onBlockFrame`), so it never outruns the content; with nothing growing it
glides like the wheel. A hand on the wheel cancels it.

## Undo and redo glide

Cmd+Z and Cmd+Shift+Z of a reorder glide like the move itself did ([the rule](../layout/animation.md#undo-and-redo-glide)):

- **A lane moved within its track** (a header drag, Alt+Up/Down). `sync()` sees `AppUndoManager::isRestoring()`, and
  when a track's shown lanes are the same set in a new order, `glideLanesReorderedByRestore` starts each block where its
  header stood and `release()`s the lane drag's `ReorderDragAnimator` to the restored slots (headers only, as a drop
  does), mirroring the track rows' `glideTrackRowsFrom`.
- **A modulator row moved within its lane** (Alt+Up/Down, a drag). The rows are held during the restore and
  re-derived once it has settled; that refresh notes where each row stood before `permuteModulators` puts it in its
  restored slot, and `glideModulatorRows` then slides them there (160 ms `easeOutCubic`).
- Both land at once under Reduce Motion, Animations Off or with the timeline not showing. Tests pin the lane glide's
  clock (`setLaneGlideClockForTest`) and step the row glide by hand (`AutomationLanesUndoGlideTests.cpp`).

## Lanes that change home

A lane or Patch heading whose place changes glides there (`TimelineAutomationLanesPatch.cpp`, the block clock's
160 ms `easeOutCubic`). A lane that moves to another track leaves a closing gap behind, grows into its new slot
and is drawn whole on the way, over the
blocks it only pushes aside. Its colour blends from the old track's to the new one's on the same clock, and back
on undo. Under Patch, blocks displaced by a reassigned or re-sorted heading glide at full
height; a new heading grows from nothing. A second change mid-glide starts from where the block is drawn, and an
undo or redo glides back. A plain lane reorder keeps [its own glide](../layout/animation.md#reorder-drag). A
project load, Reduce Motion and Animations Off place everything at once.

## The add row's two looks

A track's "+ Add automation..." row becomes a small "+" once the track has a lane, and back again when its last
lane goes. The two looks cross-fade (`AddAutomationRow::placeAs`, `FadeVisibility`'s fade-out): the old one
fades where it stood while the new one comes up.
