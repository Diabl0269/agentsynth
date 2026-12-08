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

A strip's right-hand icons stand in two straight lines. `Source/UI/Mixer/MixerIconColumns.h` holds the widths the
header and the rows share:

| Column | Width | Header | Insert row | Send row |
|---|---|---|---|---|
| Right (toggle) | 18 px | link glyph, or a bus's BUS tag | bypass | "x" |
| Left of it (show) | 16 px | Edit on canvas | Show on canvas | (controls of its own) |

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
