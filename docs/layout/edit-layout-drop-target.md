# Edit Layout: the drop target

Part of [Module card layout](module-card-layout.md#editing-a-layout). What Edit Layout shows while a control is dragged,
and what a group does when its last control leaves.

## The drop target

While a control is dragged the group it would land in is the only one at full strength: every
other stacked group dims (55% of the card's surface laid over it), the target opens a **dashed slot** where the
control would land (with a faint accent wash) and a **chip** on the
slot's top edge names the group in words, "Stages" (the group's title, else its name from its id). It carries no row
or slot number: a control is placed by eye and the lit slot shows where; the drop's screen-reader announcement keeps
the position, since there it has no picture. Exactly one
landing spot is lit at every moment: the slot, or, with the pointer below the card, only the "Drop to hide" area
(every group is dimmed then and no slot is drawn). The neighbours already glide aside to make room (see [Moving between groups](module-card-layout.md#editing-a-layout)), so the
slot is the gap that opens. The dim and the slot fade in over 120 ms when the drag begins (ease out) and out when
it ends or Esc cancels it (ease in), at once under Reduce Motion or Animations Off
(`CardLayoutOnCardEditorDropTarget.cpp`; test seams `getLitSlotCountForTest`, `getDropSlotForTest`,
`getDropSlotNameForTest`, `getDimmedSectionCountForTest`). Row, mode-row, footer and tab groups are not drop
targets and never dim; a lane card's lanes are (below).

One frame, one readable label. The dashed frame is drawn where the dragged control's own outline stood (a slot of
another size takes the slot, grown 2 px), and while it is lit that outline draws only its lifted shadow: no border,
focus ring or grip under the dashes (`CardLayoutOutline::setFrameCover`, cross-faded with the frame). The chip is a
child of the editor kept in front (`CardLayoutDropChip`), so no outline, badge or picture paints over its words, and it
stays inside the card's sides. It never hides what is being arranged: it wants the slot's top edge, and when another
control's value box or caption is there (where the preview is taking it) or it would cover the slot itself, it moves to
the nearest clear place (`CardLayoutDropChip::clearSpot`; guard `OnCardDropChip`, every lane card's controls held over
every lane). Hover tips are blocked for the whole drag. The ADSR's Sync outline, which lies inside Atk's, draws only when
the mouse or keyboard is on it. Into the Out lane the lifted control keeps its full
size until the release draws it as a small knob, so there the frame reaches over the knob below. Guard:
`CardBodyOverlap.EveryLaneCardKeepsOneLandingFrameAndNoLeftoverMarksWhileAControlIsDraggedAndPlaced`.

## The groups beneath make room

A drop that grows the target (a full row wraps its last control into a new line, or the pointer is under the last row)
makes the group taller (its title gap included), so everything under it moves down in the preview by the same amount:
their cells, titles, views, the footer buttons (Poly) and the More controls row glide on the same 160 ms
clock as the other neighbours (`CardLayoutOnCardEditorGroupMove.cpp`, `roomForDrop`, `chromeOf`), and back up when the
pointer leaves or the drag is cancelled. At no frame of a hover, and not after the drop or its undo, do two controls' cells
share any area; the groups' titles keep their rows too. The group a control leaves keeps its hole until the drop, as
before. The shifted footer and More row run past the card's bottom and are cut off by the card for the length of the hover
(no ghost is left at their old place), since the card itself only grows when the drop is written. Guard: `CardBodyOverlap.EveryEditLayoutDragPreviewAndDropKeepsCellsApart`
(every module's controls over every group, at each hover step, after the drop and after the undo).

## A group keeps its title

A titled grid group whose last control left (moved or hidden) keeps its title row and
one row of room under it, drawn in Edit Layout as a quiet dashed slot reading "Drop a control here"
(`CardBodyPlan::Section::isEmptyTitled`, `getEmptySlotsForTest`); a control dropped there joins the group. A
title no longer vanishes with its last control.

A lane (the Filter's Motion lane, say) is a drop target too, but its slots are lane slots, not group rows: the dashed slot
sits in the lane's column at the cell the packer gives the dragged control, with a chip naming the lane ("Motion
lane", with no note when the drop widens the card, as the card visibly does; the announcement says "Motion lane, slot 2"), and the
other lane cells dim. **The lane under the pointer makes room**: while the drag hovers a lane other than the
control's own, that lane is drawn `kLaneHoverRoom` (32 px) wider than its share, taken from the other lanes' spare width
(the card is drawn wider, over its neighbour, only when the spare runs out), so its title, divider and controls visibly
spread and the lane left behind narrows, on the same 160 ms glide (at once under Reduce Motion and Animations Off).
Over its own lane nothing widens. The room is drawn only: the release writes the arrangement the preview showed (the
same lane, slot and order) at the width the lanes need, and everything eases from the hover to it (Esc eases back to
rest). Which lane is under the pointer is read from the lanes' places at rest, so a border that moves as a lane makes
room never moves the target; the lit lane keeps the drag up to 8 px past its rest edge while the pointer is still
inside it as drawn, so a pointer on the border does not flicker, and no further, since a lane that gains a column can be
drawn over most of its neighbour, which must stay reachable (`dragLaneTo`, `previewLaneMove`'s `hoverRoom`). Guards: `OnCardLaneHoverRoom` (every lane card, control and foreign lane is drawn at least 16 px wider,
the source lane never wider, the chip has no digit, no other card moves, the drop keeps the arrangement; a border
crossed 1 px at a time flips the target once) and `OnCardLaneChromeGlide` (hover, drop, Esc, undo and redo glide). A lane whose last control left keeps its title and its column and
stays a drop target (it shows no "Drop a control here" text; the dashed slot is the first cell); the Out lane may also
end up empty and still takes small knobs. See [Layout editor](module-card-layout.md#lane-presentation) for the rules.
