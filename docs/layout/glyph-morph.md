# Mod curve glyphs morph

The small copies of a modulation curve morph into a new shape instead of jumping: the curve chip in the Mod Matrix
rows and in the mod dot rows (`ModCurveChip`), the chip of a Macros output's "All cables" row (the knob's own curve) and the chip on a cable
(`cable_curve_chips::paint`). A preset, an added or deleted point, an undo and a redo all ease over the shared glide time
(`KeyedTween::kMs`, `easeOutCubic`), the same as the curve editor's own line ([animation](animation.md#dots-added-and-deleted-in-a-curve-editor)).

## One store, keyed by the curve

Every glyph is painted by `ModCurveGlyphMorph.cpp` (`paintGlyphLevels`, 17 samples of the curve's table) from the levels
the store hands out (`glyph_morph::drawn`). The store is process-wide and keyed by the curve's identity
(`ModCurveEditTarget::identity`: the attenuverter's node, or the Macros bank and knob), not by the component, because
an undo rebuilds the Mod Matrix rows and a rebuilt jack panel makes a new chip: a glyph built in the middle of a morph
draws what its predecessor drew and carries on.

- `observe(key, curve)` is idempotent and cheap, so an owner calls it wherever it reads the curve (a poll, a change or
  restore hook, the cable layer's paint). An unknown key lands; a change starts a morph from the levels drawn now, so a
  second edit mid-morph bends on from where the glyph is.
- The morph's clock starts at its first painted frame (`drawn`), not at the change: an undo that stalls the message
  thread before it paints still shows the whole morph. A morph nobody paints within a second lands.
- Animations Off and Reduce Motion land at once.
- The store drops settled keys past 256; a dropped key lands on its next change.
- New and Open forget the old document (`forgetDocument`, from `MainComponent::startFreshUndoHistory`): every glyph
  lands, and each key's next change lands too, since node ids restart and a key can name a card of the old project.
  A key observed unchanged after that morphs its next edit as usual.

## A drag follows

A drag never morphs: the glyphs follow the pointer. `ModCurveEditorView::pushToTarget` marks the key live
(`setLiveDrag`) while `CurveEditorComponent::isPointerEditInProgress()` (a point or bend dragged with the mouse, or a pen
stroke; never a double-click add, a delete, a key step or a preset), and the box's range handles do the same while the
mouse holds one. At the drag's end the last curve is observed while the key is still live, so an owner that reads it
later (a Macros card's poll, the cable layer's next paint) lands it instead of morphing the last step.

## Repainting

`ModCurveChip` and `MacroCurveGlyph` own a `GlyphMorphPump` (a VBlank `AnimationDriver` that repaints the owner while
`needsFrame(key)`, restarting while the morph runs). The cable chip is painted with the cables, inside the canvas'
static picture, so the editor's 30 Hz tick repaints just the chip's rectangle while its key needs a frame
(`cable_curve_chips::repaintMorphing`; see [rendering](rendering.md#the-canvas-has-one-invalidation-seam)). Every frame is
time-bounded by the morph.

## Bend handles in the curve editor

The bend handles of `CurveEditorComponent` travel or fade on undo, redo, presets, adds, deletes, pastes, key steps and
scales, never pop
(`drawnBendHandles`, the `handleTween_` weight running 1 to 0). On a change of point count or mode each new handle
travels from the nearest old one by x, an old handle nothing claimed fades out where it was, and with no old handle the
new ones fade in. On a same-count glide a handle on both sides glides with its segment, one that appears (its segment
stops being flat) fades in at its place, and one that vanishes fades out at the drawn segment's midpoint. Reduce Motion
lands them and fades the moved ones in; Animations Off lands them. A key step or a scale starts the handles' glide only
when a handle appears or vanishes (`glideHandlesIfTheyChange`), so a held key does not keep restarting a fade.

## Tests and test mode

`ModCurveGlyphMorphTests.cpp` holds the store's rules, every owner through each edit, and the source scan
(`EveryModCurveGlyphIsPaintedThroughTheMorphStore`): a file that calls `paintGlyphLevels`, or reads a curve's table in
the UI, must be registered there. `UndoGlideSurfaces.EveryCurveSurfaceKeepsItsBendHandlesFromPopping` steps every curve
surface's undo and redo in 2 ms frames (a travelling handle moves under 12 px a frame) and fails when a handle's alpha at
one place jumps by more than 0.6; `AKeyNudgeThatFlattensOrSlopesASegmentKeepsItsBendHandleFromPopping` holds a key nudge
to the same rule.

In test mode the chip answers `getState` on `curveChipState` (`bent`, `morphing`, `glyphMid`: the middle sample as last
painted) and a Macros glyph on `macroCurveGlyphState`. The scenario `mod-curve-glyph-morph.yaml` films the morphs and
`mod-curve-glyph-off.yaml` proves Animations Off with plain clicks (no undo/redo pop-watch between a click and its check).
