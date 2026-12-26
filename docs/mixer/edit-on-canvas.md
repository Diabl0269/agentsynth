# Edit on canvas

Every strip, bus and Master column header has an **Edit on canvas** button (`TrackShowModuleButton`, the same
control as the timeline row's target button, component id `mixerEditOnCanvas`) at the right of the name row, in the
show [icon column](#icon-columns): after any plugin-off, sources or receives badge, before the link glyph or BUS tag. It is
there whatever the chain is, and "+ Insert" never turns into it. A click selects the channel's macro on the canvas
(or, for a branching chain, its first boxed module's macro) and flies the canvas to centre it
(`MixerPanelComponent::revealOnCanvas`, `GraphEditor::flyViewTo`: 200 ms, at once under Reduce Motion or Animations Off), so the button always shows something. It is a Tab stop with the focus ring,
named "Edit <channel> on canvas", Return or Space press it, and its tooltip says what it does. The Direct column has
none.

## Icon columns

A strip's right-hand icons stand in straight lines. `Source/UI/Mixer/MixerIconColumns.h` holds the widths the
header and the rows share:

| Column (from the right) | Width | Header | Insert row | Send row |
|---|---|---|---|---|
| 1 (toggle) | 18 px | link glyph, or a bus's BUS tag | delete cross | delete cross |
| 2 (show) | 16 px | Edit on canvas | Show on canvas | level knob, then pan, bypass, M, Pre/Post |
| 3 | 18 px | (none) | bypass | (above) |

The header holds both columns whether or not anything shows in the right one (Master leaves it empty), so Edit
on canvas never moves. Badges stack to its left (receives, sources, plugin-off, right to left) and only the name
shrinks. The plugin-off, sources and receives badges each fade in and out, and their slot opens and closes with the
fade (none under Animations Off). A send change rebuilds the column, so the new header fades from what the replaced one
showed (`MixerColumnHeader::fadeBadgesFrom`). The keyboard order stays colour dot, name, Edit on canvas, plugin-off,
sources.

## Insert and send rows

Each insert row has a **Show on canvas** icon button (`TrackShowModuleButton` look, named "Show <module> on
canvas", with a tooltip) left of its bypass button, and a double-click on an insert row does the same. Both call
`MixerPanelComponent::revealModuleOnCanvas(uuid)` (via the `onFocusModule` callback): it unfolds any collapsed macro
that holds the module, selects the module itself, not its macro, and flies the view to it. The fly starts in the same
call as the unfold, so the macro opens while the view travels (card bounds are final at once); it retargets after the
fold settles only if the module's centre moved. Split
and dry rows have no button.

A send row has no button: at the 140 px column width the controls already leave the name about 24 px. The single
click that opens the row's target menu has a **Show <bus> on canvas** item instead, which calls the same
`onFocusModule` path for the bus the send feeds. It is disabled when the send has no target.

## Icons at rest

A row's icons show only while the pointer is on the row, the row holds the keyboard row ring, or one of its own
controls holds the keys, so the name has the full width at rest (`MixerRowReveal`, one `FadeAmount` per row). They
fade in over 160 ms and out over 110 ms, and the name's cut-off moves with the fade; a row rebuilt by an edit keeps
its icons out. A hidden icon is still a Tab stop (focusing it brings the row's icons out) and keeps its name and
tooltip.

At rest an insert row shows its name only: a bypassed one is told by its dimmed name, so its lit bypass icon hides
with the rest. A send row at rest can show its level knob (always, the level's only sign), a lit M, "Pre", and a
pan knob that is off centre, each the only sign of its state. A bypassed send dims its name and controls, so its
bypass icon hides too. The name stops short of the leftmost control that stays.

The delete cross (`IconButton`, `Glyph::Close`, red under the pointer) removes the insert or send in one undo step;
its tooltip names Backspace. A right click on it opens the row's menu instead. Rows that cannot be removed (a split,
a dry path, a read-only chain) have none.
