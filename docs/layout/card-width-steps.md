# Card width steps

A card's width in Edit Layout: it follows its controls, and the person can drag its right edge between four widths.
Outside Edit Layout nothing changes: a card without a stored width draws exactly the width its content gives it today.

## The steps

A width is a number of **card columns** of 280 px (`kSingleWidth`): **1, 1.5, 2 or 2.5**, which is 280, 420, 560 or 700 px.
The set, the px mapping and the rules below live in one small unit, `Source/Modules/CardWidthSteps.h`
(`synth::cardwidth`), so a built-in card and a macro face share them; it has no UI or plugin knowledge.

The step is stored in the card's layout, `CardLayout::widthStep`, written as `"width"` in the v2 JSON, additive:

- Absent means today's width. A layout without it reads and writes exactly as before, and a layout with one is always
  written as v2 (`usesV2Features()`), so a plain one-section card keeps it. Older readers ignore the unknown key.
- A value that is not one of the four steps (3, 0, 1.25, a string) refuses the whole layout (`Malformed`), like every
  other out-of-range number in the file.
- The macro face keeps its own `MacroFace::widthStep` field for now (its saved shape does not change); it takes the same
  `kSteps` and may adopt `CardLayout::widthStep` later.

## The width a card draws

`cardwidth::widthFor(contentWidth, step)`: with no step the card is `contentWidth`; with one it is the step's width, but
**never narrower than the content needs**. `contentWidth` is `cardContentWidth(type, lanesWidth)` (`CardBodyMeasure.h`):
single width, double for the Wavetable, the two sequencers and the Macros bank, wider when a lane grid needs more. The
live card (`ModuleComponent::updateLayout`) and the size estimate (`measureDataDrivenCardSize`) ask the same two
functions, so a fresh card and its estimate agree. The lanes share any width beyond what they need, and the grid cards
reflow their cells, so a wider card never leaves a gap.

## How the step moves

- **A drag of the edge** (`EdgeResizeHandle`, horizontal, on the card's right edge in Edit Layout) shows an accent guide
  and a chip ("1.5 card widths") at the step the release would write, and writes it once on release: the step nearest
  the pointer, never narrower than the controls need (`snapToStep`). One undo step.
- **Keys:** the handle is a Tab stop (named "Card width", with a tooltip) just after the bar. Right and Left step to the
  next width in that direction (`stepBy`; Left stops at the narrowest the controls allow, Right at 2.5, both say so),
  Return or a double-click removes the step (the width the controls give). Each press is one undo step.
- **A write that changes what a row needs** (a control added, moved to another lane or removed, a preset) fits the step
  in the same write (`stepAfterEdit`), so it is the same undo step as the edit and a lane drop's preview is its commit:
  a need that grows takes the smallest step that fits (a wider step the person already chose is kept); a need that
  shrinks takes the smallest step that fits, except that a card with no step stays without one (its width already
  follows its content). **A write that leaves the need alone never touches the step**, so a width the person chose
  survives a control moved inside its lane.
- **Cancel** restores the opening layout, which holds the opening width. Undo and redo walk the same steps.

## Motion

A width change is a write of the layout like any other: it runs in the card glide's restore scope and the editor's
`animateRestore` glides the card's right edge and every control from where it was drawn to where it landed, on the
shared 160 ms `easeOutCubic` frames ([Edit Layout writes glide](undo-glide.md#edit-layout-writes-glide)); under Reduce
Motion or Animations Off it lands at once. The neighbours and cables follow through the existing resize path
(`GraphEditor::handleModuleResized`), so collisions behave as for any card that grows. The drag itself shows the guide
only; the card moves when the step is written, never to a width between steps.

## Full-width blocks follow the drawn width

While Edit Layout draws a card at a width it is not laid out at (a control held over another lane, the glide after a
drop, Esc, undo or redo), the card's layout is held: the editor glides the body's controls (a part as wide as its cell
stretches with it, a narrow centred one stays centred). Everything outside the body that spans the card (hosted plugin,
sampler and drum chrome, the wavetable view, the Filter picture and its icons, the drum pads, the LFO curve editor, the
morph card, the scope panel, the envelope graph row) is placed by `ModuleComponent::layoutBlocksAboveBody` and
`layoutBlocksBelowBody` only, and the held card runs both at its drawn size (`layoutHeldBlocks`), so they widen on the
same frames as the card's edge and end where the write puts them. A new block goes in one of those two functions;
nothing else is needed. A live edge drag can reuse the whole-width preview: `beginWidthPreview` once at the
press, then `previewWidth` with the change from the press width on each step. Guard: `OnCardFullWidthBlocksTests.cpp` sweeps every module type; scenario
`fro2846-filter-picture-follows-drag`.

## Where it lives

`CardLayout::widthStep` (`Source/Modules/CardLayout.h`, `CardLayoutJson.cpp`) · `CardWidthSteps.h` · `CardBody::widthStep()` ·
`cardContentWidth` and `measureCardContentWidth` (`CardBodyMeasure.cpp`) · `CardLayoutOnCardEditorWidth.cpp` (the handle,
the drag, the keys and `fitWidthStep`) · `BuiltInCardLayoutSource::contentWidthFor` and `fittedWidthForLanes`. Tests:
`CardWidthStepsTests.cpp`, `OnCardWidthStepTests.cpp`; scenario `fro983-edit-layout-width`. The design-system entry is
`CardWidthSteps`.
