# Undo History

The Undo History is a full-height side panel at the right of the canvas (left of the AI panel) that lists every step
the project's undo stack holds, newest on top, each by a plain name ("Move clip", "Add track", "Change
Cutoff"). Clicking a row, or arrowing to it and pressing Return, takes the project to that step in one go.
Open it with **Opt+Cmd+Z** (`toggleUndoHistory`, "Show Undo History", rebindable), the **Edit** menu, or
the command palette; Escape or the close button hides it.

It works the way Logic's Undo History window and Cubase's Edit History dialog do:

- A row means "the project as this step left it". The ticked row is where the project is now.
- A click on an older row undoes every step above it. Those steps stay listed, **dimmed**, and Redo
  (Cmd+Shift+Z) still brings them back one at a time; a click on a dimmed row redoes up to it.
- A new edit after a jump drops the dimmed steps, as Redo would lose them anyway. They fade out while
  their slots close.
- The bottom row, **Start**, is the state before the oldest step the history still holds.

The panel is session-only: it starts closed each launch and is never saved with the project.

## Pieces

| Piece | Job |
|-------|-----|
| `AppUndoManager::getHistory()` (`AppUndoManagerHistory.cpp`) | the done steps (oldest first) and the undone ones (next redo first), each `{id, label, detail}` |
| `AppUndoManager::jumpBy(n)` | `n` redos (positive) or undos (negative) as one restore; returns the steps moved |
| `AppUndoManagerStepLabels.{h,cpp}` | the name of a step, worked out from its before/after documents |
| `UI/Chrome/UndoHistory/UndoHistoryRows.{h,cpp}` | the rows from a history, and the jump a row asks for (no components) |
| `UI/Chrome/UndoHistory/UndoHistoryPanel.{h,cpp}` | the panel: a title strip with a close button over the shared list rows (`ModMatrixPicker`, as the command palette and the AI chat history use) |
| `MainComponentUndoHistory.h` (defined in `MainComponentPanels.cpp`) | builds the panel, toggles it, lays it out and slides it |

## Frame

A 1 px `panelEdgeColour` edge runs along the panel's left side and top, where it meets the canvas and the toolbar, as
on the other side panels. The list is flat (`ModMatrixPicker::setFlat`): no card of its own inside the panel, the
search field a plain line under the title ([search field](search-field.md)) and one divider before the rows, so the
panel's focus outline is the only frame. The picker in a popover or the command palette keeps its card and pill.

## How a step gets its name

Every step goes through `AppUndoManager::performAction`, which writes the step's name into JUCE's
transaction name as `text␟detail␟weight␟id` (`undo_label::encode`). Each record function passes a label:
graph snapshots diff the node, cable and modulation lists (`forGraph`), timeline snapshots diff tracks,
clips, notes, lanes and markers (`forTimeline`), macro snapshots diff the macro list and who sits in which macro (`forMacros`), and the
delta steps name themselves (`forParameter` reads the parameter's own name from the live graph,
`forPosition`, `forNodeState`, `forTransport`, pan law, mixer view, controller assignments).

Nodes the editor adds and removes by itself (a macro's port jacks, its snapshots store, a modulation's
attenuverter) never name a step, and a cable that runs through port jacks counts as one cable.

A step that changed the graph and the macros is named by what the user did (`forGraphAndMacros`). A real module
added or deleted wins ("Add module", "Delete 2 modules"). Otherwise a change of which macro something sits in does:
"Group into macro", "Add to macro", "Move to macro", "Remove from macro", "Ungroup macro" (taking every module out
dissolves the macro, so it reads "Ungroup macro"), with the module's name for one and the macro's for several. A
connected or removed cable comes next, then what the macro itself changed ("Edit macro ports").

Any other transaction of several actions keeps the label with the highest weight (adding a track beats the cable
it wired), and a transaction its caller named ("AI patch") keeps that name. A name the manager did not
write decodes as its own label, so nothing ever lists blank; "Edit" is the last fallback.

The id is a per-session counter given to the step when it is first pushed. It survives undo and redo, so
the list keys its rows by it and a refresh keeps every row's place.

## One jump, one restore

`jumpBy` runs every step inside one restore bracket (`applyHistorySteps`): the before and after restore
hooks fire once, the canvas glide scope captures the cards once and slides them once from where they
were to where they land, the cable retract and hull glide run once, and the edit serial and restore
serial move by one. So the window title turns dirty once and the timeline reconciles once, however far
the jump goes. A step that fails to undo stops the jump there (JUCE clears the history on a failed undo).

The cost is the restores themselves: each step's snapshot is applied in turn, but the settle work
(reconcile, glide, hooks) runs once. On the Load test project grown from 20 to 40 tracks by 20 duplicates,
a jump back over all 20 takes 121 ms against 340 ms for the same 20 single undos (2026-12-20, M-series Mac;
`PROFILE_JUMP=1 PROFILE_DUPLICATE=20` on `ChannelFlowTest.DISABLED_LoadTestProjectProfile`).

## Motion

- The panel slides in from the right on the window's shared panel driver (190 ms, `PanelSlide` in
  [animation](animation.md#panelslide)), with the library, AI panel and bottom dock. Its content keeps its
  full width while it slides, so opening reveals it.
- A new step grows in at the top (the list refreshes in place on every undo-manager change).
- A row that turns dimmed or plain fades its text colour across (`SwitchGlide`, the same easing as the
  switch rows of the command palette).
- A dropped redo row fades out while its slot closes (`ModMatrixPicker::keepLeavingRows`).
- The tick moves with the shared tick fade.

## Keyboard and screen readers

- Opening hands the keys to the list's search field; Up/Down move the highlight, Return jumps, typing
  filters the steps by name, Escape closes the panel and returns the keys to the main view.
- The panel is the `undoHistory` focus region (after the AI panel in the Tab cycle; Tab never opens it). It
  draws the one focus ring: the list inside turns its own off (`ModMatrixPicker::setPaintsFocusOutline`).
- Each row's accessible name is its text and detail, plus ", current step" or ", undone".
- The close button's tooltip names the live key, and holding Cmd shows its key cap like the toolbar's.

## Tests

`Tests/Project/UndoRedo/UndoRedoHistoryJumpTests.cpp` (a jump equals N single undos or redos, one
restore, redo after a jump, stable ids), `UndoRedoStepLabelTests.cpp` (every kind of step names what it
did), `UndoRedoMacroLabelTests.cpp` (every macro gesture, one step each), `Tests/UI/Chrome/UndoHistoryPanelTests.cpp` (rows, the jump a pick makes, dimming, the keyboard
path, teardown with the keys in the list). The keyboard-reach, global-key and layout-gap sweeps open the
panel; the layout-gap sweep judges it in a pass of its own, with the other regions judged while it is
closed, because the Timeline's transport bar has no narrow layout yet. Scenario:
`Tools/ui-verify/scenarios/undo-history-jump.yaml`.
