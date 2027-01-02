# Point editing: one key and mouse map for every editor with ordered dots

Every editor whose points sit in order along a line follows the same keys, so what works in one works in the others.
The keys act only while that editor has keyboard focus and are fixed (not rebindable actions), like Delete and Escape
on the piano roll. Shortcut table of the app-level commands: [`shortcuts.md`](shortcuts.md).

## Who follows it

| Editor | Where | Notes |
|---|---|---|
| Curve editor (`CurveEditorComponent`) | Envelope and LFO card curves, the Custom filter and LFO shape window | Free mode takes every key; a Fixed (envelope-shaped) curve has no insert, duplicate, paste or delete, and a pinned axis never moves. [`layout/visualizers.md`](../layout/visualizers.md) |
| Automation and modulation lanes (`AutomationLaneEditor`) | Under each track | Points have a beat and a value; insert needs a next point. [`timeline/automation.md`](../timeline/automation.md) |
| Mod curve editor (`ModCurveEditorView`, a `CurveEditorComponent` writing through its edit target) | The attenuverter's response curve | The curve editor's keys and mouse; the second press of a double-click on empty space or the line adds a dot, double-click a dot removes it, and a right-click on a dot opens the shared point menu (Delete Point) at it. |
| EQ curve (`EQCurveComponent`) | The Parametric EQ card and window | Points are the enabled bands (frequency along the line, gain up it); a band is "removed" by switching it off. Box select, Shift+Left/Right, Cmd+A, held Alt+arrows (glide, diagonal, one undo step) and Delete selecting the next band (the next chip in creation order, else the previous one, from the curve, from a focused chip with the keys moving to the next chip, and from a dot double-click, a chip's cross or the Delete band menu) follow the map below; Cmd+Z brings the band back selected and Cmd+Shift+Z hands the selection on again; the selection is the shared model keyed by band slot and run on each band's rank in frequency. Left/Right pick across all 24 slots (a band that is off can be picked and brought back with Return). Backspace (the rebindable remove action) is Delete: the next band takes the selection; Return is the on/off toggle (it switches the selected band off, leaving it drawn faint, and on again). Right-click on a dot has "Delete band" in its popover. With a band chip focused, every other EQ key (Option+arrows, Up/Down, S, T, +, Cmd+D) acts on that chip's band. Cmd+D copies a band two semitones up; there is no copy/paste or Ctrl+T. [`layout/visualizers.md`](../layout/visualizers.md#eqcurvecomponent) |

**The exception: the morph map.** It is a 2D map with no left-to-right order, so it keeps its own keys: the arrows move
the focused dot (Shift: a bigger step; held, they glide on; two held at once move it diagonally), and Tab steps to the
next dot. Ctrl+T on a dot adds a shape
halfway between it and the next dot in the list; on the last dot, which has no next one, it adds a shape in the
emptiest spot, as the Add shape button does. Cmd+D on a dot duplicates its shape next to it. Each is one undo step and
the new dot is selected and focused; with the shape list full nothing is added and the window says so under the map
("No room for another shape"). Every other dot keeps its colour: a shape's colour belongs to the shape, not to its
place in the list. The same goes for a curve: a Ctrl+T it cannot act on says why ("Pick a point first", "No room after
this point", "No room: the curve has the most points it can hold") in the shape window. See
[`modules/custom-filter.md`](../modules/custom-filter.md).

## The keys

| Key | Effect |
|---|---|
| Left / Right | Pick the previous / next dot. The cursor and the selection move to it; nothing moves in time. With nothing picked, the first press lands on the nearest end |
| Shift+Left / Shift+Right | Extend the selection one dot toward that side (the cursor moves with it) |
| Alt+Left / Alt+Right | Move the selection in time; a single dot stops at its neighbour's position (a clean vertical line in a curve, one tick short in a lane) instead of passing it (a grid step with snap on, else a small step: four pixels in a lane; on a grid of explicit lines, such as the Filter shape window's Notes or Harmonics, the step goes to the next line that snaps, past the dotted out-of-key notes). Hold the key and it glides, one undo step; with snap on a hold steps at most 12 grid steps a second and the value tooltip stays on the dot ([`timeline/automation-points.md`](../timeline/automation-points.md#keyboard-moves)) |
| Alt+Up / Alt+Down | Move the selection's value (holding glides, like Alt+Left / Right) |
| Option-drag, Alt+Shift+Left / Right | The pass gesture: the one dot moves past its neighbour and re-sorts, as a plain move used to. Hold Option during a mouse drag, or press Alt+Shift+arrows with one dot selected (in a lane two or more selected dots stretch instead). Without it a dragged or keyed dot stops at the neighbour in every dot editor (curve, shape window, mod curve, automation lane); a lane's group drag stops at an unselected neighbour too |
| Two arrows held | Diagonal: hold Alt+Right, then also Up, and time and value move at once; let one go and the other carries on alone. The whole hold, both keys, is one undo step (`KeyHold` glides each axis on its own) |
| Ctrl+Shift+arrows | The fine move: a fifth of the step in the curve editor, a quarter in a lane, never snapped. It is the physical Control key with Shift (no Option, no Cmd on the Mac), decoded once by `isFineChord` in `PointEditorKeys.h`, so every point editor on the shared map reads it the same. Holding it glides finely; Ctrl+Shift+Right then Up moves in both. Alt+Shift+arrows with one dot selected are the pass move (below); in a lane with two or more points selected they stretch or scale the selection ([`timeline/automation.md`](../timeline/automation-points.md#stretching-a-selection)) |
| Ctrl+Alt+Left / Right, Ctrl+Alt+Up / Down | Scale the selection about its middle, a tenth per press: Right / Up spreads the dots apart, Left / Down pulls them together (Right / Left in time, Up / Down in value; Shift: a fiftieth). Needs two or more dots. In time the order is kept: the block stops at an unselected neighbour (never pushing it), at the start of the lane or curve, and before two dots would meet; in value each dot stops at its own range edge. One undo step per press; a press that changes nothing opens none. The Mac chord is Control+Option (plain Control+arrows belong to Mission Control); a Fixed curve scales values only |
| Up / Down | Move the selection's value (the same step as Alt+Up / Down). A lane also takes Shift+Up / Down for a coarse step. With nothing selected the key is left to the app |
| Cmd+A | Select every dot that can move |
| Cmd+C / Cmd+V | Copy the selection; paste it at the cursor (the curve editor) or at the transport position (a lane) |
| Cmd+D | Duplicate the selection; the copies become the selection (on the morph map: the focused dot's shape). Where they start is the Timeline preference Duplicate points: right after the last dot (default, one tick past it), one dot-spacing after, or the next grid line after the selection ([`timeline/automation-points.md`](../timeline/automation-points.md#duplicating)) |
| Ctrl+T | Insert a new dot halfway between the cursor dot and the next one (value: the midpoint of the two); the new dot becomes the selection and the cursor. A curve's last dot has no room after it (the range ends there) and a lane's last point has no next one, so the key does nothing there |
| Delete / Backspace | Remove the selection; the point after it (else the last one left) becomes the selection, in a curve and in a lane (on the EQ curve both switch the band off and select the next chip along; Return is the toggle). On the morph map no other dot is selected: the cursor is, and the curve shows the blend |
| Cmd+Z | Undo. Every press above that changes something is exactly one undo step; a press that changes nothing (a clamped end, a pinned axis, a full curve) opens none. Cmd+Z of a delete brings the point back selected, the cursor on it (all of them when several went), in every editor with an undo manager (lane, curve editors, morph map, EQ band); Cmd+Shift+Z deletes it again and the selection goes where Delete put it; a returned point off screen brings the lane's view to it |

**Corners and smooth points.** The LFO shape window and the ["Draw or type" box](../layout/shape-formula.md#the-box) also
take `C`: it makes the selected dots smooth (round) or corners (square), and with both kinds selected all of them smooth
first. The first and last dots are always corners. A right-click on a dot, or the menu key, offers the same, a position to
type and Delete. Other curve editors leave `C` to the app.

**Ctrl+T is the physical Control key.** On the Mac it is distinct from Cmd, so it never collides with the app's
Cmd+T (Add Track). Off the Mac Cmd is Ctrl, so the same flag stands for both and Ctrl+T inserts while the editor has
focus (Add Track is Ctrl+Alt+T there). The focused editor sees a key before the app's shortcut table does, so a rebound
app shortcut on Ctrl+T loses to the insert while an editor has focus and wins everywhere else.

The shared test of the map is one typed suite run against both editors through a small adapter per editor:
`Tests/UI/Layout/PointEditing/PointEditorSharedKeyTests.cpp` (the pure model's own tests sit beside it in
`PointEditingModelTests.cpp`). The mouse gestures have the same kind of guard, `PointEditorSharedMouseTests.cpp`: box
select (plain, additive, bare click, marquee painted, move after it) runs on both editors, so a gesture added to one
editor and not the other fails there.

**Every point editor's tooltip shows the fine move**, built by `fineChordLabel()` in `PointEditorKeys.h` (the Mac's
modifier glyphs, words elsewhere; `moveChordLabel()` beside it spells Alt+arrows the same way). The chord is fixed, so
the label is too. A tip that a host sets over a curve editor's own (the shape window, the Filter card's curve) includes
it as well (while a Draw pen is on, the tip describes the pen instead). In a window that zooms the curve's tip also names
the zoom-in key, and the scroll bar's tip the zoom-out and show-all keys: one tip may not pass 90 characters. `PointEditorTooltipTests.cpp` walks the rows of the behaviour matrix below and fails one whose tooltip
lacks it; the morph map, which has no fine move, is exempt.

## The shared model

Both editors run on one pure model in `Source/UI/Layout/PointEditing/` (no components, no doc), so a fix or a new key
lands in both at once:

| Part | File | What it owns |
|---|---|---|
| Keys | `PointEditorKeys.h` | `pointKeyAction` decodes a key press into one action of the map above (pick, extend, value, move, scale, select all, copy, paste, duplicate, insert, remove, clear); `isInsertPointKey` holds the Ctrl+T rule |
| Selection | `PointSelectionModel.{h,cpp}` | The selected set (ascending), the cursor and the anchor, keyed by node index in the curve editor and by beat in a lane, and what Left/Right, Shift+Left/Right and Cmd+A do to them |
| Box select | `PointBoxSelect.{h,cpp}` | The press-drag-release rectangle on empty space, the additive flag, a bare click, and the marquee paint |
| Scale | `PointScale.{h,cpp}` | The Ctrl+Alt+arrows maths: the step (`pointScaleFactor`), values scaled about the middle with a clamp per dot, positions scaled as one block that keeps its order and its neighbours (`scalePositionsAbout`). The curve editor's glue is `CurveEditorScale.cpp`, a lane's `AutomationLaneEditor::scaleKey` |
| Group move | `PointGroupMove.{h,cpp}` | How far each moving dot may go (`roomWithin`, `roomBetweenNeighbours`) and the one delta the block moves by (`clampGroupDelta`) |
| Clipboard | `PointClipboard.h` | The copy/paste/duplicate payload: one entry per dot as its offset from the earliest, its value and the editor's extra data (a curve bend, a lane point's tension and curve) |
| Duplicate placement | `PointEditorDuplicate.{h,cpp}` (one level up, in `Layout/`) | Where Cmd+D puts the copies (the Duplicate points preference) |

The editors keep only their glue: the curve editor in `CurveEditorSelection.cpp`, `CurveEditorKeyboard.cpp` and
`CurveEditorClipboard.cpp`; a lane in `LanePointSelection` (the model plus its box-select glue and repaints) and
`AutomationLaneEditorPoints.cpp`. The keyboard glide, the selection-box ease and the undo glides are unchanged on top.

**Adding a key once:** add its `Kind` and decoding to `pointKeyAction`, then a `case` in each editor's switch
(`CurveEditorComponent::keyPressed`, `AutomationLaneEditor::handleSelectionKey`), and a case to the shared suite.

### Where the editors differ

Each editor declares one `PointSelectionRules` constant (`CurveEditorComponent::kSelectionRules`,
`LanePointSelection::kRules`); unifying a row is changing one field and the tests that pin it.

| Rule | Curve editor | Lane |
|---|---|---|
| First Left/Right with no cursor | The first dot either way | The nearest end |
| Plain arrow at the last dot | Changes nothing | Collapses the selection onto the cursor |
| Shift+Left/Right | Selects the range from the anchor to the cursor, so reversing shrinks it | Adds the next dot past the selection's end, never shrinks |
| Cmd+A cursor | Kept if selected, else the last dot | Kept, else the first dot |

Outside the rules: a lane's block move stops at beat 0 and, unless Option is held (the pass gesture), at the nearest unmoved dot, one tick short of it; held Option it passes other dots and never deletes one: a move (mouse drag, held keys or nudge) that would land on another dot's beat settles one
tick (1/960 beat) beside that dot on the side it came from, so both stay (paste, duplicate and a typed value still
replace a dot on the same beat). The curve's stops at unmoving neighbours and clamps the level as a group; a lane leaves
Cmd+A/C/V/D to the app's commands and Escape and Delete only act without modifiers.

## Zoom

The editor **windows** zoom along the line, for edits finer than a pixel at fit: the LFO and Custom filter **Edit
shapes** window, the enlarged mod curve window and the EQ window. Only the horizontal axis zooms, from fit (1x) to 64x.

| Gesture or key | Effect |
|---|---|
| Cmd+wheel, trackpad pinch | Zoom at the pointer: what is under it stays under it. The wheel follows the "Scroll up to zoom in" preference |
| Shift+wheel, a sideways swipe | Pan |
| Cmd+= / Cmd+- | Zoom in / out round the selected dot when it is in view, else the middle (the app's own Zoom In / Zoom Out keys, so a rebind applies here) |
| Cmd+Shift+0 | Show all (`pointEditorZoomFit`, rebindable; Cmd+0 is Focus Main View) |
| Drag a dot, a bend, a box or a pen to the edge | The zoomed view scrolls under it |
| The thin bar under the plot | Shows which part is in view, drag it to pan; only there while zoomed |

- A plain vertical wheel keeps what it did (the EQ's Q).
- **On a card** nothing zooms but the canvas: the editor leaves Cmd+wheel and the pinch to it. The morph map (two
  dimensions, and its wheel is a shape's depth) and the timeline's lanes (they follow the timeline's zoom) have no zoom
  of their own.
- **A dot you cannot see is brought into view**: picked or moved by key, added by Ctrl+T or paste, or back by undo.
- Zoom is how you look, not what you made: no undo step, no unsaved mark, nothing saved. The view is back at fit when the
  window shows another curve.
- The wheel, the pinch and the bar follow the hand; a key, a fit and a reveal glide (160 ms, at once under Reduce Motion
  or Animations Off).

**How it is built** (`Source/UI/Layout/PointEditing/`): `PointViewZoom.h` is the pure window on a 0..1 axis,
`PointZoomView` what moves it (gestures, keys, glide, reveal, edge scroll) and `PointZoomBar` the bar. An editor converts
through **one** mapping that holds the view: `CurveEditorGeometry` for the curve editor, `EQCurveComponent::xForFreq` /
`freqAtX` over `axisArea()` for the EQ. Never work out a place from `getWidth()`: it is right at fit and wrong zoomed in.
What a gesture holds in pixels (a box corner, a grab offset) is moved by the editor's `viewChanged` when the view moves
under it. The matrix's `zoom` cell and `EveryEditorThatZoomsEditsTheSameWayZoomedIn` guard both.

## Crowded dots

**No dot is ever hidden.** Dots with room have their full size; from 7 px to the nearest neighbour down to 3 px they
ease to a 2.5 px radius, and a run packed closer than that on toward the line's own width, so the densest shape reads
as its curve. The size follows the distance, so zooming in grows the dots smoothly; an add, a delete, a stamp or an undo
glides to the new sizes (160 ms, at once under Reduce Motion). The hovered and the dragged dot stay full size, and so does
a selected one; only where selected dots crowd each other on both sides (a stroke just drawn is selected whole) do they
shrink like any run, measured among themselves, so the group still reads as its curve. Bend handles,
which are help and not data, fade out where they come near a dot of their segment or each other. Where dots crowd, a press takes the nearest dot, so every one can be
picked at any density. `PointCrowding.h` (pure) and `PointDotSizes` (the glide) are shared by the curve editor and the
lanes; the EQ and the morph map, with a few dots that may sit anywhere, draw them full size.

## Mouse

| Gesture | Effect |
|---|---|
| Click a dot | Select only it; on one of several selected dots a click collapses the group to it, even when the pointer wobbles a pixel or two (the move starts only past the drag threshold, so a wobbly click is no edit and no undo step); a lane does it with `pendingCollapseBeat_` in `AutomationLaneEditor::grabPoint`/`mouseDrag`/`mouseUp`, the curve editors with `pendingCollapseIndex_` |
| Shift- or Cmd-click | Add or remove it from the selection without moving it |
| Drag a selected dot | Move the whole selection |
| Double-click empty space | Add a dot on the second **press**, selected and growing in under the pointer; keep the button down and the drag moves it ([the add on the press](#the-add-on-the-second-press)) |
| Double-click a dot | Remove it (the lane types a value with Return) |
| Drag a box on empty space (lanes and curve editor) | Select the dots inside it, replacing the selection; the box is drawn in the accent colour while you drag |
| Shift-, Cmd- or Ctrl-drag a box | Add the dots inside it to the selection |
| A box over several dots | The cursor (the dot the keys and the status follow) is the dot the box took in last, from whichever side it grew (`PointBoxSelect::lastEntered`, set by `LanePointSelection::dragTo` in a lane), and the box (like a Shift-click) leaves no anchor, so Shift+arrow adds the next dot past the group on that side, keeps every picked dot and never fills in one that was left out; no single-dot value readout stays on a group (the EQ shows one only for a hovered dot or chip, a dragged dot, or a single band changed in the last second, never for a selection alone, and fades it; the matrix cell `readout-visibility`) |
| Click elsewhere in the editor's card or window (EQ) | A press that is not on the curve or a control (button, chip, knob) ends a group selection but keeps the selected band, whose chip stays open: the open chip follows the selected band, never focus or a stray click |
| Click empty space without dragging | Clear the selection |
| Drag the line between two dots (lane; the curve editor's bend handle) | Bend the segment so the curve follows the pointer; a lane segment dragged all the way toward its start value and 12 px more becomes a Hold ([`timeline/automation-points.md`](../timeline/automation-points.md#bending-a-segment)) |

Alt+arrows then move the boxed dots together and Cmd+Z undoes that move in one step. The box is a mouse shortcut for
what Shift+Left/Right already do from the keyboard (extend the selection one dot at a time), so nothing needs a
mouse. In a Fixed (envelope-shaped) curve only dots that can move are boxed; a pinned dot never joins the selection.
The morph map is out of scope: it keeps a single selected dot and has no box. The gesture is the shared
`PointBoxSelect` (`Source/UI/Layout/PointEditing/`): it owns the rectangle, the pending click and the marquee, and each
editor only answers which dots lie inside it (a lane by beat, the curve editor by node index at the drawn position).

Everything drawn around a dot (its selection ring or halo, the keyboard focus ring, a morph dot's focus stop, a lane's
selection box) follows the dot where it is drawn: under the pointer during a drag, at the preview during a key hold,
and along the glide of a step, undo or redo, never at the old place. A lane takes both from one place
(`AutomationLaneEditorDrawnPoints.cpp`); the guard is `PointMarkersFollowTheDot` (`Tests/UI/Layout/PointMarkers/`),
which records every marker painted and fails one left off the dot.

### The add on the second press

Every editor adds in `mouseDown`, not in `mouseDoubleClick`, through one helper
(`Source/UI/Layout/PointEditing/DoubleClickPress.h`); each adds the point in its `add*OnPress` / `beginPressAdd` method.

- **Empty space** is every spot off a dot (in the curve editor also off a bend handle): the second press on a lane's
  curve, flat line or stretch box adds instead of bending or moving. The first click there does what a click does.
- **One undo step** for the add and its drag. The curve editor, the EQ and the morph map open their gesture before the
  add and the release closes it. A lane shows the new point while it is held (`lanePoints()`) and writes it to the
  document once, on release, where it was dropped; that is one edit for every host, the tempo lane included. Escape
  before the release takes it back.
- **A wobble is not a drag**: the dot stays where it was put until the pointer is 4 px away, measured as distance,
  because JUCE's own "was dragged" also turns true for a press held still. A drag moves a dot that is still growing in;
  it does not restart the growth.
- **Two quick drags from one spot are not a double-click.** JUCE counts the second press as one, so
  `DoubleClickPress` remembers that the first press was a drag.
- **JUCE still sends `mouseDoubleClick`** after the second release (and again for a third click), where the hit test
  finds the new dot. `DoubleClickPress::isHandled` swallows those, so the dot is neither deleted nor added twice.
- **An owner that takes the double-click itself** (the LFO and Filter cards open their shape window when there are
  several shapes; the EQ card's margin opens the EQ window) says so at the press, without acting
  (`CurveEditorComponent::takesEmptyDoubleClick`), and acts once both clicks are done.
- Pens, the eraser and the Range tool use their presses themselves and are unchanged.
- An amount row with no lane yet hands the second press to its curve editor, so its first point is held the same way.

### Draw tools in the shape windows

The Filter's and the LFO's shape windows add a pen to the curve editor (the Draw button,
[custom-filter.md](../modules/custom-filter.md#shape-editor-window)). With a pen chosen, a press on the curve is a
stroke (`CurveDrawGesture`), not a point drag: the double-click add and the hover handles are off, and everything else
(arrows, Ctrl+T, Delete, Cmd+C/V/D) still edits points from the keyboard. Escape during a drag cancels it; Enter applies
the pen to the selected stretch. The digits 1 to 7 pick the tool (1 is Select, the plain cursor;
[shortcuts](shortcuts-shape-editor.md)). With a periodic pen and the grid Off, Option held during a drag turns up/down into the
cycle count and `[` / `]` step it (`CurveDrawGesture::stepCount`); the width it leaves is remembered for the next stroke.
On a pitch grid with Snap on, a periodic pen puts one peak on each snappable line in the stretch (`drawPeaks`).
The pointer over the curve shows the pen: a periodic shape (Sine, Triangle, Saw, Square) shows its own icon with the hot
spot at the start of the stroke, the other pens the pen icon; the same cursor as a timeline lane
([edit-tools.md](../timeline/edit-tools.md#tool-cursors)).

## Adding a new point editor

1. Order the dots along one axis; if they have none (a 2D map), say so here and keep the arrows for moving.
2. Take the keys from the table above, nothing else for the same job: Left/Right pick, Alt+arrows move, Up/Down change
   the value, Ctrl+T inserts (decode with `pointKeyAction` in `UI/Layout/PointEditing/PointEditorKeys.h`, whose
   `isInsertPointKey` keeps the Mac and
   non-Mac Control rules in one place).
3. One press is one undo step; open no gesture for a press that changes nothing.
4. Make it a Tab stop with `paintFocusRing` (around the cursor dot where it is drawn), a `setTitle` name, a tooltip (with
   `fineChordLabel()`) and a screen-reader description that list the
   keys ([`development/accessibility.md`](../development/accessibility.md)), and read the cursor dot aloud.
5. Run on the shared model (selection, group move, clipboard) with its own `PointSelectionRules`, add the editor to
   the tables above, an adapter to the shared suite's `PointEditorTypes` and an entry to `pointSurfaces()` in
   `PointMarkersFollowTheDotTests.cpp`.
6. Add it to the behaviour matrix below, or the discovery test fails by name.

## The behaviour matrix

`PointEditorBehaviourMatrixTests.cpp` (`Tests/UI/Layout/PointEditing/`) drives every point editor through the same
script with real key and mouse events: box select, Shift+Left/Right extend, Alt+arrows move (one undo step) and
Up/Down value, one tap moving no more than the editor's `tapLimit()` (`tap-is-fine`: the first keyboard step stays fine; the EQ curve's is a tenth of a semitone and 0.1 dB), held-key glide, two held arrows moving diagonally, Cmd+D duplicate, Delete moving the selection to the
next point (the morph map: to its cursor; and, where points are numbered slots, `delete-next-renumbered`: the next along the axis, not the next slot), double-click on empty space adding a point before the second release, once, also for a triple click (`double-click-add`), a held second press dragging it in the same undo step (`double-click-add-then-drag`), a double-click on a dot removing it (`double-click-delete`), the drawn line gliding between its old and new shape on a Delete and a double-click add (`line-eases-on-add-delete`, through the driver's `LineHooks`: an editor that draws a line joins by giving its drawn line and glide clock; the EQ curve, drawn from bands, and the morph map, which draws no line, are not applicable), right-click on a point opening a menu at it, dragging the middle of a rising and of a falling segment so the curve
follows the pointer (`segment-drag-follows`, `SegmentBendDrag.h`; the EQ curve and the morph map have no segment),
the cursor a box leaves on the dot it took in last (`box-cursor-last-added`), a wobbly click on one of a group picking just it (`click-one-of-group`), and edge scroll (editors that scroll). A cell is a pass, listed `NotApplicable` with its reason, or listed in `kMissingBehaviours`
with its ticket; that list only shrinks (a listed cell that now passes fails the test until it is removed). The
grid is printed on every run.

`PointEditorDiscoveryTests.cpp` finds the editors itself: every component class under `Source/UI` that derives from
`juce::Component` and uses the shared model (`PointSelectionModel`, `LanePointSelection`, `PointBoxSelect`,
`PointClipboard`, `pointKeyAction`), calls `addBreakpoint`, `addPointAt`, `dragBandTo` or `onAddAt`, or overrides
`mouseDrag` and hit-tests dots, nodes, bands or points, must be a matrix row or be named in `kNotPointEditors` with the
reason it edits no points.

## Snap

- **Snap lands on the line.** With Snap on, a dot dropped on a grid line sits exactly on it, and two dots on one line leave
  the grid where it was: a stretch of the curve between two dots on the same x draws as a straight step, never a plateau
  that would take width from the other cells (`ModuleComponentFilterCurveViewTests`, the curve editor guards).
- **J toggles Snap** in the curve window and the Filter shape editor, as on the timeline: the Snap button lights (the one
  Snap button in the shape editor, which covers both directions), the grid follows and a short "Snap on" / "Snap off" shows (the window's hint line; the
  shape editor's status line). The shape editor says why when the Grid and the Level are both Off ("Snap has no lines to
  land on"). The key is the app's `timelineSnapToggle` binding (a rebind follows, and the tooltip names it); a pop-out
  handles it itself and never flips the timeline's Snap (`WindowSnapKey`, `AppShortcutRelay.h`).
