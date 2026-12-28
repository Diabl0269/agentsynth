# Animation System

`Source/UI/Layout/UIAnimation.h` (namespace `synth::ui`) holds the shared animation infrastructure. All motion in the app uses it. The `juce_animation` module is linked into `Core` and `AgentSynth`. What is allowed to repaint at all is [rendering](rendering.md).

## Easing functions

Pure, stateless helpers, no component state required:

| Function | Signature | Curve |
|---|---|---|
| `easeOutCubic` | `float easeOutCubic(float t)` | Fast-out deceleration |
| `easeInCubic` | `float easeInCubic(float t)` | Slow start, accelerating away (leaving, returning) |
| `easeInOutCubic` | `float easeInOutCubic(float t)` | Smooth in and out |
| `easeOutBack` | `float easeOutBack(float t)` | Overshoots slightly, then settles |

All take `t` in `[0, 1]` and return a mapped `[0, 1]` value, which may exceed 1 briefly for `easeOutBack`.

## AnimationDriver

A VBlank-driven, **time-bounded** tween: it animates a progress value from `0` to `1` over a
caller-specified duration, then auto-stops. It never ticks beyond `t = 1.0`.

```cpp
// Members in the owning component:
juce::VBlankAnimatorUpdater vblankUpdater_{ this };
synth::ui::AnimationDriver driver_;

// Start a 200 ms transition:
driver_.start(0.20);   // seconds

// In timerCallback / VBlank callback:
float t = driver_.getValue();
auto bounds = AnimationDriver::lerpBounds(startRect, endRect, t);
setBounds(bounds);
if (!driver_.isRunning())
    ; // settled — no more repaints fired
```

- Callers must hold both a `juce::VBlankAnimatorUpdater` and an `AnimationDriver` as members; the
  VBlank updater keeps the driver alive and ticking.
- `isRunning()` returns `false` once `t` reaches `1.0` — the driver stops itself and fires no
  further repaints.
- `AnimationDriver::lerpBounds(from, to, t)` is a static helper interpolating a
  `juce::Rectangle<int>` linearly between two positions.

- **Never remove an animator from its own updater mid-update.** `juce::AnimatorUpdater::update()` reads its
  map entry again after an animator finishes, so erasing that entry from a completion or frame callback (a driver
  restarting itself, a pulse that re-arms, one animation stopping another) is a use after free. Only
  `AnimationDriver` touches the updater: `start()`/`stop()` release the animator handle and the updater drops the
  expired entry on its next pass. Never call `addAnimator`/`removeAnimator` from anywhere else; start or stop a
  driver instead. Tests drive this with a plain `juce::AnimatorUpdater` (`start(juce::AnimatorUpdater&, ...)`) and
  run in the ASAN suite.

## PanelSlide

A sliding panel does **not** animate by tweening its `Rectangle`. It owns a
`synth::ui::PanelSlide` — a `[0..1]` open fraction plus the from/to snapshot of the tween moving it
— and the owner's `resized()` derives the panel's *size* from that fraction:

```cpp
// Members:
synth::ui::PanelSlide librarySlide_, aiPanelSlide_, timelineSlide_;
synth::ui::AnimationDriver panelSlideAnim_;          // ONE driver for all three
juce::VBlankAnimatorUpdater vblankUpdater{ this };

void resized() override {
    const int libW = librarySlide_.sizeBetween(collapsedW, fullW);   // fraction -> px
    const int aiW  = aiPanelSlide_.sizeBetween(0, aiPanelWidth);
    ...                                                              // carve, then setBounds
}
```

Two properties follow, and both are the point:

- **A layout pass is correct whenever it runs.** A window resize, a theme change, a timeline height
  drag or a `setSize()` *in the middle of a slide* re-derives the same proportions instead of
  snapping the panel to an endpoint. `resized()` is the single geometry authority — there is no
  second "compute the target bounds" function to keep in step with it.
- **A toggle only moves the fraction.** It flips the logical flag, persists it, refreshes the
  toolbar and calls one seam. The alternative shape — flip the flag, call `resized()` (which snapped
  every panel to its FINAL bounds), *then* start a tween from the pre-toggle bounds — is what made a
  panel appear fully open for one frame and yank back before easing. That jump is a property of the
  call order, not of the easing.

`MainComponent::beginPanelSlide()` is that seam, and the shape to copy:

```cpp
void MainComponent::beginPanelSlide() {
    if (isLibraryVisible) moduleLibrary.setVisible(true);      // opening: visible before frame 0
    ...                                                        // closing: hidden in finish...()

    const bool canAnimate = isShowing();                       // no VBlank reaches an off-screen
    const bool a = librarySlide_ .retarget(isLibraryVisible  ? 1.0f : 0.0f, canAnimate);
    const bool b = aiPanelSlide_ .retarget(isAiPanelVisible  ? 1.0f : 0.0f, canAnimate);
    const bool c = timelineSlide_.retarget(isBottomDockVisible ? 1.0f : 0.0f, canAnimate);
    if (! (a || b || c)) { finishPanelSlide(); return; }        // landed synchronously

    resized();                                                 // frame 0, before the first VBlank
    panelSlideAnim_.start(vblankUpdater, kPanelSlideMs, synth::ui::easeInOutCubic,
                         [this](float t) { applyPanelSlideFrame(t); },
                         [this]          { finishPanelSlide(); });
}
```

Five rules live in there:

1. **`retarget()` starts from the fraction's CURRENT value.** Re-toggling mid-flight reverses from
   where the panel *is*, never from an extreme — the same contract
   `PianoRollComponent::setScalePanelVisible` states for the scale panel's slide.
2. **`canAnimate == false` lands immediately.** No VBlank reaches an off-screen component, so a
   headless toggle — and a persisted restore before the window exists, where `initialiseCommon()`
   snaps the fractions rather than sliding them — must be synchronous. That is the contract
   `Tests/UI/Layout/PanelAnimationAndLoadingTests.cpp` asserts with no message pump at all, and the
   reason the whole test suite sees final bounds the instant a `simulate*Click()` returns.
3. **Every slide is retargeted, not just the one whose flag moved.** The three panels share one
   `AnimationDriver` — they share a window, so they must share a clock — and restarting it has to
   carry any slide already in flight to *its* target. One animator per panel would leave whichever
   slide the next toggle did not mention frozen half-open.
4. **A close is a slide too.** The panel is hidden in `finishPanelSlide()`, not at toggle time;
   hiding it up front is what makes "close" not an animation at all.
5. **A pop-up anchored inside a panel waits for the slide.** `PanelSlide::whenSettled(fn)` runs `fn` at once when
   idle, else from `runSettled()` after `finishPanelSlide()`'s final layout; mid-slide it would point at the old spot.

`applyPanelSlideFrame(t)` advances all three fractions and calls `resized()`. It adds **no**
`repaint()` — moving a child's bounds already invalidates the region it left and the one it arrived
at, and a full-window repaint per frame is exactly what [rendering](rendering.md) forbids.
`finishPanelSlide()` stops the driver, `finish()`es each fraction on its exact endpoint (a driver's
last frame is not guaranteed to be `t == 1`), hides whatever finished closing, and lays out once more.

`PanelSlide` holds no animator and no JUCE GUI state, so its math is unit-tested headlessly
(`Tests/UI/Layout/UIAnimationTests.cpp`) and it is reusable by any multi-panel surface.
`GraphEditor::toggleModMatrixVisibility` and `PianoRollComponent::setScalePanelVisible` implement
the same pattern by hand and are deliberately **not** ported to it: they are single-panel surfaces and correct as they stand.

**The Mixer's Own panel is a fourth slide that does NOT share `MainComponent`'s driver** (FRO231).
`MixerPlacementController` owns its own `PanelSlide`, `AnimationDriver` and
`VBlankAnimatorUpdater` (190 ms, `easeInOutCubic`, `canAnimate` = the parent is showing) and follows
the same rules: opening is visible before the first frame, closing hides only in its finish, a
mid-flight reversal starts from the current fraction. It never touches the three `MainComponent`
fractions; each frame it calls `onLayoutNeeded` (wired to `MainComponent::resized()`), which reads
`getCarveHeight()`. Choosing the Own-panel placement (or launching in it) snaps open with no tween.

## Reorder drag

Every reorderable list (the bottom dock's tab strip, the mixer's track columns, Edit Layout's group titles (a group dragged by its title among the card's groups, `CardLayoutOnCardEditorGroupMove.cpp`), the mixer's zones rows and send rows, the timeline's track list and a track's automation lanes, the macro port dialog's rows and the plugin knob picker's rows) uses one behaviour, in `Source/UI/Layout/ReorderDrag/`:

- `ReorderDragAnimator` — pure logic along ONE axis (x for a strip, y for a list), no components and
  no painting, with an injectable clock so it is unit-tested headlessly
  (`Tests/UI/Layout/ReorderDrag/ReorderDragAnimatorTests.cpp`). Inputs: each item's start and extent,
  the dragged index, the grab offset and the pointer. Outputs: the insertion index, the dragged
  item's position, and every other item's animated position.
- `ReorderFramePump` — the VBlank glue (`VBlankAnimatorUpdater` + `AnimationDriver`): frames run only
  while a tween is in flight, then stop. A held drag with the pointer at rest, and a settled list,
  cost no timer and no repaint. Owners hand `runElapsed`'s elapsed time to `ReorderDragAnimator::paceTo`, so a late frame (the drop's own edit) moves the settle on by one frame instead of landing it.
- `ReorderCancelKey` — Esc during the gesture (a mouse press does not move keyboard focus, so it
  listens on the top-level window for exactly the length of the drag).
- `ReorderDragSession` — the three above wired together for a list that owns one animator: the frame
  pump started only when the tween generation changes, the Esc listener armed at the first lifted drag event, the edge
  follow of a list in a viewport (`follow()`), and the "Esc already cancelled, so the release must not commit" flag. `end()` tells the release apart (`Click` / `Commit` / `Cancelled` / `Nothing`). Off screen, under
  Animations Off or under Reduce Motion the gesture is untimed, so a drop, an Esc or a `settleInto` (a keyboard move) lands at once (under Off the pump lands at once too, and a tween on the real clock would leave the list reordering). Reduce Motion is enforced in `ReorderDragAnimator::begin` itself, so every reorderable list, session or not, lands its make-room and settle at once there: a reorder is movement with no plain-fade form (the lifted row still follows the pointer).
  The macro port dialog, the knob picker and the mixer send list use it; the older owners above hold the pieces themselves.
- `ReorderLiftLook.h` — `paintReorderLift()`, the lifted row's look (soft shadow, raised
  `surfaceHi` fill, 1 px `accent` border, all scaled by the animator's lift). Zones rows, the
  port dialog, the knob picker and the send list all call it.

The rules it implements:

