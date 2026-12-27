# Selecting several insert or send rows

**Shift+Up / Shift+Down** in a mixer strip's [row walk](panel.md#keyboard-walk-through-the-send-and-insert-rows) select
neighbouring rows of one list, as Shift+Left / Shift+Right do across the strips: the row the first press leaves is the
anchor, the keys (and the ring) go with the moving end, and the selection shrinks back over the anchor and out the other
side. It stops at the list's ends, so it never spans the inserts and the sends, and never takes "+ Insert". On that row,
the EQ, the Output chip and Master's loudness the keys are swallowed. The chords are fixed, like the strips'; with no
row focused the same keys nudge the fader. A bare Up or Down steps on from the end and selects that one row; Esc returns
to the column.

## What stays selected

The panel holds the selection (`MixerPanelRowSelection.cpp`, `MixerRowSpan`) as the row keys of its two ends, not as
indices: an insert's module uuid, a send's target bus. So after an undo or a redo the same rows are still selected,
wherever they went. When the rows are no longer neighbours (one was removed, or something came between), the selection
ends and the keys stay on the row they were on, or go to where the selection began.

## What acts on the selection

While a row is in the selection, an edit of it reaches all of them, in one undo step (`MixerRowWash::rowsActedOn`):

- **Alt+Up / Alt+Down** (and Move Up / Move Down in the menu) move the block one place. It takes the step its leading
  row could take alone, so it stops at the ends of its [run](mixer.md#reordering-inserts), and a block that spans two
  paths or a split row does not move. The row the block passes crosses it in one splice; on a split chain each row steps
  past it in turn (`moveBlockOnPath`).
- **Delete**, the X button and the menu's Remove take out every selected row (a split row is passed over).
- **B** and the row buttons (bypass, and a send's M, Pre/Post and Mono) set every row to the state the acting row turns
  to. The send level keys, Return and retargeting stay on the one row.

A left press on a row's name starts over with that row. A right press, or a press on one of its buttons, keeps a
selection the row is in, so a menu acts on what is selected; outside it, it starts over too. Dragging moves the one row.

## How it looks and reads

Selected rows are filled with the strip's selection wash (`MixerRowWash`, 14 percent accent), which fades in and out; a
rebuild hands the wash over without a blink. The row's text is kept at 4.5:1 on it. The panel's description adds ", 3
rows selected", the row tooltips name the keys (`rowKeysText`), and test mode's `mixerFocusedColumn` reports
`selectedRowCount` and `selectedRowFirst`. Tests: `Tests/UI/Mixer/MixerRowSelectionTests.cpp`.

An edit replaces the strip's column. The new column starts with the selection wash of the old one already full
(`MixerScrollCarry::selected`), and the "more below" fade at the foot of a list ends in the strip's drawn colour
(`StripBackdrop::drawnBackdrop`), so a selected strip neither blinks nor shows a dark band.
