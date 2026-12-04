# Lane options

Part of the [lane presentation](module-card-layout.md#lane-presentation) of a built-in module card.

Two options change how one lane packs, and both are data (saved with a layout, read by the live card, the size
estimate and the Edit Layout preview alike through `shapeLaneGrid` / `placeLaneGrid`, so measure is apply):

- **`smallKnobs` on a lane** (`CardSection::smallKnobs`, builder `smallKnobs(lane(...))`): its knobs are drawn as the
  Out lane's small dials and pack against the whole band, as the Out lane's do, but unlike the Out lane it keeps its
  place, its Edit Layout rules and its title, never grows the band, and **stacks each column from the band's top**,
  so a knob that a mode joins under the first one never moves the first (the Filter's Motion lane: Key Track alone in
  LP24, Key Track over Morph X and Morph Y in Custom). A knob dropped into such a lane in Edit Layout is previewed and
  placed small; one dragged out is drawn at its own size again.
- **`underColumns` on an item** (`CardParamItem::underColumns`, builder `underColumns(param(...))`): its cell is not a
  column cell; it sits a cell gap under the lane's columns, centred on them. The lane is as wide as the wider of its
  columns and that cell; the columns and the cells under them are one block centred in the band, and the band grows only
  when the block does not fit it. Its Tab and keyboard place is after the columns (column = their count). The Filter's
  Resonance Mode sits so under Resonance / Drive and Shift / Depth in Custom, so Custom widens the card by one Shape column only (412 px against LP24's 336).

`CardBodyLaneGeometry` tests both on hand-built grids; `ModuleComponentLfoMorphCardTests` (its Custom Filter layout cases) holds the Filter card to them.