1. **The owner captures the grab once.** At press it hands over the items' extents, the pointer and
   the grab offset (pointer minus the item's start), all measured in the OWNER's coordinates.
   Never re-derive the offset from `MouseEvent::getMouseDownPosition()`: JUCE recomputes it in the
   event component's *current* local space, and the pressed component moves as neighbours shift, so
   the lifted item would jump by a slot per change.
2. **Threshold.** Nothing happens until the pointer has travelled 4 px along the axis, so a click keeps
   working; `dragTo()` returns false until then.
3. **The dragged item stays under the grab point** (`pointer - grab offset`, held inside the strip) and
   is drawn lifted; its slot shows a dashed outline that glides to the insertion gap.
4. **Insertion by centre.** The insertion index counts the neighbours whose midpoint the dragged
   item's centre has passed. Neighbour midpoints never move during the drag, so unequal extents
   cannot ping-pong; pressed against either end of the strip the item takes that end.
5. **Neighbours make room.** When the insertion index changes each affected item retargets from its
   CURRENT animated position (never from rest) over 160 ms, `easeOutCubic`.
6. **The order is committed on release, not during the drag.** The owner reads `getNewOrder()`,
   commits it through its normal persistence path, lays out statically, and passes the final starts
   to `release()`; the dragged item then settles from its drop position (140 ms, `easeOutCubic`) and
   every neighbour finishes from wherever its glide had got to. A list that rebuilds its rows on
   commit releases the animator BEFORE sending the commit and matches the new rows to the old keys
   by identity, so the settle survives the rebuild.
7. **Esc cancels.** `abort()` sends the dragged item back to where it was picked up (140 ms,
   `easeInCubic`) and the neighbours back to their places (160 ms); nothing is committed and no
   undo step is created.
8. **Off-screen owners land instantly** (`animate == false`): no VBlank reaches a component that is
   not showing, so a headless drag needs no message pump.

Owners: `BottomDockComponent` (`beginTabDrag`/`dragTab`/`commitTabDrag`, [tab strip](../mixer/panel.md#the-tab-strip))
`MixerPanelComponent` (`MixerPanelColumnDrag.cpp`, [reordering columns](../mixer/panel.md#reordering-columns))
`MixerZonesPane` (`MixerZonesPaneDrag.cpp`, [Zones pane](../mixer/panel.md#side-pane-zones-and-visibility), vertical axis)
and `TimelinePanelComponent` (`TimelinePanelTrackDrag.cpp`, [drag to reorder](../timeline/tracks.md#drag-to-reorder), vertical axis).

Owners on `ReorderDragSession`, all vertical: `MixerSendList` (`MixerSendList.cpp`, a send row is dragged by its target
name; the rebuild its commit causes gets the settle handed over via `settleInto`, [reordering sends](../mixer/sends-and-buses.md#reordering-sends)), `MacroPortConfigDialog`
(`MacroPortConfigDialogRowOrdering.cpp`, [renaming and reordering ports](../macros/configure-io.md#renaming-and-reordering-ports)),
and `CardLayoutEditorComponent` (`CardLayoutEditorComponentDrag.cpp`, the card layout editor and the plugin
picker built on it; group headers take part as fixed slots, so a row dropped under one joins that group,
[editing a layout](module-card-layout.md#editing-a-layout)). The pointer is converted into the list's own
coordinates on every event, and the commit goes out once, on release.

### Undo and redo glide

The rule: **anything that glides forward glides on undo and redo.** An undo that jumps looks like a different
app from the edit it reverses. The entry points are `AppUndoManager::undo()` and `redo()` (the Cmd+Z / Cmd+Shift+Z
path), plus `runAsRestore()` for an AI edit and the steps back and forth through it; nothing else needs to know. Each surface, how it detects the restore and the Reduce Motion behaviour:
[undo-glide.md](undo-glide.md). **`Tests/UI/Layout/UndoGlideSurfaces.h` is the checklist:** every undoable move surface has
an entry there and one test walks them all, so a new move surface adds its entry in the same change. A Poly click
(the pill, the track header switch) glides like undo of it: card, then cables, and back in reverse ([order](undo-glide.md#cables-after-their-card))
(`structuralEdits()` in the same test file lists such entry points). The mixer's insert and send rows and the strip name
glide on undo and redo too (moves, bypass dim, send retarget, rename; [row motion](../mixer/row-motion.md#an-undo-glides-what-the-forward-edit-changed)).

### Controls swapping in place

When a condition on a card changes which controls show in a cell (the ADSR's Sync flipping each stage between its time and its note division, or Time look for Tempo look), the
card keeps its size and the controls swap in two steps that never overlap in a frame: the leaving controls shrink to their centre over 190 ms (`control_motion::kSwapShrinkMs`,
a picture of each shrinking as `ShrinkGhost`, `easeInCubic`), THEN the arriving ones grow from their centre with the 8% bounce (`kGrowMs`, `growScale`); with nothing leaving
there is no shrink step and the arrivals grow from the first frame. A control whose cell shifts by 2 px or less (column widths re-rounded by the re-layout) has not moved and stays put. While the shrink runs the arriving controls are held hidden (`CardBody::isHeldBySwap`, honoured by
`applyVisibility`). `SwapMotion` (`CardBodySwapMotion.cpp`) runs it from a VBlank pump on the card; `CardBody::refreshConditions` pictures what leaves before the card re-lays
out and starts it after, and skips it when the card changed height at once (a mode switch the card makes whole). When the card glides to its new height with the change (the
[Macros count](#macros-count)), the controls ride the glide (`SwapMotion::rideContainer`, `CardHeightGlide::durationMs()`): only-arriving controls grow (alpha and scale on `easeOutCubic`) and only-leaving ones shrink from its first frame to its last, so knobs and card land together; a mixed swap keeps its two steps. Under Reduce Motion, with
Animations off, or while the card is not showing, the swap is instant. A new step while a swap runs (the Controllers arrow held) retargets instead of landing it: `SwapMotion::add` starts the new knobs' own grow (or shrink) on its own clock, a knob still growing keeps its progress and a ghost still shrinking keeps going, so each step's knobs are seen part-grown (a mixed swap still in its shrink step lands first, as a Sync flip does). The on-card layout editor re-reads its outlines when the swap
starts and again when it has landed (`CardBody::onConditionsApplied`). Tests step the motion by hand (`CardBody::setForceAnimateForTest`, `stepSwapMotionForTest`). A knob swapped for the length knob (the LFO Rate or Delay Time on a Sync flip) does none of this: the dial stays, its pointer glides from the old value's place (`SliderValueGlide::glideFrom`) and a picture of the old number and S | T | D fades out over the new ones (`SwapMotion::Departure::fade`, `kGrowMs`); the flip back and an undo play the same, Reduce Motion is instant.

### Dots added and deleted in a curve editor

A dot added or deleted in a curve editor (the curve window and box, the LFO card, the Filter card and the shape windows)
morphs the drawn line from the old shape to the new one over the shared glide time; Reduce Motion lands the line and fades
it in, Animations Off lands it at once. It is the same morph undo and redo use ([undo-glide.md](undo-glide.md#points-dots-and-clips)),
with one difference: the dots that exist both before and after an add or a delete stay fully drawn while the line eases
(`EditMorph`, `dotMorphFade`); only an added dot fades in. Bend handles travel or fade, never pop, and the curve's chips
and glyphs morph too ([glyph-morph](glyph-morph.md)). An undo or redo that changes the count hides every dot. Two lines with dots
stacked at one x (a vertical step: under half a pixel across, a pixel or more up) blend by the fraction of their length along the line (`blendByLength`), others by x;
the math (`Layout/PointEditing/LineMorph.h`) is shared with the lanes ([automation points](../timeline/automation-points.md)). It also eases a Draw preview between cycle counts ([draw-count-glide.md](draw-count-glide.md)).

### Delete and undo animation

Deleting a canvas card shrinks it away and Cmd+Z grows it back. The model change (delete, undo, redo) is still
instant and one undo step; the animation is a paint-only layer in `CardGlideAnimator` (`CardGlideAnimatorGhosts.cpp`),
drawn by the same overlay as the glide. `Source/UI/Layout/ExitEnterTimeline.h` is the shared, pure phase timeline for
every surface that animates a delete: Piano-roll notes grow and shrink on undo and redo only ([piano roll](../timeline/piano-roll.md)). Timeline clips: [clips that are removed](undo-glide.md#clips-that-are-removed).

- **Delete:** exit (the item shrinks toward its centre, 180 ms) THEN gap (the cards that moved close up, 200 ms).
- **Cmd+Z / redo:** gap (neighbours make room, 200 ms) THEN grow (the item grows back from its centre, 180 ms) THEN a
  1 px accent outline around it fades (400 ms). Redo of a delete exits again.
- The phases never overlap, so no frame shows two cards on top of each other, except an undo or redo that removes a card clear of every landing (a take-out's macro port card): it runs exit and gap together (`ExitEnterTimeline::exitWithGap`, `CardGlideAnimator::exitsBlockMoves`) so the module slides on the first frame; the grow waits for both. A delete and a macro border exit keep the exit first.
- **Reduce Motion** (`prefersReducedMotion()`): a plain fade in place instead of the shrink or grow.
- **Opt-in snapshot:** the delete paths (`GraphEditor::deleteSelection`; `requestDeleteModule`, a mixer row's Remove and the card layout editor's cancel through `removeWithCardExit`, `UI/Graph/CardRemovalAnimation.h`) open a
  `CardGlideAnimator::Scope` and call `noteExit()` for each card before the removal. An undo/redo scope
  (`Scope(animator, restore=true)`) pictures nothing up front: a restore that frees nodes tears down only those nodes'
  cards in `GraphEditor::detachModuleComponentsFor()`, which pictures each with `noteExit()` first (the
  destroy-and-rebuild fallback tears every card down in `detachAllModuleComponents()`, through
  `noteExitsBeforeTeardown()`), and a card the restore only hid is pictured when the scope closes. A card that is gone afterwards exits and a card that is new enters; a card
  that survives under the same node id is never a ghost. So a parameter-only undo, or one that only moves cards,
  pictures no card at all.
- **Pictures come from the card's raster:** a ghost or glide snapshot is the card's own `ZoomFrozenCachedImage` raster
  (`lastRaster()`, shared, no paint) whenever it has one at the card's size; only a card never painted at that size is
  rendered. Rendering every on-screen card when an undo scope opened stalled each undo of a big project for the
  length of a full repaint of every card.
- **A frame repaints only what moves** (see [rendering](rendering.md#per-frame-work-does-not-grow-with-the-patch)):
  the ghosts and snapshots, the cables on gliding cards, and the retracting cable ghosts, never the whole canvas.
- **Off-screen:** ghosts are made only while the canvas is showing (`Hooks::canAnimate`), so headless tests see the
  final state synchronously; tests force it with `setForceAnimateForTest` and step `applyTimelineAtMs`.
- **Timeline track rows and mixer columns** (`Source/UI/Layout/ExitEnterList/`). Deleting a track (Backspace, Delete or
  the row menu) shrinks its whole row on the timeline, header and the lane line beside it, toward its centre, and the
  rows below then close the gap. Cmd+Z (and a redo of an add) reverses it: the gap opens, the row grows back, a 1 px
  accent outline fades. A mixer column moves the same way, sideways, whenever it really leaves or returns (the undo of
  Add Track or Duplicate Track, and the redo that brings it back), and when a track is deleted: its own channel is deleted
  with it, so its column shrinks away in step with the row (exit 180 ms, then the gap), and Cmd+Z makes room, grows it
  back and fades the outline round the column (on top of its picture, all four sides, not the gap after it). Adding or pasting a track is one movement of 200 ms, no outline: the rows and columns after it make
  room while the new ones grow in exactly the space opened so far (`ExitEnterListPlan::moveWithSpace`; `MainComponent::TrackGrowInScope` arms `armTrackInsertMotion` for the rows), and Cmd+Z and redo of that add run the same way (a track the user then deletes goes back to the shrink-then-close above); a row or column the change pushes out of view (or pulls into it) is drawn from the picture of the other state, so it slides past the edge instead of vanishing;
  a duplicate comes out of its original instead ([duplicate-motion.md](duplicate-motion.md)). The mixer arms nothing: each panel sees a column come or go in
  its own rebuild ([column motion](../mixer/row-motion.md#column-motion)), as do its insert and send rows. An added insert, send, Mod Matrix row or Knowledge note moves with its space the same way, as do its undo and redo; deleting one keeps shrink, then close. Those lists are not told what was added: `ExitEnterListArrivals` works it out from the rows they hold (`AppUndoManager::isLatestStepRestore` keeps an undo or redo from counting as a delete).
  The panels do not animate their real rows. A picture of the list is cut into one slice per row (`ExitEnterListPlan`, pure)
  and an overlay child of the panel (`ExitEnterListMotion`) draws the slices over the real list, which is already in its
  final state; the overlay takes no mouse, no keyboard focus and is hidden from accessibility, and goes when the timeline
  ends, so the restored row or column keeps its focus and title. The picture of a list that loses a row is taken BEFORE the
  change (`TimelinePanelComponent::noteTracksLeaving`, `MixerPanelComponent::noteColumnsLeaving`, called by
  `MainComponent::deleteTrack`, by `AppUndoManager::setTrackListHooks` and, for the mixer, at the top of its rebuild); a
  list that regains a row is pictured after the change. `finishTrackListChange` / `finishColumnChange` start the motion once
  the change and its rebuilds have landed. A change with the piano roll open lands at once. An undo that returns a track wholly out of view glides the list to it instead of growing the row (at once under Reduce Motion): a picture of the list would hold it still while it scrolled. Deleting a track also takes its
  macro and the modules only it used off the canvas (`MainComponent::deleteTrack` opens a `CardGlideAnimator::Scope` around
  the one undo step), so the row, the mixer column, the macro card and the cards leave together by the same exit and gap
  phases, and Cmd+Z grows them all back together. Reduce Motion is the plain fade; Animations Off and an off-screen panel
  are instant.
- **Mod dot panel rows** use the same numbers on real rows: a removed source's row shrinks toward its centre (180 ms), then
  the rows below close the gap (200 ms); an undo opens the gap, grows the row back and outlines it. A row that appears after
  an undo or redo (`AppUndoManager::getRestoreSerial` moved) is the restored kind; a source the user adds just grows in (160
  ms, no outline).
- **Gap closing and neighbours returning** ([layout rule](layout.md#making-room-when-something-grows), "Deleting a
  card"): the cards that close the hole in an open macro, and the neighbours that return to where a deleted card had
  pushed them, move in the gap phase as ordinary `CardGlideAnimator` glides, after the exit. Cmd+Z reverses them in its
  own gap phase before the card grows back.
- **Interruption.** A second delete or undo while the first still moves arms its own timeline from what is drawn:
  every gliding card is rebased to its drawn rect (even when the second change moves no card), and a card still
  shrinking keeps shrinking from its drawn size within the new exit phase. A card that is brought back by the undo
  while its exit ghost is on screen drops that ghost and grows from nothing; a grow-back cut short by a second change
  lands live at once. A Scope that changes nothing leaves the running animation untouched.
- **Macros:** a collapsed macro's card is a ghost of its own, keyed by its macro id (`CardGlideAnimator::macroKey`,
  since a macro card has no node id), and shrinks and grows exactly like a module card. An open macro's
  member cards ghost as usual, and its dashed border, name chip and port strips (a `CardGlideAnimator::Border`,
  captured before the change by `noteMacroBorders`, drawn from that data since the macro itself is gone) shrink away
  with them in the same exit phase. Cmd+Z holds the real border back (`isBorderHeld`) while the ghost grows with the
  cards. A macro that only folds or unfolds is no delete: its card is hidden, not removed, so it never ghosts (the
  [fold](#macro-fold) animates it). A macro that merely loses its border (ungrouped) keeps its modules and does not
  ghost either.
### Adding a module between others

The gap a drag opens between two cards ([layout rule](layout.md#making-room-for-a-module-dropped-between-others)) moves
with the make-room glide: the cards after the insertion point slide aside over 160 ms (`easeOutCubic`), geometry final
at once, cables following, and an open macro's border glides to its new size (`glideHullsFrom`, 220 ms). Moving to
another gap or away turns every card back from where it is drawn, never from where it began. On the drop nothing that
is already in place moves again: the module grows in at its slot with the 8% bounce (`easeOutBackGrow` over 180 ms,
`CardGlideAnimator::noteEnter`, `ExitEnterTimeline::bounce`) and no outline (the outline marks what an undo brought
back), after any glide still running; a card dragged from the canvas settles into the gap with the usual 160 ms glide.
A keyboard insert glides the cards aside, then grows the module in. A module added without a drag that travels (Return
on a library row, a double click) and landing where it was placed grows in the same way, with no gap to open. Cmd+Z glides the cards back and shrinks the module
away; redo is the reverse. A drop, a second drag or an undo while cards still move carries on from the drawn rects.
Under Reduce Motion the cards move at once and the module fades in (plain fade, no growing); with Animations Off, or
off screen, everything lands at once. Ghost slide, cable split and join, outline corners: [insert-motion.md](insert-motion.md).

### Macro fold

Collapsing a macro folds its modules into the closed card; expanding unfolds them out of it, cables crossing the
border slide with it and pushed neighbours glide whole: [macro-fold-motion.md](macro-fold-motion.md).

### Project load reveal

Opening a project on screen, the patch comes to life along its signal flow. The saved view (zoom and scroll) is
restored first and never moves; no card's bounds change at any point (geometry is final at once, like every canvas
animation). `ProjectLoadPipeline` (`Source/UI/Graph/ProjectLoad/`, owned by `MainComponent`) drives it from the end of
`loadBundleFromFile` / `loadAutosaveFromFile`; `LoadRevealAnimator` (owned by `GraphEditor`, `getLoadReveal()`) does the
canvas side; the timing is the pure `load_reveal::Timeline` (`LoadRevealTimeline.h`) and the order the pure
`signalFlowLevels` (`SignalFlowOrder.h`).

- **Order.** A group pops in at once: a top-level module card, a collapsed macro card (with its hidden members), or an
  open macro with every card inside it (nested open macros too) while its border and port strips fade in. Groups are
  ordered by signal flow: Kahn's sort by level over the graph's connections, hidden attenuverters passed through,
  sources first, a feedback loop broken at its lowest-index node, and the output dock (Master, Rec Tap, Audio Output)
  always last.
- **Fast load** (nothing pending once the graph is built): every card is hidden at once, then each level pops in turn,
  the real card scaled by a component transform with `control_motion::growScale` (the 8% bounce) over 160 ms, its alpha
  rising ahead of it. The level step is 40 ms, shrinking so the last level starts within 120 ms however deep the patch.
  A cable draws out from its source jack to its destination over 120 ms (`easeOutCubic`, a cable retract run backwards)
  once both its ends have popped. The whole wave lands within 400 ms and never waits for anything: edits work while it
  plays. An open slower than 200 ms (`kFastLoadMs`) stretches the span by the excess, capped at 900 ms (`kMaxWaveSpanMs`), step cap at most 100 ms.
- **Slow load** (a sample or wavetable still decoding, a hosted plugin still instantiating): every card still waiting
  shows a faint outline at its spot and pops when its assets are in (or at its wave slot, if that is later); its cables
  follow. After the load has taken 400 ms a stage line over the top of the canvas says what it is waiting for
  ("Loading samples 1/3", then wavetables, then plugins) above a slim line of real items in over all items; it fades in
  160 ms and out 110 ms (`LoadStageLine`). Until everything is in, edits wait (canvas, dock, detached panel windows, card knob and fader keys, AI edits): see
  [opening a project on screen](../architecture/project-bundle.md#opening-a-project-on-screen).
- **Sound** starts only when the last cable has landed: the engine's load gate is closed for the whole open and ramps in
  over 15 ms when it opens ([audio-engine.md](../architecture/audio-engine.md#project-load-gate)).
- **Reduce Motion** (`prefersReducedMotion()`): nothing pops or draws; the canvas fades in as a whole over 80 ms. A slow
  load's outlines and stage line still show (they carry information) and a waiting card appears at once when ready.
  **Animations Off**: no motion at all, the outlines and stage line still show. **Off screen** (every headless test, a
  launch before the window shows): the open is synchronous exactly as before and nothing is hidden.
- **Cost.** Frames run only while something scheduled is still moving (a slow load waiting on a file costs none). A
  card's pop is its own transform and alpha, so it repaints only itself; a frame asks for the borders it fades and the
  cables whose drawn length changed (`content.repaint(area)`, the cable memo kept); a card's transform change is not a
  card move (`GraphContentComponent::childBoundsChanged` skips it while a frame applies). A card's raster is pinned at
  its real scale while it pops (`ZoomFrozenCachedImage::pinScale`), so its first paint, made while it is scaled down,
  is still crisp. `GraphEditor::detachAllModuleComponents` and a second open land a running reveal at once.
- **Tests** step it by hand: `ProjectLoadPipeline::setForceInteractiveForTest`, `setClockForTest`, `pollForTest`,
  `LoadRevealAnimator::applyAtMs` (`Tests/UI/Graph/ProjectLoad/`, `Tests/Macros/MacroProjectLoadRevealTests.cpp`).

### Controls arriving and leaving a card

In the on-card layout editor ([editing a layout](module-card-layout.md#editing-a-layout)) a control that is added
or hidden moves the same way (every other write of the editor glides too: [Edit Layout writes glide](undo-glide.md#edit-layout-writes-glide)): the pure numbers and the leaving picture are `synth::ui::control_motion`
(`Source/UI/Layout/ControlMotion.h`), and `CardLayoutOnCardEditor` drives them with its `ReorderFramePump`s.

- **Add:** the layout is written at once and the new control grows in from its centre (a fader along its length
  only), 0 to 1.08 to 1 over 200 ms (`growScale`), its alpha rising with it. It is the real widget, scaled by a
  component transform, so every frame goes through the card's cached image like any other repaint.
- **Hide:** a picture of the control (`ShrinkGhost`, taken before anything changes) shrinks toward its centre over
  150 ms (`shrinkScale`) while the control itself is made invisible under it, and the card keeps its layout until
  then: nothing moves under the shrinking picture. When it has gone the hide is written and every control the
  rebuilt card moved glides from where it stood, 200 ms (`kCloseGapMs`, through `startGlide`). Another edit, Done,
  or the next Hide writes a hide still shrinking first (`flushNudge` runs `flushPendingHide`); Cancel drops it and the
  control is shown again. Parts of the card that are not outlined controls (the card's own buttons, its jacks) take
  their new place at once.
- **Reduce Motion:** an 80 ms fade in place instead of the grow or shrink.
- **Off-screen:** nothing is animated and the write is immediate; tests force the animated path with
  `setForceAnimateForTest` and step it with `setShrinkGhostProgressForTest` / `applyAddFrameForTest`
  (`OnCardControlMotionTests.cpp` paints the canvas at each step and checks the drawn size changes frame by frame).

Both are usually started from a call-out (the control's panel, the Add control panel) that closes at the same time.
That close must not use the platform's own window animation: see [Popup windows](#popup-windows).

### Drag-and-drop cursor

Every place the user drags an item to move, reorder or drop it shows the grabbing-hand cursor,
consistently, through one header-only helper: `Source/UI/Layout/DragCursor.h`
(`synth::ui::dragGrabCursor()`, `dragCopyCursor()`, `showDragCursor(component, copying)`,
`endDragCursor(component, rest)`). No site sets `DraggingHandCursor` or `CopyingCursor` by hand.

- **Reorder handles** (a bottom-dock tab, a timeline track header row, a mixer column header) keep
  the normal arrow on hover and press. Each calls `followDragCursor(handle, dragging)` on every
  mouse drag, with whether its owner's `ReorderDragAnimator` is really dragging (past the 4 px
  threshold, not cancelled by Esc), and `endDragCursor(handle)` on release before any hook that can
  destroy it. So the dragging hand appears the moment the press becomes a drag, and the arrow
  returns on release, or on the first pointer move after Esc. A child that can start the drag (a
  track's name, a mixer column's name label) is a `CursorDelegatingLabel` showing
  its handle's cursor. Direct, Master and pinned mixer columns never drag, so never show the hand.
- **Small grab handles** (a thing whose only job is to be picked up: mixer zones row, list drag
  handles, MIDI-remote controller surface cell, module library row, timeline ruler marker flag)
  show `juce::MouseCursor::DraggingHandCursor` on hover AND during the drag.
- **Tool-driven canvases** (timeline clips, piano roll notes, module cards, macro cards) keep the
  tool cursor on hover (`ToolCursors.h` / `applyToolCursor` stay in charge). The grab cursor shows
  only once a move drag has actually started (past its threshold), the copy cursor shows while an
  Option/Alt copy-drag is active (toggling Option mid-drag switches between copy and grab), and
  the tool or normal cursor returns on release or Esc.
- **Out of scope:** cable drags between ports, value drags (knobs, faders, sliders, curve points),
  resize handles, marquee selection, pan/scroll, and OS file drops.

## Popup windows

Right-click menus and their submenus, ComboBox dropdowns, call-out popovers, the note-length popup ([note-length-menu](note-length-menu.md)), alert boxes and
dialogs (Settings, Export, confirmations) all appear and disappear with the same soft motion. One kind of call-out is
no exception: a popover opens through `launchPopover` or a `PopoverSlot` (`Source/UI/Layout/PopupHost.h`, see
[card popovers](card-popovers.md)), which rises 8 px out of the side facing its anchor while it fades in, leaves
through `PopupMotion::dismissCallOut` on Esc, on a press on its button or on its area, and fades out on a click away
too. Opening is one sequence: the open fade only ever rises, the close fade only ever falls, and a press that closes
it is consumed so it cannot reopen it. The mechanism is `synth::ui::PopupMotion` (`Source/UI/Layout/PopupMotion.{h,cpp}`); the numbers and the
frame math are pure functions in `synth::ui::popup_motion`, unit-tested in
`Tests/UI/Layout/PopupMotionTests.cpp`. It reuses `AnimationDriver` and the easing helpers above. On macOS a popup is a child of the window it opened over: a press raises the main window before the app hears the click, and only a recording of a real click shows the flash that causes.

| | In | Out |
|---|---|---|
| Opacity | 0 to 1, linear in time, 160 ms | 1 to 0, linear in time, 110 ms |
| Slide | starts 4 px toward the anchor, ends at rest (`easeOutCubic`) | 2 px back toward the anchor (`easeInCubic`) |
| Reduce motion | plain fade, 80 ms, no slide | plain fade, 80 ms, no slide |

The opacity is linear in time while the slide keeps its cubic ease (`popup_motion::alphaAt` takes the cube root of the
eased progress). With a cubic on the opacity too, a leaving menu was still 87% opaque halfway through and vanished in
its last third, and an arriving one was 87% there halfway: both read as a pop (measured on the real app as
the ghost window's opacity per frame).

**Pickers grow out of their opener.** A popover whose content says `PopoverContent::growsFromOpener()` (every `ModMatrixPicker`: the
source, parameter, modulator, track, Replace with, mixer insert and instrument pickers) does not rise: `PopoverBox` gives it
`popup_motion::growStyle()` with the content as the `body` and the middle of the area the box points at as the pivot, so the
list grows out of the row or button that opened it and shrinks back into it on Esc (the shared out leave: one fall in opacity
and scale, then the box is gone). `PopupMotion` scales only the body, but a call-out paints its own background, arrow and
shadow, so `PopoverBox::paint` applies the content's transform to the box's painting and repaints the whole box while the
content is transformed; it also ignores the child-bounds change a transform raises, which would otherwise re-place the window
around the scaled content on every frame. Reduce Motion is the 80 ms fade with no scale, Animations: Off is instant. A Macros controller's settings grow out of their control the same way ([160 ms in, 110 ms out](macro-controller-settings.md)). A popover
whose content does not grow keeps the 8 px rise. Tests: `PopupDismissPaths` (`APickerGrowsOutOfWhatOpenedItAndItsBoxBackgroundGrowsWithIt`,
`APickerShrinksBackIntoItsOpenerOnEscapeAndLeavesOnce`). The Edit Layout bar and its glow take the same grow out of the card's top edge (230 ms in, 170 ms out, every close; `CardLayoutOnCardEditor::fadeTo`, `OnCardEditTab.*`).

"Anchor" is the pointer: the window slides away from `Desktop::getMousePosition()` along the axis
it sits furthest off it (`popup_motion::slideDirection`). A menu opened with its corner at the
pointer, a dropdown under its combo box and a popover under its button slide down; a menu flipped
above its anchor slides up; a submenu beside its parent row slides sideways; a window with the
pointer inside it, or a dialog opened from the keyboard, slides down. Reduce motion is
`synth::ui::prefersReducedMotion()` (`ReducedMotion.h`): the Animations preference (below), which follows macOS Reduce motion by default; other platforms do not read a system setting yet and answer false. It is read each time a popup shows or hides.

The confirmations with a **Don't ask again** box (removing an LFO, deleting a track with Backspace or Delete) are one
window, `showConfirmDontAsk` (`Source/UI/Chrome/ConfirmDontAskDialog.{h,cpp}`), which attaches `PopupMotion`, so they fade
in and out like any alert (`showConfirmChoice`: a second button, own box label). `buildConfirmChoiceWindow` builds and lays it out without showing it: the box's left edge is the message text's left edge (`kAlertTextLeft`) and the box is as wide as the text, so its label reads left-aligned under the message. The deleted track's row then shrinks away, like the menu's Delete Track.

**Tooltips** are the exception to "popup windows": they are children of their app window, so they
do not go through `PopupMotion`. See [Tooltips](#tooltips).

**How windows are caught.** JUCE has no "window created" event, so each kind is caught at the
earliest look-and-feel call that receives it, before it is first shown
(`AppLookAndFeelWindowMotion.cpp`):

- menus, submenus and ComboBox dropdowns: `preparePopupMenuWindow`;
- alert boxes made by `AlertWindow::showAsync`/`showMessageBoxAsync`/`ThreadWithProgressWindow`:
  `createAlertWindow`;
- call-out boxes: `getCallOutBoxBorderSize`, which the call-out asks for in its constructor;
- dialogs (`DialogWindow::LaunchOptions`) and hand-built `AlertWindow`s have no such call: launch a
  dialog with `PopupMotion::launchDialog(options)` instead of `options.launchAsync()`, and call
  `PopupMotion::attach(*window)` before `enterModalState` on a `new juce::AlertWindow`. Every
  existing site already does. A dialog whose motion needs the window itself (a grow-out-of-the-card
  `Style` that points at the window, resize limits that must hold on frame 0) uses
  `launchDialog(options, makeStyle)`: `makeStyle(dialog)` runs once the window exists and before the
  first frame, so the window never shows unstyled. `launchDialog` also sets the themed window
  background ([theming](theming.md#themed-widgets)), never JUCE's light grey. A tool window that must
  not be modal (the shape editor, so a shape can be dragged onto it from the main window) builds its
  own `juce::DialogWindow` subclass that deletes itself on close and shows it with
  `PopupMotion::launchNonModalDialog(dialog, owner, makeStyle)`: the same motion, close keys and
  tooltips, kept above `owner`'s window (a child window on macOS, always-on-top elsewhere), and
  deleted by `deleteOpenModalDialogs()` on quit if it is still open.

`attach` installs one self-deleting listener per window. It starts the slide the moment the window
becomes visible (frame 0 is applied before the first VBlank, a watchdog timer finishes the move if
the VBlanks stop coming, so a window can never stay invisible) and never delays input: the window is
fully clickable from its first frame, only its opacity and a few pixels move. It does nothing for a
window without a native peer (every headless test, a call-out given a parent component) or while
`PopupMotion::setEnabled(false)`.

**Leaving.** Every close the app decides itself (Escape, a Close or choice button, a pick in a popover,
a programmatic close) goes through `PopupMotion::dismiss(window, reallyClose)`, which fades the LIVE
window out (110 ms, 80 ms plain fade under Reduce motion; the table above) and runs `reallyClose` one
turn after the fade ends. Never close a popup directly: `closeHostingWindow` (`DialogKeyboard.h`, the
Escape path of every dialog and call-out), `PopupMotion::dismissCallOut(box)` and
`PopupMotion::dismissModal(window)` (an `exitModalState(0)` of a `LaunchOptions` dialog) are the three
forms (never `closeButtonPressed()`, `exitModalState(0)` or `CallOutBox::dismiss()` called directly; `PopupMotionUsers.EveryUserIsRegistered` fails for a file that calls these without a registered motion test or a ticketed gap; `Tests/UI/Layout/PopupMotionTests.cpp` and `Tests/UI/Settings/SettingsWindowEscapeFadeTests.cpp` reach the animated path with `PopupMotion::setAnimateOffScreenForTest(true)`). `reallyClose` runs at once, before `dismiss` returns, for a window with no native peer, one
that was never attached, one not showing, or with the engine disabled, so headless runs and the full
test suite see the final state immediately; the frame driver only runs while a fade runs. While the
fade runs the window ignores the mouse, is always-on-top (the press that closes a popup also raises the app window, which buried the fade so a panel seemed to pop out on a click-away; put back if the window lives on) and a second `dismiss` does nothing, so a choice cannot fire
twice. `PopupDismissPaths` (`Tests/UI/Layout/PopupDismissPathsTests.cpp`) closes each popup kind by Escape, a click outside and the app deactivating and reads the frames. Tests reach the animated path with `PopupMotion::setAnimateOffScreenForTest(true)`.

Closes JUCE performs itself (click-away on a menu or call-out, a menu row chosen, an alert button, a
dialog's title-bar button) cannot be deferred, so they leave on a picture of the window: a
click-through, shadowed window at the same place that fades and slides back, then deletes itself. A
plain window (menus, alerts, call-outs) is pictured with `createComponentSnapshot`; a window with a
native title bar (the app's dialogs) is pictured, title bar included, from its `NSView` on macOS. A
window deleted while still flagged visible leaves with the picture taken while it was open. A window
that `dismiss` faded gets no picture (it already faded). `PopupMotion::getNumLeavingGhosts()` counts the pictures on screen, for tests (`PopupMotionLeaving`).
The picture is always-on-top: when a menu closes, JUCE brings the app window to the front, and a picture at the normal window level was buried under it at once (the menu seemed to just disappear).

**Choosing a menu row.** JUCE deletes the chosen menu (or ComboBox list) without hiding it and runs the choice before any posted work, so a picture opened after the deletion left a gap as long as the choice took: the menu vanished, came back, then faded. `PopupMotion::attachMenu` (menus only) attaches a modal callback of its own. The callback attached last runs first, so it hides the window while it is still whole and the menu leaves as on Escape. A submenu is deleted with no callback at all on every close; its picture is retaken on each repaint, so the lit row stays lit, and on macOS it opens inside the deletion, with no gap. Windows and Linux open it one turn later (opening a native window there while another is being destroyed crashed on Windows). Tests: `PopupMenuChoose` (`Tests/UI/Layout/PopupMenuChooseTests.cpp`), which reads the screen from inside the choice's callbacks, where the gap was.

A close that is itself asynchronous (a call-out's `dismiss()` only posts its hide) leaves the window faded out until
it has really gone: the window is made whole again (alpha 1, rest position) one message-loop turn after
`reallyClose`, never while it is still on screen. Restoring it straight after `reallyClose` flashed the call-out back
at full opacity for a frame.

On macOS the platform's own window animation is turned off for every attached window
(`NSWindow.animationBehavior = None`, `PopupMotionMac.mm`). AppKit otherwise animated a closing call-out out a second
time (a ~200 ms fade and shrink) after ours, and while it ran the app window's new frames did not reach the screen:
a control growing or shrinking on the card behind the call-out froze on one frame and then jumped to the end
(measured on the real app with a screen recording; the app itself painted every frame).

**What leaves without a live fade, and what does not animate at all.** The "still instant" list at the end of this
section is the whole of it, with a reason for each; everything else in the app that opens or closes a window fades.

- The help call-out of the module library closes through `PopupMotion::dismiss` like any call-out (its box is hidden and
  deleted one turn after the fade). Its pin and un-pin swap the popup between the call-out and the floating panel in
  one call (the content cannot be in two hosts), so that switch is a hand-off, not a close. The pinned panel's own close
  is a `FadeVisibility` ([fading things](#fading-things-in-and-out)).
- A `ModDotController` destroyed with its popover, and a window that JUCE deletes while it is still shown, leave on the
  picture taken while it was open (the leaving picture above), so they fade too.
- Detached panel windows (`DetachedPanelWindow`) are attached to `PopupMotion` with a fade-only style (no slide, because
  the window persists its own position): they fade in when they open, fade out when their close button asks the host to
  redock (`PopupMotion::dismiss`), and leave on a picture when the host redocks them itself.
- Tooltips fade ([Tooltips](#tooltips)); the app gives no call-out a parent component (every call-out is its own window),
  so there is no parented call-out to fade.
- The leaving picture is a snapshot, not the live window: a dialog closed within 160 ms of opening has none and just
  disappears.
- Fading uses the window's own opacity: Windows and macOS honour it, a Linux X11 session without a compositor shows the
  slide only.

**Still instant, and why.** Nothing else appears, disappears, resizes or moves without motion. These do, each for a reason
that is not "nobody got to it":

| What | Why it is instant |
|---|---|
| A native-title window closed by JUCE itself (title-bar button) on Windows or Linux | There is no way to take a picture of the title bar there, so there is nothing to fade; the opening still animates and an app-decided close fades the live window on every platform. |
| Hosted-plugin editor windows (`HostedPluginEditorWindow`) | The window's content is the plugin's own native view, often GPU-drawn: a picture of it can come out blank or stale and the plugin owns how it redraws under a changing window opacity. |
| The main window | The operating system owns its opening, closing and resizing (launch, quit, full screen, a drag of the edge). |
| The choose-a-row accent flash of a menu | The menu's rows are JUCE's own components and JUCE reports the chosen id only once the window is closing, so the app has no row rectangle to flash; the leaving picture is taken from the window JUCE is already closing. Drawing the flash would mean replacing the popup menu with an app-made one. |
| `NonModalLabel`'s modal-state exit | Nothing is drawn: it ends a modal state so the accessibility tree stays whole, not a window or a control. |
| Keyboard focus indicators (the ring round a control, the outline round a focused panel) | They show where the keyboard is the moment a key or click lands there; an eased ring would trail the focus a screen reader and a keyboard user already act on. They are not a layout change, so the no-pop scenarios mark the step `instant`. |
| A fold arrow under Reduce Motion | A turn is movement, so it flips at once (the header's rows still fade); [fold chevrons](#fold-chevrons). |

## Motion rules

Every animation in the app follows these; a new one that cannot is a design question, not a
shortcut.

- **Everything animates.** Nothing in the app appears, disappears, resizes or moves without motion. Reduce Motion
  turns that motion into a short fade (80 ms); Animations: Off makes it instant. A change that stays instant
  needs a written reason in these docs (the "still instant, and why" list in [Popup windows](#popup-windows), or a
  note on the individual animation); a change with no reason written down is a bug.
- **Scroll glide.** A trackpad's wheel events (`isSmooth` or `isInertial`) arrive at the pad's rate, not the screen's, so no scroll
  surface applies them one by one: each routes them through `WheelScrollRouter` (`Layout/ScrollTween.h`), whose per-axis
  `ScrollFrameSmoother` lands a share of the backlog once per display frame (one view move, one repaint), and a mouse notch
  eases through `ScrollTweenRunner`. Surfaces: the timeline (both axes), the piano roll, the drum machine, the canvas pan,
  the Sounds list and the mixer's viewports (`SmoothWheelViewport`, in `MixerSectionViewport.h`). A zoom settles the backlog first; a move that changes
  nothing (a clamp, the same whole pixel) repaints and notifies nobody; a fling into an end stops there. Reduce Motion and
  Animations Off take the driver's own path. Guard: `TrackpadScrollSurfaceTests.cpp`, `MixerTrackpadScrollTest.*`, `SoundBrowserTrackpadScrollTests.cpp`
  (a new scroll surface adds its swipe test there).
- **Edge scroll.** A drag held at the edge of a view (the canvas, the controller surface, every timeline drag) pans
  it at display refresh, never on a fixed-rate timer: `EdgeScrollPump` (`Source/UI/Layout/EdgeScrollPump.h`) runs one
  `juce::VBlankAttachment` frame per refresh while the follow is live, turns a speed in px per second into that frame's
  step (the frame time clamped to 1/30 s, so a stall never leaps), eases the speed toward its target over 100 ms (in
  and out), and moves only whole device pixels (logical ones on the timeline), carrying the fraction, so a 120 Hz screen
  draws twice the steps at half the size and the view covers the same ground a second. Reduce Motion and Animations
  Off keep it unchanged: the pan is the drag's own feedback, like the playhead, not decoration. Lists that reorder
  (`ViewportDragFollower`, through `ReorderDragSession::follow` or on its own) run on the same pump and the same intent
  rule, and no longer use JUCE's drag auto-repeat. Guard:
  `EdgeScrollPump.NoEdgeFollowerRunsItsOwnTimer`. Research: Cubase's and Figma's edge scroll moves continuously at the
  display's rate with a speed that grows toward the edge; neither steps in timer beats.
- **Parts move with their container.** A knob, jack, label or cable on the card itself (a jack's own cable stub, a port row) that appears or leaves with its card, row or panel starts on the container's first frame and ends on
  its last, with its duration and ease, never after it (Macros count). Guard: `PartsMoveWithContainerTests.cpp`; a new such surface joins its `partsWithContainer()` registry. A cable to another card is not a part: it draws out after its card has grown in and pulls back before the card shrinks ([cables after their card](undo-glide.md#cables-after-their-card)).
- **Undo and redo.** Anything that glides forward glides on undo and redo; a new move surface adds its entry to the
  checklist in `Tests/UI/Layout/UndoGlideSurfaces.h` ([undo-glide.md](undo-glide.md)).
- **View jumps animate.** Showing something on the canvas (a mixer insert or column, Go to Output, a card the arrow
  keys step to, a dropped card that landed off screen, a click on the mini map) flies the view with `GraphEditor::flyViewTo` (200 ms
  `easeOutCubic`, the wheel pan's `ScrollTweenRunner`), never `centreViewOn`, which stays for the minimap's drag (its press flies). At
  once under Reduce Motion, Animations Off or off screen; any user pan, drag or zoom cancels it. A target in a collapsed
  macro flies while the macro unfolds. Guard: `ViewFlyRegistry.*` (`GraphEditorViewFlyTests.cpp`).
- **Durations.** Hover state 80–120 ms. A small reveal or tooltip 160 ms in, 110 ms out. Menus,
  call-outs and dialogs: see [Popup windows](#popup-windows). Reorder
  make-room 160 ms, settle 140 ms. Panel slides are unchanged (190 ms, `easeInOutCubic`).
- **Easing.** `easeOutCubic` for anything arriving or moving into place; `easeInCubic` for anything
  leaving or being sent back. `easeInOutCubic` stays for the panel slides, where a thing both starts
  and stops at rest.
- **Origin.** A thing appears out of the element that caused it and returns into it; the direction follows where it sits
  (a popover under a button grows down from it, a bottom panel rises from its edge). Direction counts both ways: an exit
  shrinks toward where its entrance came from, a return grows from where its exit went, and an undo or redo is the same
  motion played backwards, never a different one. A surface that grows and shrinks blocks picks its origin on purpose
  with the shared `MotionOrigin` (`Layout/MotionOrigin.h`: Left, Right or Centre, `scaledTowardOrigin`/
  `transformTowardOrigin` for the picture), records the origin it used, and gives the same one to the reverse step; what
  sits inside a block (its clips) scales toward the block's origin, so block and contents are one picture. An edge exit
  eases with `easeOutCubic` like the neighbour closing up behind it, over the same time, so the two stay one edge
  (`exitProgress`); a Centre exit keeps `easeInCubic`. A second step mid-motion starts from the size the thing is drawn
  at. [Sections](../timeline/sections.md#motion) and the other animated surfaces: guard `MotionOriginPairTests.cpp`.
- **Reorder.** The dragged item stays under the grab point, its neighbours make room, and nothing
  teleports. One shared helper (`ReorderDragAnimator`) serves every reorderable list — never a
  second implementation per list. See [Reorder drag](#reorder-drag).
- **Drag and drop.** Every drag-to-move shows the grab cursor (copy cursor for a copy), the moving item or a ghost of
  it follows the pointer, and a reorderable list makes room with `ReorderDragAnimator`: see
  [Drag-and-drop cursor](#drag-and-drop-cursor) and [Reorder drag](#reorder-drag).
- **Toolbar.** A top-bar button eases its hover (110 ms in, 90 ms out), press (80 ms) and lit chip
  (160 ms in, 110 ms out); on hover its glyph lifts 1 px and does one small per-icon motion, never
  more than 2 icon units from rest. Under Reduce Motion nothing moves and only the colours change:
  [What moves, and how](#what-moves-and-how).
- **Macro fold.** A macro's modules fly into its closed card (200 ms each, 35 ms apart, all landed by 320 ms) and out
  again with the 8% bounce; the border always holds every module: [details](#macro-fold).
- **Swapping controls.** Controls that swap in a cell (a Sync flip) shrink out over 190 ms, then the arriving ones
  grow in with the 8% bounce; never both at once ([details](#controls-swapping-in-place)).
- **Tooltips.** A hover tooltip fades in over 160 ms and out over 110 ms, with no slide, and shows at once under
  Reduce Motion: [Tooltips](#tooltips).
- **Toasts.** A toast slides up 10 px while fading in (170 ms) and fades out (130 ms); a toast that replaces one still on
  screen glides the pill to its new width while the old content cross-fades into the new (140 ms `easeOutCubic`),
  never swapping text and width in one frame: [toast](chrome.md#toast).
- **Popups.** A picker grows out of the row that opened it and shrinks back into it, like the mod dot panel
  ([Popup windows](#popup-windows)). Any other menu, dropdown, popover, alert or dialog fades in while sliding 4 px away from its anchor and leaves
  the same way, 2 px back; Reduce motion makes it a plain 80 ms fade. Every close (Escape and click-away included)
  leaves this way (`PopupMotion::dismiss`, never a direct close), and lands at once when not on screen. One shared
  mechanism, never per call site: [Popup windows](#popup-windows).
- **Mini map.** The graph editor's mini map fades and slides 12 px out of / into its corner when
  toggled (160 ms in, 110 ms out, plain 80 ms fade under Reduce Motion): [mini map](minimap.md#show-and-hide-motion).
- **Interruption.** A retargeted animation starts from the CURRENT value, never from its start: a
  re-toggle, a second insertion change or a drop mid-glide continues from where the thing is.
- **Time-bounded.** Nothing repaints once it has settled: frames run for a finite duration and
  stop (see [the time-bounded animation rule](#the-time-bounded-animation-rule)).
- **Drag-copy (Option-drag, used by the piano roll).** The original stays put at full opacity. A copy ghost (raised
  surface, 1 px `accent` border, soft shadow, about 0.85 opacity) follows the pointer at the grab offset, with the copy
  cursor, and on drop settles 140 ms `easeOutCubic` into the real item. Toggling Option mid-drag switches between
  copy and move without restarting the drag.
- **Insert between.** A module dragged between two cards makes room for itself: the cards after it glide aside
  (160 ms), its ghost slides to the gap, it lands with the 8% bounce, Esc or moving away glides them back:
  [Adding a module between others](#adding-a-module-between-others).
- **Cancel (Esc, or a release over no valid target).** The dragged item or ghost returns into its origin in 140 ms
  `easeInCubic` (a ghost also fades), its neighbours glide back in 160 ms, and nothing is committed.
- **Keyboard moves of points glide**: a hold ramps like the cursor glide and is one undo step; discrete steps (a tap, a
  snapped step) ease the drawn point 160 ms, except snapped steps that come faster than the ease runs, which move the
  drawn point with the hold; a snapped hold tops out at 12 grid steps a second; the value bubble sits on the drawn
  dot; plain under Reduce Motion ([details](../timeline/automation-points.md#keyboard-moves)).
- **Snapped clip drags glide**: dragging a clip's edge or body with snap on eases the drawn clip and its notes 160 ms
  from each grid line to the next (the same tween as an undo), final at once underneath; steps under 1 px (snap off) stay
  plain, the glide carries across the drop, and Reduce Motion lands each step at once
  ([details](../timeline/clips.md#edge-sizing)).
- **A selection box eases to its new rectangle and follows what it frames during a drag**
  ([details](../timeline/automation-points.md#stretching-a-selection)).

## Fading things in and out

`synth::ui::ShownFade` (`Source/UI/Layout/UIAnimation.h`) is the one fade for a floating label that is a component's alpha (the mod dot tooltip, and the mod hover chip under a knob through `synth::ui::ModChipFade`, which keeps the last rows through the fade-out and repaints only the card; it also falls when the dot's sources panel opens and rises when it closes, `ModDotController::repaintCard` making the card repaint at each): `fadeTo(shown)` runs 160 ms in and 110 ms out (the mod hover chip runs a gentler 220 ms in and 160 ms out: it shows the instant the pointer rests on a knob, with no ~500 ms hover delay, so the fade is its whole entrance), 80 ms under Reduce Motion, and lands at once when its host is not showing or Animations are Off.

Anything that appears or disappears in place (not a popup window, which is [PopupMotion](#popup-windows)) uses one
helper, `synth::ui::FadeVisibility` (`Source/UI/Layout/FadeVisibility.h`), never a bare `setVisible()`:

- **Numbers.** 160 ms in, 110 ms out, linear in time (the popups' and tooltips' numbers); a plain 80 ms fade under
  Reduce Motion (`motionMs`); no time at all under Animations Off. One `AnimationDriver` per helper, no timer.
- **Hide after the fade.** Hiding keeps the components on screen and takes them out only when the fade has ended
  (then their alpha goes back to 1). Showing makes them visible at alpha 0 first, so frame 0 is already a fade
  frame. A reversal starts from the current opacity. While a fade-out runs the components ignore the mouse, so a
  button cannot be clicked twice.
- **Logical state is immediate.** `isShown()` is false the moment a hide starts; owners that decide things from it
  (the Welcome screen's `isWelcomeScreenHidden()`, a banner's strip) read that, not `isVisible()`.
- **Height strips.** An owner that also tweens a height passes `onFrame` and reads `progress()` (0 to 1): the
  AI chat's banners and the plan badge size their strip as natural height times `progress()`, so the rows around
  them slide instead of jumping.
- **Off screen lands at once.** When the parent is not showing (every headless test) the final state lands before
  `setShown()` returns and `onFrame` is not called, so the caller's own layout after it is right either way. Tests
  force the animated path with `FadeVisibility::setAnimateOffScreenForTest` and step by hand with
  `stepAllForTest` (`Tests/UI/Layout/FadeVisibilityTests.cpp`).
 What shows through a fade is only the theme's page colour: `MainComponent` is opaque and `syncWindowBackground` gives the window `bg0` on attach and every theme switch.
Where it is used: the Welcome screen hiding and reopening; the AI chat's hosted-mode notice, Upgrade to Pro strip
and downgrade notice, its Cancel button and thinking spinner (which keeps pulsing until it has faded out); the plan
card's feedback comment row (on a rating) and details panel (Show details), which fade while the card grows or
shrinks to fit; the usage widget's pill, pie and signing-in dot (they cross-fade as the state changes) and the panel's Upgrade link; a second row of chips above the request field (eased; a chip that leaves or changes row fades out as a `FadeOutPicture`, then the chips that stay glide, then arrivals fade in, so none passes over another, `ChatChipRow`; a chip whose words change glides while they cross-fade, `ChipWordsButton`); the plan badge; the bottom dock's tabs (Timeline, Mixer, MIDI Remote), which cross-fade as the leaving host fades
out over the arriving one (the active tab lands at once; the leaving panel's own visible flag follows its host's fade); the
piano roll opening and closing against the clip lanes (closing fades a `FadeOutPicture` of the roll as it was, since the roll empties itself on close); the
routing pane's canvas node, Show on canvas link, MIDI destinations and mixer channel row, whose heights follow the fade
so the sections below slide; a track header's channel chip and fold arrow, whose widths follow the fade; a new
modulator row with its band in the lanes; and the mixer's sections closing and opening (the height slides in every column from the fade's `progress()`, see [the shared sections](../mixer/panel.md#shared-sections)), its Direct and Master columns being shown or hidden, a pinned zone, the empty hint, a column header's colour dot and sources badge, the "+ Send" row and the zones pane's Show all.
The status bar's transient and sticky messages do the same with their own
driver: the message fades in over the normal text (160 ms) and the normal text returns as it fades out (110 ms),
the cleared message's words staying painted until then. A message that replaces a different one already fully showing cross-fades the old words out and the new in on that same driver (100 ms, plain 80 ms under Reduce Motion, at once under Animations Off); the same text again does not swap. The curve window's hint line and the Filter shape editor's status line fade too (a `FadeAmount` each): the hint cross-fades
into "Snap on" / "Snap off" on J and back 1.8 s after the last press, a second press cross-fades the old message into the new
one, and the status text is the new one at once while only its alpha animates (`ModCurveWindowContent::hintAlphas`). Inside a module card, the Show Scope panel and the Filter's response picture (with the Spectrum icon; hidden it folds to a strip that keeps the icons), the LFO's custom wave section (curve editor, Grid, Shapes and Tools), the ADSR's
Show Envelope Graph view, the More row's controls (also when a cable drag that opened the row leaves the card, is released elsewhere or is cancelled, [module card](module-card.md#the-more-row)) and a layout section that comes or goes with a mode fade the same
way, and the card's height follows (`CardBlockFade`, `Source/UI/Graph/CardBody/CardBlockFade.h`, a `FadeVisibility`
plus `height(full)` = `full * progress()`): each frame re-measures the card, so the rows below slide, and the
neighbours make room once per direction (a growing card asks for its final footprint when the fade starts, a
shrinking one gives the room back when the fade has ended; never per frame, which would push and pull them and
rebuild every cable 60 times a second). Blocks that can change together (the morph section's) all start first, then ask once, for the size the card ends at (`MorphShapesCard::requestRoomForFinalSize`): a request between two of them pulls a just-pushed neighbour back under the growing card. The panels' bounds shrink with the fade (they are never clipped, so nothing
overlaps what is under them); the More row's controls sit at full size and the card's bottom edge clips them. A
conditional section that is not a swap is laid out at once when it comes and fades in; when it goes it stays laid out
(`holding`) until it has faded out, then the card closes up. A swap of controls in place keeps its own motion
([Controls swapping in place](#controls-swapping-in-place)) and starts no fade. Every fade frame invalidates the
card's cached raster through the child's own `setAlpha`, so a card repaints exactly while a fade runs and not after.
The Pick on canvas overlay (`PickTargetOverlay`) fades the same way as one whole component: it takes no click from the
moment Esc or a click ends it, and its outlines stay painted until it has faded out. The mod dot's own Pick on canvas
layer (`ModDotCanvasPicker`) fades its outlines and the faded-back cards with the mode (`FadeAmount`, below), the panel's
body goes to 40 percent with it, and the choice list grows from the pointer. Settings and dialogs use it too: a Preferences group that a
fold or a search filter takes out (the group's rows fade while their slot is squeezed to `progress()` of its height, so
the rows below and the next section's header slide up; one group, one `FadeVisibility`, made on its first layout and
landing at once then), the Export Audio dialog's options page (which cross-fades into the progress page) and its
bit depth and bitrate rows (which cross-fade in their shared slot), the Configure I/O dialog's "Add a port" shape box
and voices editor, each row's voices editor (the shape box slides over as its block grows) and the "No inputs yet" /
"No outputs yet" hints (the section below slides with the hint's height), the piano roll scale panel's custom scale
editor (its keys, name field and Save, clipped to the height reached while the controls below slide), and the AI
settings tab's host label and address box and its Custom server / Use hosted server buttons (fixed slots). The
Preferences section headers fade as one when the All view shows or hides them (a category change, a search), and the
fold-all strip fades with its height following `progress()` so the rows below slide. The Keyboard Shortcuts tab folds
the same way (all their frames share one layout, `FadeLayout`): each row (and a section header the search drops) is one `FadeVisibility` whose slot is squeezed to
`progress()`, a fold and a search filter alike, so the rows below slide; its "No matching shortcuts" line is a small
non-interactive child that fades in under the rows as they close up and out when the search clears. Settings > Sound packs rows do the same with their details:
a row's height is its closed height plus `progress()` of the credit's fade (the credit stays clipped to the row), so the
row's bottom edge and the rows below glide over the 160 ms in and 110 ms out, the list lays out again on every frame and
the scroll position holds when a row above the viewport grows; a remembered-open row starts open with `snapTo`. `FadeVisibility::snapTo(shown)` lands on a state at once, for the first layout of
something already on screen so what was there from the start does not fade.

The MIDI Remote panel uses it too: the inspector and the orphan view cross-fade in the same spot; the page strip
fades with the selected controller; the Detect hint and the handshake port warning rows fade while the toolbar's
height follows `progress()` (the toolbar's `onPreferredHeightChanged` makes the panel lay out again, so the surface
slides rather than jumps); the undo cue fades; the inspector's control fields fade as one group, with their
divider, when a control is selected or the selection empties; the Add Controller button fades out in a plugin and
back in. Controls added to or removed from the shown controller on the surface do not fade: they grow in and
shrink away like controls on a card (`control_motion`, `ControllerSurfaceMotion.cpp`: 200 ms grow with the 8%
bounce, a picture of the removed control shrinking 150 ms, a plain 80 ms fade under Reduce Motion). Switching to
another controller, or anything off screen or under Animations Off, lands at once.

The rest of the small swaps use it too. The Card Layout Editor's panels: the on-card control panel's rows (Size and
Direction cross-fade in one shared slot, the Range row and its hint fade while the panel grows or shrinks, rows being
squeezed into the room they have rather than overlapping), the "parameters missing" line of the list editor, and the
ADSR strip's Controls switch (the "+ Add control" button slides over as it fades). The module library's help
popover: a section's body fades while its height tweens, so the sections below slide and the call-out resizes each
frame. A docked panel's header strip (`DetachablePanelHost`) when its header moves into the tab strip: the panel slides
up as the strip fades; detaching or re-docking mid-fade lands it first (`snapTo`), since the window borrows the
strip's components. The MIDI destination and key pickers fade the rows their search filter takes out or brings
back, and the list closes up (`FilteredRowFades`, `Source/UI/Layout/FilteredRowFades.h`: one `FadeVisibility` per row
and header, each leaving row keeping a slot squeezed to `progress()` so the rows below slide, and the highlight, Return
and a click only ever land on rows still logically shown). The next keystroke retargets every fade from its current
opacity, so typing never waits on a fade. The Mod Matrix picker applies the same rules itself over its on-screen
rows. The help popover's own close fades: the call-out through `PopupMotion::dismiss`, the pinned panel through a
`FadeVisibility` (opening it again mid-fade turns back from the current opacity).

**Painted things.** Something its owner paints, with no component to fade, uses `synth::ui::FadeAmount`
(`Source/UI/Layout/FadeAmount.h`): the same numbers (160 ms in, 110 ms out, linear, 80 ms under Reduce Motion, none under
Off), a reversal from the current amount, no animation off screen, and a `repaintArea` so a frame repaints only the
painted thing. The empty-canvas first-run hint ("Drag modules here to build your patch") fades out when the first module
lands and back in when the canvas is emptied (`GraphEditor::updateComponents` steers it; a new editor starts with it
shown), repainting only a strip across the middle of the canvas. A knob's modulation ring fades the same way: [modulation rings](mod-ring-fade.md). So do a painted keyboard's lit keys: [note glow](note-glow.md). A change of Depth level fades the whole window out from a picture of it: [depth fade](depth-fade.md).

### Fold chevrons

A fold arrow turns instead of flipping. `synth::ui::ChevronTurn` (`Source/UI/Layout/ChevronTurn.h`) holds the arrow's
openness (0 folded, 1 open, the number `paintDisclosureChevron` takes), tweens it over 160 ms `easeOutCubic` and
retargets from the current openness. The Preferences and Keyboard Shortcuts section headers use it. Under Reduce Motion,
with Animations Off, or off screen the arrow lands at once (a restored fold starts where it belongs); frames run only while it turns.

The Library's Places "Get more" heading uses the same clock for its packs: the rows above and including the heading
paint unchanged (no picture, no alpha), and only the rows below it slide, offset by `(1 - openness)` of the pack block's
height and clipped to the area under the heading, so opening brings the packs out from under it and closing takes them
back, with the rows after the block following the same offset (`SoundBrowserComponent::paintFoldedRows`). Under Reduce
Motion nothing moves: only the packs fade (80 ms, the rows above stay solid). With Animations Off, or off screen, the list
changes at once, and a restored choice never animates. A folder change or a search keeps the whole-list slide or
cross-fade.

### Bottom dock tabs

A tab leaves the strip when its panel opens in its own window or goes to the main area, and comes back when it docks again.
The leaving tab shrinks about its slot's centre (180 ms), then the others close the gap (200 ms); an arriving tab opens the
gap, then grows (180 ms): the shared `ExitEnterTimeline` slots (`BottomDockTabMotion`), frames from `ReorderFramePump`, no
Timer, nothing repaints once settled. Reduce Motion fades the tab instead; Animations Off or an off-screen strip lands at once;
a change mid-motion retargets from the current slots, and a leaving tab takes no click. Only a change of the tab
*set* starts this motion: a drag-reorder's drop (same tabs, new order) does not, so the tabs glide from where the
mouse let go to their slots and never flash back to the old order first.

## Tooltips

One shared window, `synth::ui::AppTooltipWindow` (`Source/UI/Layout/AppTooltipWindow.{h,cpp}`), serves every app
window: `MainComponent`, each `DetachedPanelWindow` and each popover `launchPopover` opens (`PopoverBox` in `PopupHost.cpp`: a call-out is its own native window too, so it hosts a tip of its own, id `popoverTooltip`, a child above the content and deleted before the box, reading the same preference through `dialog_tooltip::appProperties`; guard `PopupHostBehaviourTests.cpp`: every registered content's tip-carrying children are served by it, and the greyed Play the scale row shows its reason under a real hover) and each dialog `PopupMotion::launchDialog` opens (`DialogTooltip.{h,cpp}`: a dialog is its own native window, so the main window's tip would draw under it; the dialog owns its tip and deletes it first; `dialog_tooltip::setAppProperties`, set once by `MainComponent`, gives the info-tips preference; guard `DialogTooltipTests.cpp` over the theme sweep's dialogs). It is a `juce::TooltipWindow` that fades
a tip in over 160 ms and out over 110 ms, linear in time, the numbers and curve from `popup_motion`, with no
slide. juce hides a tip synchronously, so the fade-out runs on a click-through ghost sibling that paints the same text; whether
to animate is asked of the window the tip lives in, because the tip itself is already hidden by then.
Under Reduce Motion (`prefersReducedMotion()`) a tip uses the popups' plain 80 ms fade in and out (no slide was ever
there), and a window that is not on screen never animates. Never create a bare `juce::TooltipWindow`. A row of marks that is one Tab stop shows the ringed mark's tip with `synth::ui::KeyboardTip`: the window draws it apart from juce's own tip (which juce hides once the mouse is over no component), with the same look and fades; a resting mouse brings no hover tip until it moves. A tip also goes when the pointer moves straight to another window of the app, which juce's own timer does not look at (`mouseMove`).

**Keeping a tip off a thin row.** A component that is a row of named neighbours sets the bool property
`tooltip_anchor::kKeepClearProperty` on itself (`Source/UI/Layout/TooltipAnchor.h`; no base class, so its header stays free of the include); when it is the component under the
pointer, the window places the tip just below the whole row at the pointer's x (held inside the window), above it when it would leave
the bottom, and every other component keeps juce's placement (`placeBesideAnchor`, `tooltip_anchor::placeAvoiding`).
The fade is unchanged. Today only the Sections strip opts in (its whole row, so tips land over the clip lane). Tests:
`AppTooltipWindowTests.cpp`, `TimelineSectionStripDropHintTests.cpp`.

**Info and helper tips.** Preferences > Panels & Windows > "Show info tooltips" (user setting `showInfoTooltips`,
default on) hides the *info* tooltips, the ones that explain a control. A *helper* tip tells you something the screen
does not show anywhere else and keeps showing: mark its component with `synth::ui::markHelperTooltip(component)`
(`Source/UI/Layout/HelperTooltip.h`). Today those are the mixer sources badge ("Plays into this channel: ...") and the
preference's own toggle, so it can always say how to bring tips back. The window reads the setting each time it is
asked for a tip (`AppTooltipWindow::getTipFor`), so a toggle applies at once in every window with no push. The mod-dot
readout is painted on the canvas, not a hover tooltip; while it shows it blocks hover tips (`blockHoverTips`), as juce shows a
changed tip at once within 500 ms of the last. The mod hover chip under a hovered knob uses the same box (`synth::theme::paintTooltipBox`) and a `ShownFade` of its own, 220 ms in and 160 ms out (`ModChipFade`): it has no hover delay, so it eases in more gently than a tooltip's 160/110 ms. Tests: `AppTooltipWindowTests.cpp`, `ModDot/ModDotSingleReadoutTests.cpp`, `ModDot/ModChipClickHideTests.cpp`. The morph map's value readout (a press or key step on a dot, the cursor or a slider) is the same box and fade in a `PointerChip` placed beside the map (`MorphMapDragReadout.cpp`, never over it); its box and 160/110 ms numbers are `DragReadout.h` (`UI/Layout/PointerChip/`). The Draw pen's count ("5 cycles", "8 cycles · 1 bar") is that readout beside the mouse pointer on both surfaces (the shape windows' pen and the lane's Draw box): a `PointerChip`, a click-through child of the top-level component, so Option can carry it past the editor. `placePointerChip` puts it down-right of the pointer, else flipped or aside, off the previewed wave and the cursor; a change of side glides on the shared tween (at once under Reduce Motion or Animations Off); it takes its position from the mouse event and holds hover tips off for the whole drag. Only counts follow the pointer: refusals, the grid message and status notes stay on the surface. Tests: `DrawPointerChipTests.cpp`. A hover label painted straight onto a card (no window) must name its fade owner in `hoverLabelPainters()` (`Tests/UI/Layout/PopoverRegistry.h`); `PopupOwnPathTests` fails any file that draws the tooltip box without being listed.

A window can opt into a different look by passing a `popup_motion::Style` to `PopupMotion::attach`:
the slide distances, `overshoot` (the arrival eases with `easeOutBackSoft`, peaking 3% past rest
before settling), an `anchor` the window grows out of instead of the pointer, its own durations (`inMs`/`outMs`) and
a fade-in that ends early (`alphaInFraction`), and a **scale**: a native window cannot be scaled, so the style names a
child `body` component that holds everything the window draws, and `PopupMotion` scales that child about `bodyPivot`
(`inStartScale` to 1 on the way in, 1 to `outEndScale` on the way out) in the same tween that drives the window's
opacity. It is buffered to an image while scaled (the panel's shadow is a blur). Reduce Motion never scales. The
defaults scale nothing. Three windows use it: the mod dot's panel (`ModDotPanelFrame::motionStyle`: scale 0.4 to 1 over
200 ms with the fade done at 120 ms, out to 0.04, so it ends on the dot, over 140 ms, no window slide), every searchable picker (below) with the very same numbers (`popup_motion::growStyle()`, shared so the two never drift) and the Filter shape editor window, which grows out of its card's centre (`openShapeEditorWindow`: 0.82 to 1 over 220 ms, back to 0.9 over 150 ms). Leaving never overshoots.

## Popup reveal

Popovers no longer have a reveal of their own: they use the popup motion in [Popup windows](#popup-windows) through `launchPopover`.

### Reduced motion

Under macOS Reduce Motion a popover fades in and out over 80 ms with no rise; under Animations: Off it appears and leaves at once (see [Popup windows](#popup-windows)).

### Continuous loops

A decorative loop that never ends (the cable flow dots, the MIDI Learn breathing outline, the AI waiting dot) scales
its speed by `synth::ui::loopRate()`: Full runs it as designed, Reduced at 0.3x (`kReducedLoopRate`), Off holds it
still (the dots stay where they are, the outline is steady at full strength, the waiting dot is steady). The AI
build-step icons and the toolbar AI glyph already stop under Reduce Motion. Live data (meters, scopes, the playhead) is
never slowed. A new loop steps a phase by `loopRate()` or divides its period by it. The guard
`MotionLoopUsers.EveryTimeDrivenLoopFollowsTheAnimationsSetting` fails for a Source/UI file that drives a loop from the
clock or a stepped phase without asking the preference. The AI pane's glow loops (`GlowPulse`, `ThinkingDots`, `SpinnerDot`) hold still and lit under Reduce Motion, and the glow is 0 then and at Flat Depth (`StudioGlowMotion.*`).

## What moves, and how

| Feature | Animation | Owner |
|---|---|---|
| **Module drop landing** | Eased tween from drop position to the snapped, anti-overlapped final position (`easeOutBack`); `computeDropFinalPosition` is a pure helper | `GraphEditor` |
| **Canvas frame resize** | The patch frame grows/shrinks right and down to keep 400 px past the outermost card (220 ms, `easeOutCubic`, time-bounded, retargets from the current rect); project open snaps. See [Canvas frame](layout.md#canvas-frame) | `GraphEditor` via `CanvasFrame` |
| **Mod-matrix show/hide** | Open-fraction tween, `easeInOutCubic` | `GraphEditor` |
| **Mod-matrix rows** (and the Knowledge card's note rows, [knowledge](../ai/knowledge.md)) | A routing row that is added (Add Modulation, redo) grows in step with the space it takes, one movement, and the undo of the add shrinks them back together; one the user deletes shrinks away, then the rows below close the gap, and its undo makes room, grows it back and fades an outline. The shared `ExitEnterListMotion` over the row list, a Reduce Motion fade, instant under Animations: Off or scrolled; rows that both come and go in one refresh land at once. Guard: `ModMatrixRowMotion.*` (`ModMatrixSourcesTests.cpp`), `mod-matrix-edits-no-pop.yaml` | `ModMatrixComponent` (`ModMatrixRowMotion.cpp`) |
| **Library sidebar show/hide** | `PanelSlide` fraction tween (190 ms, `easeInOutCubic`), shared driver; the Sounds divider's double-click reset glides on its own driver (190 ms, `easeOutCubic`, jumps under Reduce Motion) | `MainComponent`, `LibrarySidebarViews` |
| **Library section collapse/expand** | Band-height fold (150 ms), `easeInOutCubic` | `ModuleLibraryComponent` |
| **AI panel show/hide** | `PanelSlide` fraction tween (190 ms, `easeInOutCubic`), shared driver | `MainComponent` |
| **Timeline panel show/hide** | `PanelSlide` fraction tween (190 ms, `easeInOutCubic`), shared driver — same slide, bottom axis | `MainComponent` |
| **Mixer Own-panel show/hide** | `PanelSlide` fraction tween (190 ms, `easeInOutCubic`) on the controller's OWN driver — not the shared one | `MixerPlacementController` |
| **Macro port names zoom fade** | Alpha is a pure function of zoom (`easeInOutCubic` over 0.5 to 0.7), no driver or timer, so not a time-bounded-rule exception; the strip fill recedes; on an open macro the same factor also slides each port's interior jack onto its boundary jack and narrows the painted strip to a rail (layout widths fixed) | `GraphEditor` / `MacroCardComponent` |
| **Empty-canvas first-run hint** | Drawn text that fades out (110 ms) when the first module lands and in (160 ms) when the canvas is emptied; plain 80 ms under Reduce Motion; at once off screen or under Animations Off; repaints only a strip across the middle while it fades; see [Fading things in and out](#fading-things-in-and-out) | `GraphEditor` via `FadeAmount` |
| **Automation lane reorder** | Dragging a lane header within its track: the lane's block (row plus modulator rows) lifts under the pointer, the other lanes glide aside (160 ms, `easeOutCubic`), settle on drop (140 ms), Esc returns it; Alt+Up/Down glides the moved block into its slot; headers only (the curve editors follow on commit); at once when not on screen; see [Reorder drag](#reorder-drag). A lane block or modulator row arriving in an open track grows in and one leaving shrinks away (160 ms `easeOutCubic`), the tracks below gliding; see [lane motion](../timeline/lane-motion.md) | `TimelineAutomationLanes` via `ReorderDragSession` |
| **Hand on a lane** | Turning a knob whose Read lane plays: the hand icon, the dashed line and the value colour fade in (160 ms), then go down with the sound's own 0.3 s glide back; a stop fades them out (110 ms). [A hand on a lane](../timeline/hand-on-a-lane.md) | `LaneHandMark`, `LaneValueReadout` |
| **Track delete and undo (timeline row, mixer column)** | A deleted track's row (header and lane line) shrinks toward its centre (180 ms) and the rows below close the gap (200 ms); a mixer column that leaves does the same sideways. Cmd+Z makes room (200 ms), grows it back (180 ms) and fades a 1 px accent outline (400 ms); phases never overlap, except for an added or pasted track, insert or send (and its undo and redo), whose row and space move as one over 200 ms; a plain fade under Reduce Motion; instant when off screen or Animations Off; see [delete and undo animation](#delete-and-undo-animation) | `ExitEnterListMotion` via `TimelinePanelComponent`, `MixerPanelComponent`, `MixerRowsMotion` (insert and send rows) |
| **Modulator row height and rate** | Left/Right on a modulator row (or its height keys, and the undo of each) eases its height, 160 ms `easeOutCubic`, its second line fading with the height; Sync cross-fades the note menu and the Hz bar in their slot (160 ms `easeOutCubic`); at once under Reduce Motion, Animations Off or when the timeline is not showing. Alt+Up/Down on a modulator row slides it and the row it swaps with (and their bands) into their new slots, 160 ms `easeOutCubic`, at once under the same conditions. Dragging a row (`TimelineAutomationLanesModulatorDrag.cpp`, `ReorderDragSession`): the row lifts and is always at the pointer minus where it was grabbed, from the first pixel, over its own lane (header strip included) or any other, never clamped to a slot or snapping back; which lane is under the pointer is read from the layout without the drag's gaps, so a gap opening or closing never changes the hit (its band follows), the lane's other rows glide aside (160 ms, `easeOutCubic`) and settle on drop (140 ms), a drop line fades in (160 ms) and glides between slots (100 ms), Esc returns everything; over a lane that cannot take it the row dims and no line shows; over another lane that can take it (of any track) that lane opens a gap of the row's height at the drop's slot while the row's own gap closes, the lanes, bodies and tracks below sliding (160 ms `easeOutCubic` on the lane-block driver, retargeted mid-way), Esc or a refused lane closes every gap and the row glides back, and the drop lands the row in the gap it opened (no fade); a keyboard move into another lane glides the same way (`TimelineAutomationLanesDragGap.cpp`); at once when not on screen or under Reduce Motion; a Change source (pick or New LFO / New envelope), a Change parameter and the undo of either keep the row, its slot and its height; only a changed source swaps its name, shape picture and LFO controls in place (a Change parameter leaves the rows still) (`SwapMotion`, [Controls swapping in place](#controls-swapping-in-place); [row identity](../timeline/modulator-row-identity.md)); the border on a lane header's or a modulator row's name button fades in and out with the hover (`FadeAmount`, `LaneNameButton`); a lane header's "+" row wipes open left to right (180 ms, `easeOutCubic`; shut `easeInCubic`) and Edit controls slides its tray down (280 ms, `easeInOutCubic`, the rows below moving with it) while the header outline fades with the tray, chips slide to their new slots (160 ms) and a chip that changes side grows in (220 ms, `easeOutBackGrow` on the header), all at once under Reduce Motion, Animations Off or when not showing; see [Reorder drag](#reorder-drag); a row's or lane header's name changing (rename, a second module of a kind, retarget) fades the old words out over 60 ms then the new in over 100 ms (`NameFade`) | `TimelineAutomationLanes` (`TimelineAutomationLanesHeight.cpp`, `TimelineAutomationLanesModulatorOrder.cpp`, `ModulatorRateLine`), `LaneNameButton`, `LaneControlStrip`, `LaneControlMoreRow` |
| **Dock tab, mixer column and timeline track reorder** | A dock tab entering or leaving the strip shrinks and grows, see [Bottom dock tabs](#bottom-dock-tabs). Undo/redo of a timeline track or mixer strip reorder glides them too (140 ms; see [Undo and redo glide](#undo-and-redo-glide)); lifted item follows the pointer; neighbours glide aside (160 ms, `easeOutCubic`); settle on drop (140 ms); Esc returns it (140 ms, `easeInCubic`) — frames only while a tween runs; see [Reorder drag](#reorder-drag) | `BottomDockComponent`, `MixerPanelComponent`, `TimelinePanelComponent` via `ReorderDragAnimator` |
| **Main view swap** | The view leaving the main area shrinks down into the bottom panel's body while the one coming in grows up from the panel body into the main area (240 ms, `easeOutCubic`): both are pictures on two opaque layers, one over the main area and one over the panel body, drawn over real components that are already laid out (the canvas is already fitted to its new place) and revealed on the last frame; pictures keep their aspect (scaled to fit the moving box, centred), the old panel body's picture fades out over the arriving one at the start and the finished panel body's picture fades in over the leaving one at the end, so the first and last frames are the real layout; the library, AI panel and top bar stay put, the canvas toolbar moves with the canvas picture, the panel's resize strip takes no drag meanwhile. Reduce Motion, or with the panel closed or sliding (Opt+Cmd+1 with the panel hidden: nothing to move through): only the main area, the leaving picture fading out over the real new view (80 ms under Reduce Motion, 240 ms `easeOutCubic` with the panel closed). At once when off screen (a restart restoring the saved layout) or under Animations Off; a second swap, or any layout pass, mid-move ends the first on its final frame first; frames only while it runs; the layers take no clicks and are not accessibility nodes | `MainViewSwapMotion` via `MainComponent` (`MainComponentMainViewMotion.cpp`) |
| **Side pane open/close** | The pane's width tweens 160 ms `easeOutCubic` in, 110 ms `easeInCubic` out from the current width; content keeps its full width and is revealed; lands at once when not on screen; see [side pane](side-pane.md) | `SidePane` |
| **Zones list row drag** | The Mixer side pane's channel rows and group headings make room for a dragged row (160 ms, `easeOutCubic`) on the shared vertical `ReorderDragAnimator`; the drop only assigns a group | `MixerZonesPane` via `ReorderDragAnimator` |
| **Library rows** | Hover highlight; grab / dragging-hand cursor on draggable rows; per-module descriptions via `descriptionFor(name)` surfaced as `setTooltip()`; search-query highlight on matching labels (shared `drawSearchHighlightedText`, static fill, no animation) | `ModuleLibraryComponent` |
| **Preset-load feedback** | Status bar text updated during load; no spinner. A project opened on screen that is still waiting after 400 ms shows the stage line over the canvas instead (see the project load reveal row) | `MainComponent` into `StatusBarComponent` |
| **Project load reveal** | Opening a project on screen: cards pop in along the signal flow (160 ms `growScale`, levels 40 ms apart, last level within 120 ms), cables draw out from their source once both ends are in (120 ms `easeOutCubic`), an open macro's border fades in with its cards, the output last; a fast load lands within 400 ms and never waits (a slow synchronous open over 200 ms stretches the wave up to 900 ms); a slow load outlines the cards still waiting and pops each as its assets land, with the stage line after 400 ms; Reduce Motion fades the canvas in (80 ms); off screen lands at once; see [Project load reveal](#project-load-reveal) | `LoadRevealAnimator` via `ProjectLoadPipeline` |
| **AI request Cancel and spinner** | Cancel button and the pulsing "thinking" spinner fade in with a request and out when it ends (160 ms in, 110 ms out; the spinner pulses until it has gone); the pulse is time-bounded, stops on completion or cancel and is confined to its region; see [Fading things in and out](#fading-things-in-and-out) | `AIChatComponent` via `FadeVisibility` |
| **Welcome screen, AI chat banners, notices and follow-up row (120 ms out), plan card rows, usage widget** (a retried notice cross-fades into the reply, `ChatCrossFade`) | Fade in and out with `FadeVisibility`; a banner's strip height and the plan card's comment row and details panel grow and shrink with the fade so the content around them slides; see [Fading things in and out](#fading-things-in-and-out) | `MainComponent`, `AIChatComponent`, `AccountRow` |
| **Card parts: scope, response, LFO wave section, envelope view, More row, conditional section** | Fade in 160 ms / out 110 ms (plain 80 ms under Reduce Motion) with `FadeVisibility` while the card's height follows the fade; neighbours make room once per direction; a row a cable drag opened folds 120 ms after the cable leaves the card; a cable end landing on a More-row control glides between the knob and the More button over the same fade (paint only, `CableEndGlide`, [cables](cables.md#the-end-glides-when-the-more-row-toggles)); lands at once off screen or under Animations Off; a swap of controls keeps its own motion; see [Fading things in and out](#fading-things-in-and-out) | `CardBlockFade` via `ModuleComponent`, `CardBody` |
| **Pick on canvas overlay** | Fades in 160 ms / out 110 ms as one component, takes no click once ended, outlines stay until it has faded out | `PickTargetOverlay` via `FadeVisibility` |
| **Status bar message** | A transient or sticky message cross-fades with the normal status text (160 ms in, 110 ms out, plain 80 ms under Reduce Motion); a message replacing a showing one cross-fades old to new (100 ms); its words stay painted while it fades out; lands at once off screen or under Animations Off | `StatusBarComponent` |
| **Drum Kit pads** | A struck pad lights in its dot colour and fades in 200 ms ([hit light](../modules/drum-kit.md#hit-light); Reduce Motion a short 80 ms fade, Animations Off a flat 150 ms); the picked pad's accent ring slides to a new pick over 120 ms (`easeOutCubic`); the pad controls never fade on a pick: the text changes at once and each knob's drawn value glides to the new pad's (160 ms `easeOutCubic`, a second pick or an undo continues from the value drawn, and a press, wheel turn or value key on a knob first lands it on the real value; the columns slide when the pad's kind moves them, Start / Sound's pitch fade in place, the pad's mod ring cross-fades). A sound dropped on a pad turns its target outline into the ring in place (no slide). Under Reduce Motion the ring moves at once and the knobs fade in place over 80 ms; off screen or under Animations Off everything lands at once and there is no flash. A pad's kind mark and the Sound row's text fade in, out or cross-fade (the wave mark also grows from its centre and shrinks into it, plain fade under Reduce Motion) when the pad's sound changes (160 / 110 ms, 80 ms under Reduce Motion, at once under Off; [pad marks](../modules/drum-kit.md#pad-marks-and-sound-text)). The card height never changes on a pick; see [the card](../modules/drum-kit.md#the-card) | `DrumPadGrid`, `DrumPadControls` |
| **Shaped output rings** | The thin ring round an output jack fades in when a cable from it gets a bent curve (or a Macros knob does) and out when the last one is straightened or the preference is switched off: 160 ms in, 110 ms out, 80 ms under Reduce Motion, at once under Animations Off or off screen ([shaped outputs](cables.md#shaped-outputs)). Each frame repaints only the jack's neighbourhood in the card's live layer. The keyboard focus ring round a jack is not eased (it shows where the keys are the moment they land) | `ShapedOutputRing` (`FadeAmount`) |
| **Timeline playhead** | Vertical position line at display rate (one `juce::VBlankAttachment` frame per refresh), from a position extrapolated between audio blocks (`PlayheadExtrapolator`); **playing only** (or while a Play clip loop runs, whose line cross-fades with the song's as it starts and stops (`ClipLoopPreview`), or for a locate glide of at most 160 ms), repainting only the old and new line strips | `TimelinePlayheadOverlay` |
| **Cursor glide** | While Cmd+Left / Cmd+Right is held, a VBlank frame per refresh moves the transport cursor (ease-in speed, capped); on release a 140 ms `easeOutCubic` settle lands it on the grid. Both are `ReorderFramePump` runs, so frames stop with the key; see [`docs/timeline/transport.md`](../timeline/transport.md#gliding-the-cursor) | `TimelineCursorGlide` via `TimelinePanelComponent`; the morph map's arrow hold is the same pump and curve (`MorphMapGlide` via `MorphMap`) |
| **Zoom settle debounce** | `zoomSettleAnim`: a DEBOUNCE `AnimationDriver` (140 ms, `kZoomSettleMs`) with a no-op `onUpdate` — zero repaints while running, all the work in `onComplete`, which thaws the frozen card rasters | `GraphEditor` |
| **Macro fold** | Collapse: each module flies from its card into its preview box on the closed card (`easeInCubic`, 200 ms, 35 ms apart, all landed by 320 ms) while the dashed border shrinks around them. Expand: the reverse with the 8% bounce, the border growing ahead, each cable drawing out of its port (160 ms) once its module lands. Plain 80 ms fade under Reduce Motion; at once when Off or not on screen; undo and redo fold too; see [Macro fold](#macro-fold) | `MacroFoldAnimator` via `CardGlideAnimator` |
| **Macro card port row** | A port row that comes onto a folded macro's card (a cable dropped on it, the '+' button, redo) grows in: the dot from nothing, the dot and name fading in (170 ms `easeOutCubic`). A row that goes from the bottom of its side (undo of that drop, the '-' button, Delete port) stays drawn as a ghost that shrinks and fades out (170 ms `easeInCubic`) while its cable retracts; a row with rows below it pops. Plain 80 ms fade under Reduce Motion; at once when Off or not on screen; a fold, an expand or a second edit lands the ghosts; see [a cable dropped on a folded card](../macros/ports.md#a-cable-dropped-on-a-folded-card). A port whose shape changes (stereo split or join) glides instead: [ports](../macros/ports.md#switching-a-stereo-port-between-one-jack-and-two) | `MacroCardComponent::refreshPortRows`, `growInPort` (`ShownFade`) |
| **Card make-room / return / auto-arrange glide** | Cards moved by a make-room push, a macro slid in from the canvas edge, a neighbour return or Auto Arrange slide from the old to the new spot (160 ms, `easeOutCubic`): geometry is final at once, the real card is hidden (alpha 0) and a snapshot glides on a canvas overlay (a card whose whole path is off the visible canvas gets no snapshot and is not hidden, see [rendering](rendering.md#per-frame-work-does-not-grow-with-the-patch)); cables touching it follow; hulls and port strips glide separately (see the macro border glide row); undo/redo glide the cards back and forth, including a module taken out of or put into a macro (see [Undo and redo glide](#undo-and-redo-glide)); a project load never glides, it comes to life instead (see the project load reveal row); a retarget starts from the drawn position; frames only while it runs; see [Making room](layout.md#making-room-when-something-grows) | `CardGlideAnimator` via `GraphEditor` |
| **Card width** | A card that gains or loses a knob column (a control its conditions add or take, such as Morph 6 on the Filter) glides its width on the neighbours' curve and time (160 ms `easeOutCubic`), so their edges never cross: the body is laid out at the final width at once and the drawn edge uncovers or closes over it, while what stands on the right end (the Out lane, the mode row's pills) rides that edge at a constant distance (`CardBody::rideRightEdge`); neighbours make room when a growth starts, and get it back when a shrink has landed; at once when not on screen or under Animations Off | `CardHeightGlide::beginSize` via `ModuleComponent::updateLayoutGliding` |
| **Macros count** | The Macros card's Controllers count (arrows, typing, undo, redo) changes its height by gliding: the layout is final at once, the drawn height eases from the old to the new one (160 ms `easeOutCubic`, 80 ms linear under Reduce Motion, at once when Off or not on screen); a growing card pushes its neighbours once for the final footprint when the glide starts, a shrinking one gives the room back when it has landed; the jacks that stay never move, so their cables never trail; the output jacks ride the same change: a jack the count adds fades in with its name as its controller grows in (alpha only, the layout is final at once), one it takes away stays drawn as a ghost and fades out over the same 160 ms (80 ms linear under Reduce Motion, at once when Off or not on screen), and the cable on it retracts (the cable-retract row below; undo and redo take the same paths), like a plugin's aux jacks; a count that changes mid-fade continues from the alphas on screen; the knobs that go shrink away and the ones that come grow in, riding the card's glide: they start on its first frame and land on its last, on its 160 ms `easeOutCubic` (the controls-swapping motion, `SwapMotion::rideContainer`), so the card, its knobs and their jacks finish together on arrows, undo and redo; a retarget mid-glide continues from the drawn height; undo and redo glide through the canvas card glide, one step | `CardHeightGlide` via `ModuleComponent::updateLayoutGliding`; jacks: `MacroJackFade` |
| **Bipolar mark** | A Uni / Bi flip (the right-click Bipolar item, Edit Layout, undo, redo) fades the mark on the control and the `±` on its jack together: 150 ms `easeOutCubic`, the knob arc's origin moving to 12 o'clock as the tick fades, 80 ms linear under Reduce Motion, at once when Off or not on screen ([polarity-mark](polarity-mark.md)) | `PolarityMarks` |
| **Dual I/O split and merge** | Turning a card's Dual I/O on (the button, undo or redo) splits its one Audio jack into Left and Right: each raw channel's jack eases from where it was drawn to where the new layout puts it (160 ms `easeOutCubic`), the cables on it follow every frame, and the new jack's label fades in. Turning it off merges them back the same way, the jack that goes sliding into the one that takes it over and fading. The controls below the jacks, which the layout moves a row, slide with them (a transform, like the card body's swap motion), and a Right cable that is a second leg on both ends (a collapsed source into a collapsed strip, not drawn at rest) is drawn while the glide carries it, so it slides out of the Audio cable on a split and into it on a merge. The layout (`getPortCenter`, hit tests) is final at once; only the drawing trails it, and the card's height glides with it (`updateLayoutGliding`). A second step mid-glide starts from where the jacks are drawn; the undo path's cable retract and grow skip the cables the glide carries. Reduce Motion, Animations Off and a card not on screen land at once. A Parametric EQ's key jacks ride the same glide: a jack that comes when a key is plugged fades in with its name in its place, one that goes fades out there, and the ones below it, the band strip, the lanes and the card's height move with them, on undo and redo too. Hosted plug-in cards with several output buses are not covered (their strip owns that motion) | `DualIOJackGlide`, owned by `ModuleComponent` |
| **Parametric EQ chip rows** | When the band chips gain or lose a row (the 9th or so band wraps, or deleting bands folds it back), the Main and Out lanes under the strip do not jump a row: their layout is final at once and their drawing trails it, easing from where they were drawn (160 ms `easeOutCubic`, the card's own height glide beside it so the bottom edge keeps pace; Reduce Motion 80 ms; at once off screen or under Animations Off). A second change mid-slide starts from the drawn place. The chips themselves glide as before | `ModuleComponent::EqBandRow` (`startLaneSlide`), `CardHeightGlide` |
| **Macro-crossing cable slide + module flash (FRO41)** | Also on a cable drop that mints a macro port: the new cables' port ends emerge from the release point (no flash). When a drag crosses an expanded macro's hull (applied live, mid-drag, or on the drop): a cable re-routed through an auto-created/removed port slides to its new anchor (220 ms, `easeOutCubic`; endpoints are offset from their live anchors, so a slide started mid-drag stays attached to the moving card), and the dragged module gets a fading ring — pure tween state in `MacroCrossingAnimator` (`Source/UI/Graph/MacroCrossingAnimator/`), driven by `macroCrossingDriverAnim_`; see [`docs/macros/menu-and-membership.md#cable-crawl-and-module-flash-fro41`](../macros/menu-and-membership.md#cable-crawl-and-module-flash-fro41) | `GraphEditor` |
| **Macro border glide** | A macro's border glides to its new bounds instead of snapping (220 ms, `easeOutCubic`) on a live membership change, a drag candidate change, and when a drag ends and the held border is released, and on undo and redo of a membership change. The dashed outline, port strips, chip and buttons and docked port widgets glide together (the driver re-docks the widgets each frame); each edge is offset from the live border, so a border that keeps moving still lands on it. Pure state in `MacroHullGlide` (`Source/UI/Graph/MacroHullGlide/`), applied in `GraphEditor::paintedMacroHullBounds`; see [`docs/macros/menu-and-membership.md#macro-borders-glide`](../macros/menu-and-membership.md#macro-borders-glide) | `GraphEditor` |
| **Cable retract** | A removed cable retracts into its source jack and fades (320 ms, `easeInOutCubic` pull, fully opaque until 87% of it, then a fade) instead of vanishing: a cable cut, a jack disconnect, a removed modulator, and undo/redo taking a cable away. The ghost paints after the live cables; New does not animate, and a project load draws its cables out instead (see the project load reveal row). Pure state in `CableRetractAnimator` (`Source/UI/Graph/CableRetractAnimator/`), armed by `GraphEditor::retractCablesGoneSince`; a card the same step brings in grows first and its cables wait for it, a card it takes away waits for its cables ([cables after their card](undo-glide.md#cables-after-their-card)); see [cables](cables.md#retracting-removed-cables) | `GraphEditor` |
| **Colour picker** | Fades in and out like every popover: 160 ms in with an 8 px rise out of the side facing the dot, swatch or chip that opened it, 110 ms out; plain 80 ms fade under macOS Reduce Motion; at once under Animations Off; see [Popup windows](#popup-windows) | `launchPopover` via `ColourPickerPopup` |
| **Shortcut hint bubbles** | One tween value `t` scales (0.6 -> 1), moves (from the labelled button's centre, or 12 px below a hidden-panel pill) and fades every Cmd-hold key-cap bubble: 160 ms `easeOutCubic` in, 110 ms `easeInCubic` back out from the current `t`; pure geometry in `hint::animatedBubbleBounds`; one `AnimationDriver`, no timer besides the 500 ms show delay; see [`docs/control/shortcuts.md`](../control/shortcuts.md#shortcut-hints) | `ShortcutHintOverlay` |
| **Toolbar buttons** | Three tweens per button, each retargeting from its current value on one `AnimationDriver` apiece: hover 110 ms `easeOutCubic` in / 90 ms `easeInCubic` out (chip 16 -> 26 percent, ground, caption colour), press 80 ms (the chip and glyph squash to 0.92 x 0.86 about the chip's centre), lit 160 ms in / 110 ms out (the chip fills with the group colour while the glyph cross-fades to its ink art). On hover the glyph lifts 1 px and its moving part (the SVG's `mv` / `mv2` group, drawn as a separate `Drawable`) does one small thing: the cog and Light mode turn 30 degrees, Undo -22 and Redo +22 (the arrow swings about its elbow with an ease-out-back overshoot of about 10 percent while the hover arrives, a plain return on leaving), Save's shutter slides 1.5 down, Load's arrow drops 2, New's plus grows 1.2x, the feedback lines slide 1 right, Auto Arrange's right tiles part 1.5 up and down, the minimap view moves (2, 1), the matrix grows 1.12x, the panel rises 1.5, the library's leaning book tips 10 degrees further (distances in icon units). The AI button is the one looping glyph: a pulse runs along its cable and a spark blooms at the plug over one 2.8 s cycle (a linear `AnimationDriver` that restarts itself, the pulse placed with `Path::getPointAlongPath`), while the assistant is working (`setBusy`, from `AIChatComponent::onWaitingChanged`) or the button is hovered; its keyframes cross-fade with the rest glyph 140 ms in / 220 ms out and the cycle stops once they are gone, so an idle button schedules no frames. Under Reduce Motion (read when a hover starts, and when the button turns busy) nothing moves and only the colours change; lands at once when not on screen; nothing runs at rest; see [toolbar buttons](chrome.md#toolbar-buttons) | `ToolbarButton`, painted by `AppLookAndFeel::drawToolbarButton` |
| **Velocity strip readout** | The value beside a hovered or dragged stick fades 160 ms `easeOutCubic` in / 110 ms `easeInCubic` out from the current opacity and slides ~4 px from the stick head to its spot (`velocitylane::readoutSlidePx`); stick-to-stick moves and edits keep the current opacity; lands at once when not on screen; one `AnimationDriver` | `PianoRollVelocityLane` |
| **Mod-dot readout** | The chip stack under a knob whose landing dot is dragged (or stepped by key), with the dragged source's row showing the live amount ("LFO 1 · +42%"), fades 160 ms `easeOutCubic` in / 110 ms `easeInCubic` out from the current opacity; a plain 80 ms linear fade under Reduce Motion; lands at once when not on screen; the card repaints as it fades (nothing is painted on the canvas); while the pointer rests on the knob the stack stays fully opaque; one `AnimationDriver`; see [mod dot](../modules/modulation.md#the-mod-dot-drag-an-amount-from-the-landing-dot) | `ModDotTooltip` via `ModDotController`, painted by `ModuleComponent` |
| **Mod-dot panel** | The dot's panel grows out of its dot as a popup window (`PopupMotion`) with a `popup_motion::Style` of its own: the whole panel (outline, arrow, shadow and content, one child "body" of the transparent window) scales from 40% to 100% about the dot's centre (not the pointer) with a 3% overshoot (`easeOutBackSoft`) over 200 ms while it fades in over the first 120 ms, and shrinks into the dot (down to 4% about the dot's centre) while it fades over 140 ms (`easeInCubic`) on Esc, click-away or a pick; Reduce Motion is the plain 80 ms fade with no scale; Animations: Off is instant; a second click on the dot while it fades out cuts the fade short and the new panel takes its place (`ModDotPanelFrame::finishClosingNow`). "Add source" unfolds the source list under the rows in the same panel: the panel's height grows 160 ms `easeOutCubic` and folds back 110 ms `easeInCubic` (one driver), and near the bottom of the screen the panel slides up with it, frame by frame, while its arrow stays level with the dot. A group's fold turns its arrow 90 degrees and opens or closes its rows over 160 ms `easeOutCubic`, the rows below sliding (never jumping), one driver for every group at once; a new source row grows in from zero height (160 ms `easeOutCubic`); a removed one shrinks toward its centre (180 ms) and then the rows below close the gap (200 ms), and Cmd+Z opens the gap, grows the row back and fades a 1 px accent outline around it (400 ms), the shared exit and gap timeline of [delete and undo](#delete-and-undo-animation) (a plain fade under Reduce Motion); row and button hover is a 100 ms fade. The Pick on canvas layer outlines the hovered card with an outline that fades in and out (160 ms in, 110 ms out from the current opacity; plain 80 ms under Reduce Motion). Everything lands at once when not on screen or under Reduce Motion; frames only while a tween runs; see [mod dot menu](../modules/modulation.md#the-mod-dot-menu) | `ModDotPopover`, `ModDotPanelFrame`, `ModDotSourcesPage`, `ModDotAddSourcePage` |
| **Port connections panel** | A click on a jack opens the same panel window as the mod dot (`ModDotPanelFrame`: grows out of the jack 200 ms, shrinks back 140 ms, plain 80 ms fade under Reduce Motion, instant with Animations off). A removed connection's row shrinks toward its centre (180 ms) and then the rows below close the gap (200 ms), Cmd+Z opens the gap, grows the row back and fades a 1 px accent outline (400 ms): the shared `ExitEnterTimeline` through `ExitEnterRowSlots`, the same code as the mod dot's source rows; "Disconnect all" shrinks every row together, and its title-row icon fades in or out with the gap phase; the panel's height follows frame by frame; a connection that appears while the panel is open grows in the same way as an undo; lands at once when not on screen. Row hover is a 100 ms fade. The canvas highlight of a hovered row's cable is a state change (no tween); the cable retract/grow is [the cable's own](cables.md#retracting-removed-cables). **Add destination:** the list and the search page cross-fade (outgoing alpha 1 to 0, incoming 0 to 1) while the panel's height settles to the new page's, 160 ms `easeOutCubic` going in and 110 ms `easeInCubic` coming back (an 80 ms plain fade with the height changing at once under Reduce Motion, instant when not on screen or with Animations off); a pick's new cable grows out of its source jack (the cable grow-back) as the panel swaps back and the new row grows into the list; a hovered row's preview cable is a state change (no tween); see [port connections panel](cables.md#port-connections-panel) | `PortConnectionsPanel` (`PortConnectionsPanelPages.cpp`), `PortConnectionRow`, `PortTargetSearchPage`, `PortPanelController` |
| **Velocity strip show/hide** | The grid gives up `round(p * full)` px at the bottom while the strip keeps its full height and rises from the roll's bottom edge (clipped, never squashed); 200 ms (`kScalePanelAnimMs`) `easeInOutCubic`, same as the scale panel, retargets from the current progress, lands at once when not on screen or on a persisted restore | `PianoRollComponent` / `VelocityLaneSlide` |

## Song steps

The hosted song cards ([song steps](../ai/song-steps.md)) land at once when not on screen or with Animations Off; under
Reduce Motion the icons sit still in their kind colour and the Steps fold opens as a short fade.

| What | Motion | Where |
|---|---|---|
| A card appearing (plan card, build card) | fades in over 160 ms (80 ms reduced), once, when its phase starts | `SongCardBase` |
| Plan card controls, notices and the melody line (its note glyph and wash fade with the words) | `FadeVisibility` (160 ms in, 110 ms out); the card's height follows the fade | `SongPlanCard` |
| Step icon, while its step runs | one 1.6 s linear cycle on a driver that restarts itself, in its own way per kind (a line draws, a row slides in, notes drift and fade, blocks slide, a curve draws, a knob pulses, a cable draws, sliders glide, a wave scrolls, a warning blinks, meter bars rise); finished, it is a still check | `StepIconView`, `paintStepIcon` |
| Edit-plan row icons | still before Apply; on Apply each plays one cycle in order (180 ms apart) and settles into a check | `EditPlanCard` |
| Progress bar | tweens to the new fraction over 200 ms (`easeOutCubic`) | `BuildStepsCard` |
| Steps fold (its chevron: `ChevronTurn`, 160 ms) | one timeline `openMs`, played forwards to open and backwards to close, retargeting from where it is: the sunken box grows and fades in over 300 ms (`easeOutCubic`); Reduce Motion plays it as 80 ms; the running-step ring glides block to block over 180 ms (`easeOutCubic`), fades in and out; the Details fold, thumbs and comment row use `FadeVisibility` with the height following | `BuildStepsCard`, `StepBlockBox` |
| The offer to change the song | `FadeVisibility` (160 ms in and out), the card's height following so the rows below glide; new words cross-fade from a picture of the old ones while the height glides; under Reduce Motion it only fades | `SongChangeOffer`, `BuildStepsCard` |

## The time-bounded animation rule

**All animations MUST be time-bounded.** An `AnimationDriver` runs for a finite duration and stops
at `t = 1.0`.

There are exactly **eight** permitted exceptions, and all are bounded by an *activity* rather than by a duration:

| Exception | Runs while | Confined to | Stops |
|---|---|---|---|
| AI thinking spinner (`AIChatComponent::SpinnerDot`) | a network request is in flight | its own 8x8 component | on completion or cancel |
| A step icon (`StepIconView`, [song steps](#song-steps)) | its step is running or being fixed, the icon is on screen, and motion is allowed | its own icon-sized component, repainting only its bounds | when the step finishes, the build ends or is cancelled, or the icon leaves the screen |
| Timeline playhead (`TimelinePlayheadOverlay`) | the transport is PLAYING, a drum machine Play clip loop runs, or a locate glide (160 ms, `easeOutCubic`, `PlayheadLocateGlide`) plays | a strip a few px wide, spanning the panel's ruler and lanes; a big move repaints its two strips apart | on stop or pause, with one final strip; a glide on a stopped transport ends its frames when it lands |
| Sound preview playhead (`SoundWaveformView`) | the sound the Sounds view footer shows is playing and the view is on screen | a strip a few px wide in the footer's waveform, a 30 Hz timer repainting only the old and new line strips | when the preview ends or is stopped, with one final strip |
| Modulation rings (`ModRingPump`) | a routing's modulation value moved in the last 30 frames (an LFO on a knob) and a card showing its ring is on screen | the ring's drawn box on each moving knob (the circle plus its widest stroke) or a fader's mod bar; the rings are drawn over the card's picture, so a frame re-rasters nothing; frames ride the editor's 30 Hz tick | after 30 quiet frames; the editor's 30 Hz tick starts it again when a routing moves; a ring whose drawing did not change (under 1/2000 of the range) repaints nothing |
| A view following a moving value (`MotionFramePump`: the morph map's cursor on the card and in the shape window, the Filter's response curve, the Wavetable view, the ADSR graph, the marker on the LFO and envelope curves) | the value it draws moved in the last 30 display frames (automation, an LFO or a drag on Morph X / Y, Shift, Cutoff); the view's gated 15 or 30 Hz tick notices the motion and starts the frames | the view's own bounds (the map, the response component); a frame that moved nothing repaints nothing, and the cursor's screen-reader names are rewritten only on the first frame at rest | after 30 quiet frames, or when the view is hidden; a frame with the view scrolled out of view reads nothing and counts as quiet |
| Welcome screen Help build strip (`HelpBuildStrip`) | the strip is on screen and the Animations setting allows motion (Reduce Motion and Off rest it) | the strip's own 544 x 76 bounds, one self-restarting 12 s linear `AnimationDriver` on the strip's `VBlankAnimatorUpdater`; the waveform, the button's light, shimmer and heart all read its one phase | when the strip leaves the screen (the overlay hides) or motion is turned down; it rests on a sine with the button in its resting pose |
| Drum hit light (`HitLights`: Drum Kit pads, drum machine row names, [drum kit](../modules/drum-kit.md#hit-light)) | the card or the row column is on screen: one VBlank frame per refresh compares the hit counters and repaints nothing until a pad is struck | the struck pad, row or hidden-pads line | the frames stop with the component; repaints stop when the light is out (about 200 ms) |

`zoomSettleAnim` is **not** an extra exception: it is a normal time-bounded `AnimationDriver` that
restarts on every zoom event (the restart IS the debounce) and its `onUpdate` is a no-op, so it fires
zero repaints of its own. Only `onComplete` does one-time work, thawing the raster freeze.
**A stalled frame does not skip the motion:** `AnimationDriver` moves a frame over 80 ms late by one frame and re-launches the rest, also near the end.

Never add:

- Continuous `timerCallback` repaints on `ModuleComponent` or its children outside the gated 15 Hz gate.
- A free-running `AnimationDriver` — no duration, or a duration far longer than the visible
  transition.
- Per-frame `repaint()` calls in any path that is always active rather than gated to an active
  transition.

### The playhead's confinement contract

A further exception is not granted just because the earlier ones were. The playhead earned it by satisfying
three clauses, all enforced in code and asserted in `Tests/UI/Timeline/TimelinePlayheadTests.cpp`:

1. **Playing only.** The display-rate `juce::VBlankAttachment` is created on play and dropped on stop or pause, so an idle app
   repaints nothing (`ZeroRepaintsOver100IdleFrames`). A Play clip loop counts as playing (`setClipPreviewActive`), and a
   locate glide on a stopped transport runs frames for its 160 ms and then stops them.
2. **Strip only.** A frame repaints the old and new line strips (`kStripHalfWidth` px
   either side of the line; their union, or the two apart when the line moved more than a few pixels), never the component; a frame whose rounded x did not move requests nothing
   (`PlayingRequestsConfinedStrips`).
3. **Explicit stop.** Stopping emits exactly **one** final strip, so the line settles on the
   position playback ended at, and then goes silent (`StopEmitsOneFinalStripThenSilence`).

### The paint-count pattern

`TimelinePlayheadOverlay` routes **every** repaint it asks for through one protected virtual:

```cpp
protected:
    virtual void requestRepaintStrip (juce::Rectangle<int> strip);   // default: repaint (strip)
```

A test subclasses the component and overrides that seam to count calls and record rects, which turns
"how many repaints does an idle app cost?" into an ordinary headless assertion — no peer, no message
loop, no screenshot diffing:

```cpp
struct CountingPlayhead : synth::ui::TimelinePlayheadOverlay {
    using TimelinePlayheadOverlay::TimelinePlayheadOverlay;
    int requests = 0;
    void requestRepaintStrip (juce::Rectangle<int> r) override {
        ++requests;
        TimelinePlayheadOverlay::requestRepaintStrip (r);
    }
    void tick() { timerCallback(); }   // the protected timer callback, driven by hand
};
```

**Reuse this pattern for any future timed repaint.** A repaint budget that cannot be asserted is a
repaint budget that will regress.

The sound preview's waveform is the second reuse (`SoundWaveformView::onStripRepaintForTest` is its seam): the playhead is a position, not decoration, so it moves under Reduce Motion and Animations off too. `PianoRollComponent` is the first reuse, and it is a *delegation*, not an extra exception. The roll
maps beats through its own zoom and scroll, so while it is open the overlay confines itself to
`getSharedRegion()` — empty while the roll is open, since the ruler rows follow the roll's mapping
override too, see [piano-roll](../timeline/piano-roll.md#the-ruler-above-the-roll) — and hands the
roll the drawn beat through `TimelinePlayheadOverlay::LocalPlayheadClient`. The roll draws the line
at its own x under an identical `requestRepaintStrip` seam and the identical no-move-no-repaint
gate: still one timer for the whole panel, still zero repaints while stopped. See
[piano-roll](../timeline/piano-roll.md#playhead-delegation).
