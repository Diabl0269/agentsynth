# The Filter picture

Part of the [lane presentation](module-card-layout.md#lane-presentation) of a built-in module card.

The Filter's response view is card chrome, not a layout item: `ModuleComponent::layoutDefaultContent` places it on top
of the card, before the body (`ModuleComponentFilterPicture.cpp`), and `CardBodyMeasure` adds its height to the size
estimate, so the estimate equals the real card.

- **Shown by default**, `kFilterPictureHeight` (120 px) tall and the content width, under a row of icon toggles
  (`kFilterPictureStripHeight`, 28 px), with **exactly 13 px** (`kBlockGap`) between its bottom and the mode row (Type menu on the left, Poly and Show Scope at the right end).
- **It widens with the card while Edit Layout previews a width** (a control held over another lane, Esc, the drop,
  undo and redo), like every block outside the body that spans the card
  ([full-width blocks](card-width-steps.md#full-width-blocks-follow-the-drawn-width)).
- **Two icon toggles in a row above it**, Show Response at the row's right end, flush with the picture's right edge, and
  Show Spectrum to its left, 4 px apart (`CardIconToggle`: an 18 px chip drawn by the `ActionGlyphs` painters
  `paintResponseGlyph` and `paintSpectrumGlyph`, lit in the accent while on). They are outside the plot, so they cover
  neither its curve nor its labels, and the chips and their rings touch neither each other nor the picture
  (`PictureChipRowTest`). Each has a title for the screen reader, a tooltip that names the action first
  ("Show Response: Draw the filter's response as the picture; off folds it to a strip"), the shared
  focus ring (the chip's own edge; a lit fill steps in from it, [focus ring](../development/accessibility.md)) and a Tab
  stop; Tab reaches them first, Spectrum then Response, before the mode row.
- **Hiding** (Show Response off) fades the picture and the Spectrum icon out (`CardBlockFade`) and the card glides up so
  that only the icon row is left, which keeps both icon places, so the toggle is still there to bring the picture back.
  Hiding also clears Show Spectrum, which only draws behind the picture.
- **Remembered as a hidden picture only.** `CardViewState::showResponse` is `std::optional<bool>`: unset means shown, so a
  new Filter and an old project show it, and a project that hid it saves `"response": false` and loads hidden at once
  ([project bundle](../architecture/project-bundle.md)). Showing it again clears the value.
- **Custom type.** Shift and Depth (a second Shape column), Resonance Mode (under both Shape columns) and Morph X,
  Morph Y (under Key Track in the small-knob Motion lane) exist only while Type is Custom and take no room before it (a
  `show` control that its condition hides is skipped by the lane packer), so the card is wider in Custom by one column
  only, and the band stays the LP24 card's. The Edit shapes row, the Show Morph Map and Show Curve pills, the map and
  the curve view stay under the controls ([Custom filter](../modules/custom-filter.md#card)); the mode row keeps the Type
  menu, Poly and Show Scope.
