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
- The macro face keeps its own `MacroFace::widthStep` field (its saved shape does not change); it takes the same `kSteps`,
  and Edit Layout edits it through the same handle, drag and keys.

## The width a card draws

`cardwidth::widthFor(contentWidth, step)`: with no step the card is `contentWidth`; with one it is the step's width, but
**never narrower than the content needs**. `contentWidth` is `cardContentWidth(type, lanesWidth)` (`CardBodyMeasure.h`):
single width, double for the Wavetable, the two sequencers and the Macros bank, wider when a lane grid needs more. The
live card (`ModuleComponent::updateLayout`) and the size estimate (`measureDataDrivenCardSize`) ask the same two
functions, so a fresh card and its estimate agree. The lanes share any width beyond what they need, and the grid cards
reflow their cells, so a wider card never leaves a gap.

## How the step moves

- **A drag of the edge** (`EdgeResizeHandle`, horizontal, on the card's right edge in Edit Layout) shows the card itself
  at the step nearest the pointer, never narrower than the controls need (`snapToStep`), while the button is held: at
  each new step the card, its controls, views, jacks and cables, and the cards around it glide to where a release would
  leave them. A tag by the card's right edge names the step ("1.5 card widths"): between the header's buttons and the
  first jack on a module card, on the title strip left of the bypass and mute dots on a folded macro's; it and
  the lit edge fade in at the press and out at the release or Esc. Nothing is written until the release; it writes one
  undo step and nothing on screen moves for it. **Esc** while the edge is held glides everything back to the press,
  writes nothing and leaves Edit Layout open.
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

Every step of a drag is one 160 ms `easeOutCubic` glide, and so is a step by key, a preset or an edit that fits the
width: the card's edge and all that is on it, and the cards that make room, on the same frames. A new step part-way
through the last one starts from where everything is drawn. Under Reduce Motion or Animations Off each step lands at
once.

**The card.** `shapeAtWidth` lays the real card out at the step's width, reads every part of it and lays it out again as
it was, before anything paints; `glideShapeTo` then moves the parts there from where they are drawn. So a preview is
never a guess at the layout: a face gets its columns, a lane card its lanes. The layout is always taken from the card
as it stood at the press, and the pointer's distance is read in screen pixels, so neither the last preview nor the
moving handle feeds back into the next one.

**The cards around it.** `MacroGroupController::planRoomFor` runs the moves the write would make (make room for a card
that grew, give the room back when it shrank), reads where each card lands and puts the model back; `NeighbourPreview`
shows the cards there. A drag of a control that widens its card shows its neighbours the same way.

**The release** puts the model's cards home first, writes the step, and the write lands everything where it is drawn.
Let go part-way through a step, the rest of the glide goes on from there.

A width change that is not a drag is a write of the layout like any other
([Edit Layout writes glide](undo-glide.md#edit-layout-writes-glide)). Guard over every gesture that changes a card's
width: `OnCardLiveWidth.EveryGestureThatChangesTheCardsWidthGlidesItsEdge`; a new gesture gets its line there.

## Full-width blocks follow the drawn width

While Edit Layout draws a card at a width it is not laid out at (a control held over another lane, the glide after a
drop, Esc, undo or redo), the card's layout is held: the editor glides the body's controls (a part as wide as its cell
stretches with it, a narrow centred one stays centred). Everything outside the body that spans the card (hosted plugin,
sampler and drum chrome, the wavetable view, the Filter picture and its icons, the drum pads, the LFO curve editor, the
morph card, the scope panel, the envelope graph row) is placed by `ModuleComponent::layoutBlocksAboveBody` and
`layoutBlocksBelowBody` only, and the held card runs both at its drawn size (`layoutHeldBlocks`), so they widen on the
same frames as the card's edge and end where the write puts them. A new block goes in one of those two functions;
nothing else is needed. Guard: `OnCardFullWidthBlocksTests.cpp` sweeps every module type; scenario
`fro2846-filter-picture-follows-drag`.

## Where it lives

`CardLayout::widthStep` (`Source/Modules/CardLayout.h`, `CardLayoutJson.cpp`) · `CardWidthSteps.h` · `CardBody::widthStep()` ·
`cardContentWidth` and `measureCardContentWidth` (`CardBodyMeasure.cpp`) · `CardLayoutOnCardEditorWidth.cpp` (the handle,
the drag, the keys and `fitWidthStep`) · `CardLayoutOnCardEditorWidthGlide.cpp` (the shape at another width and its
glide) · `NeighbourPreview` (the cards around it) · `BuiltInCardLayoutSource::contentWidthFor` and `fittedWidthForLanes`. Tests:
`CardWidthStepsTests.cpp`, `OnCardWidthStepTests.cpp`, `OnCardLiveWidthTests.cpp`, `MacroFaceMotionTests.cpp`; scenarios
`fro983-edit-layout-width` and `fro2841-live-edge-drag`. The design-system entry is
`CardWidthSteps`.
