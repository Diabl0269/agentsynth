# Edit Layout: the drop target

Part of [Module card layout](module-card-layout.md#editing-a-layout). What Edit Layout shows while a control is dragged,
and what a group does when its last control leaves.

## The drop target

While a control is dragged the group it would land in is the only one at full strength: every
other stacked group dims (55% of the card's surface laid over it), the target opens a **dashed slot** where the
control would land (with a faint accent wash) and a **chip** on the
slot's top edge names the spot in words, "Stages, line 2" (the group's title, else its name from its id, and
the row among the group's cells as the drop leaves them; a drop below the last row is the next line). Exactly one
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
stays inside the card's sides. Hover tips are blocked for the whole drag. The ADSR's Sync outline, which lies inside Atk's, draws only when
the mouse or keyboard is on it. A lane card's offset badge and dotted limit
box from an earlier nudge fade out (120 ms) as a move drag starts. Into the Out lane the lifted control keeps its full
size until the release draws it as a small knob, so there the frame reaches over the knob below. Guard:
`CardBodyOverlap.EveryLaneCardKeepsOneLandingFrameAndNoLeftoverMarksWhileAControlIsDraggedAndNudged`.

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
sits in the lane's column at the cell the packer gives the dragged control, with a chip naming the lane and the slot
("Motion, slot 2"), and the other lane cells dim. A lane whose last control left keeps its title and its column and
stays a drop target (it shows no "Drop a control here" text; the dashed slot is the first cell); the Out lane may also
end up empty and still takes small knobs. See [Layout editor](module-card-layout.md#lane-presentation) for the rules.
