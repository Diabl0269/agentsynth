# Repaint Discipline

The rules that keep the editor's frame rate smooth. **No unconditional per-tick repaint** is the
invariant the root and `Source/UI/` `CLAUDE.md` files both carry; this doc is the mechanism behind
it. Motion itself is [animation](animation.md).

## Module cards are buffered through a zoom-frozen cache

`ModuleComponent` is buffered to an image via `synth::ui::ZoomFrozenCachedImage`
(`Source/UI/Layout/ZoomFrozenCachedImage.h`), **not** raw `setBufferedToImage(true)`.

**Why a custom cache.** JUCE's standard cached image keys on the *accumulated* device scale
(`zoomLevel x deviceScale`), so every wheel tick re-rasterizes every visible card. During a zoom
gesture `GraphEditor` freezes each card's raster scale (`setModuleRasterFrozen(true)`) — the
existing image is resampled, not re-rendered — and thaws `kZoomSettleMs` (140 ms) after the last
zoom event with exactly one crisp re-render.

**A move keeps the picture (FRO1742).** A card's picture is in its own coordinates, so a pure move changes nothing
it draws. JUCE's `Component::setBounds` nonetheless calls `invalidateAll()` on a card moved while it is not showing
(a big undo or delete glide), which re-rastered every moved card (~125 of 213 on the Load test project) on the first
frame. `ModuleComponent::moved()` calls `ZoomFrozenCachedImage::noteMoved()`, which restores what that
`invalidateAll()` dropped (only for a card not showing, and never across a paint or a partial repaint; a resize still
re-rasters, because paint reallocates on a size change). Guards:
`ZoomFrozenCachedImageTest.MovingNotShowingCardsWithoutResizingReRastersNone` and `.AMoveKeepsTheRealInvalidationsOfTheCard`.

**A glide's alpha keeps the picture too (FRO1963).** `CardGlideAnimator` hides each card it glides at alpha 0 and shows it
again when it lands; alpha is applied when the picture is drawn, but JUCE's `setAlpha` repaints the card whole, which
dropped the picture both times (~165 cards re-rendered at the start and again at the end of an undo of a macro drop on
the Load test project, about 120 ms each). The glide sets alpha through `ZoomFrozenCachedImage::setAlphaKeepingPicture`,
which restores what that repaint dropped. Guard:
`ScaleHang.AnUndoOrRedoOfAMacroDropMakesRoomInOnePassAndDrawsNoMovedCardAgainHoweverManyMacros`.

**Never call `setBufferedToImage()` on `ModuleComponent`** — JUCE asserts and silently deletes the
custom cache.

The `GraphEditor` 30 Hz connection animation blits these cached images rather than re-running JUCE
text layout and parameter reads on every animation frame. **Do not reintroduce unconditional
`repaint()` calls in `timerCallback` on module components or their always-visible children.**

A part of a card that fades in or out ([animation](animation.md#fading-things-in-and-out): a panel, the More row, a
conditional section) needs no repaint of its own: each frame's `setAlpha` (and the re-layout that follows the fade)
invalidates the card's cached image through the child, so the card re-rasters once per fade frame and not at all once
the fade has landed (`CardFades.EveryFadeFrameReachesTheCardsCachedRasterAndASettledCardPaintsNothing`).

**The panel is painted from a shared picture.** Every re-raster of a card used to re-run the panel's gradients and
rounded clip paths (about 30% of the main thread on the 264-card Load test project). `ModuleComponent::paint` now draws
the panel (shadow, fill, inner shade, header band, border or selection; `AppLookAndFeel::drawModulePanelBody`) from a
picture in `CardPanelPicture` and the title live (`drawModulePanelTitle`; the title overlaps nothing the body draws
after the header, so the pixels are those of `drawModulePanel`). The picture is keyed by card size, the context's pixel
scale, header height, selected, bypassed, the look-and-feel and its theme serial (`AppLookAndFeel::getThemeSerial()`,
bumped by every `applyTheme()`, so any theme or depth change re-renders), shared by every card with an equal key
(message thread only), kept to 64 pictures by LRU and emptied when the serial changes. Guards: `CardPanelPicture.*`
(same pixels with and without it, one render for two equal cards, re-render on a theme or size change).

A card's Depth look (Flat, Soft, Rich: [theming](theming.md#depth-levels)) is painted inside this same cache, so a level
change invalidates it with the look-and-feel change and nothing repaints at idle. A hovered card does not repaint or move: the cache is only invalidated by a look change.

## The canvas has one invalidation seam

`buildVisibleCables()` is memoized, and `GraphEditor::repaintCanvas()` is the single "canvas
changed" seam that drops the memo and repaints (`content.repaint()`). **Any new repaint of the
canvas content must go through `repaintCanvas()`, never `content.repaint()` directly.** The exceptions are animation
frames that change no cable or move cables themselves: the card glide's `Hooks::repaintArea` (it moves the cables of
gliding cards inside the memo, see below), the cable retract and a cable's curve chip while its curve morphs
(`cable_curve_chips::repaintMorphing`, [glyph-morph](glyph-morph.md)), which repaint only their own area with
`content.repaint(area)` and keep the memo. The tick's frame that only moves the flow dots goes through
`CanvasStaticLayer::repaintOver` instead (next section but one), so it keeps the static layer's picture too.

## Per-frame work does not grow with the patch

The 30 Hz tick repaints the visible cables (the signal-flow dots move along every cable), so on a project with dozens
of tracks anything per cable, per card or per macro in that paint runs hundreds of times a frame. These rules keep the
tick's own work flat and the paint linear in what is on screen, and keep animation frames off that path:

- **The tick keeps the cable memo.** `graph_editor_paint::CanvasMemo::tick()` (`GraphEditorCanvasTick.cpp`) only
  refreshes the values a cable is drawn with (signal activity, bypass, an attenuverter's amount) on the memo's cables in
  place; it drops the memo only when the routing set moved (a DirectCV or PolyBus cable appeared, went or changed jack).
  Every other change reaches the memo through `repaintCanvas()`: the editor's own edits, a card that moves or resizes
  (`GraphContentComponent::childBoundsChanged`), a knob that moves inside a card (`ModuleComponent::
  childBoundsChanged`, so a knob landing follows the on-card layout editor) and the graph's own change broadcast (a cable
  edited behind the editor's back). So **a change that moves a cable end without moving a card, a knob or a
  graph edge must call `repaintCanvas()`** (`notifyModuleContentChanged()` from a card); the tick no longer catches it.
  Rebuilding every cable on every tick cost about 10 ms a tick at 80 tracks.
- **The tick repaints only the visible cables' area** (`CanvasMemo::tick`: the union of `cablePaintBounds` over the
  cables reaching the visible canvas, cut to it; the whole canvas when the memo was dropped). So **anything else on the
  canvas that changes over time requests its own repaint** (its driver's frame, or `repaintCanvas()`); the tick no longer
  repaints it by accident. Zoomed out on a busy patch the area is most of the view; zoomed in on a few cards the cards
  away from the cables are no longer redrawn every tick.
- **Macro borders and the canvas frame are measured once per layout.** `CanvasMemo` keeps a layout generation that
  `repaintCanvas()` and `updateComponents()` bump; `macroHullTargetBounds` measures a border once per generation, and the
  tick refits the canvas frame (which measures every border) only when the generation moved. Measuring all 80 borders
  on every tick and every paint cost about 5 ms a tick at 80 tracks, and made a knob drag's small repaint cost 6 ms.
- **A pan rebuilds no cable.** `updateTransform()` drops the memo only when the zoom changed (an open macro's port jack
  slides with the zoom); a pan moves nothing in canvas space.
- **A cable rebuild works out each card's jack column once.** `rebuildVisibleCables()` opens a
  `ModuleComponent::JackLayoutPass`, inside which `drawnInputJackIndices()` is memoized per card; outside a pass it is
  recomputed live, as before. Re-deriving the column (through `getModulationTargets()`) for every cable end made a
  rebuild, and so a zoom frame, grow with ports x cables. The pass is in `rebuildVisibleCables()` itself, not only the
  memo, because the before/after snapshots a macro crossing diffs call it directly; a Cmd-drop that only settles a
  crossing applied mid-drag takes none (`ScaleHang.ADropOutOfAMacroAndBackInMakesRoomInOnePassHoweverManyMacros`).
- **A card's paint works out its jack column once.** `ModuleComponent::paint()` opens its own `JackLayoutPass` (one
  opened inside a rebuild's joins it). A card repaints under a small clip for every moving knob, ring and LED while a
  song plays, and each repaint runs the whole `paint()`; placing every drawn jack re-derived the column, every jack's
  knob and the module's modulation targets, which was about a quarter of the main thread on the playing Load test
  project (`ScaleHang.ACardPaintReadsItsModulationTargetsOnce`).
- **Look nodes up through a map built once per pass**, never a scan per item. `rebuildVisibleCables()` and its
  re-anchor passes map node id -> card and uuid -> node once; a per-cable `moduleComponentForNode()` (or a per-member
  `resolveMemberNodeId()`, a whole-graph scan) made the tick O(cables x cards x nodes) and took over 100 ms at 80
  tracks. The card of each node is found through a processor -> node map, and a macro port's owner through one
  member map (`graph_editor_paint::MacroOwnerScope`), never a search of every macro per cable end. The retract diff
  after a disconnect, undo or redo looks the cables still drawn up in a sorted list, not a scan per cable.
- **A paint computes each macro border once.** The outline, chip, collapse and '+'/'-' buttons and every port-strip row
  all ask `paintedMacroHullBounds()`; `GraphContentComponent::paint` opens a `graph_editor_paint::HullMemoScope`
  (`GraphEditorPaintMemo.h`) so the first answer per macro serves the rest of that paint. Nothing moves a card during
  one paint, so the memo never goes stale; it does not outlive the paint.
- **An animation frame repaints only what it moves.** A card glide or delete/undo ghost frame
  (`CardGlideAnimator::requestFrameRepaint`) repaints the ghosts' and snapshots' paths plus the cables touching a
  gliding card, before and after the step, and moves those cables in the memo by the change in their card's offset
  (`followCables`) instead of rebuilding every cable; a cable retract frame repaints only where its ghosts are drawn.
  The project load reveal's frames work the same way: a popping card repaints only itself (its own transform and
  alpha), and the frame asks only for the borders it fades and the cables whose drawn length changed.
  A partial paint then skips every cable (`synth::ui::cablePaintBounds`, `CableCurve.h`) and macro border whose box
  misses the clip, before building its path. The box spans every control point by min/max, so a backward cable's
  loops (out past its output, in before its input) are inside it; a box that left them out let the flow dots there stay
  on screen at an old phase. `CablePaintBounds.HoldsTheWholeDrawnPathOfEveryCable` checks it. Repainting the whole canvas and rebuilding every cable per frame made
  a one-card delete or undo cost as much as the idle tick's full paint at every frame (about 16 ms on the Load test
  project, 49 ms at 80 tracks). The tick repaints nothing at all when no cable's activity, bypass or amount changed and
  the flow dots are held (Animations Off, `loopRate()` 0): an idle Load test project cost about 18% of a core hidden
  and more on screen before (FRO1355, `GraphEditorCanvasTick.AnIdleCanvasWithHeldFlowDotsRepaintsNothing`).
- **A glide only snapshots what can be seen.** `CardGlideAnimator::arm` renders a snapshot (a full card paint) only for
  a card whose old-to-new path crosses the visible canvas; an off-screen card is neither hidden nor snapshotted but
  keeps its item, so its cables still slide. Snapshotting every moved card stalled an undo of a big Auto Arrange for
  most of a second.

- **Walk cables through one index per pass.** `AudioProcessorGraph::getConnections()` copies and sorts every cable on
  each call, so a loop over routings that asks it per routing is O(routings x cables). Build one
  `synth::ui::ConnectionIndex` (`ModMatrixEndpoints.h`, the Core `synth::ConnectionIndex` counted as one cable scan)
  and pass it to `resolveRouting` / `realEndpointBehindPorts`. The per-edit passes follow the same rule
  ([graph-queries.md](../architecture/graph-queries.md)).
  The mod dots go further: the tick counts the sources on every knob once when the routing set changes
  (`ModDotController::recountIfRoutingsChanged`) and each card's `syncModDotButtons` only looks its knobs up. Each card
  resolving every routing on its own made one duplicated track freeze the app for seconds at 20 tracks.
  When the routing set changes the tick re-syncs the cards inside one `ModuleComponent::JackLayoutPass`, and a card
  with no routed knob (`ModDotController::cardHasKnobSources`) only hides its dots without reading its modulation
  targets; `ScaleHang.ARoutingChangeReadsTheTargetsOnlyOfTheCardsWithARoutedKnob` counts it.
- **An open Mod Matrix tick does not grow per row pair.** One cable index per tick, one refresh per row, rows found by
  attenuverter id, and combos that hold one row (`ModMatrixLists`, [chrome](chrome.md)); `ScaleHangTests` holds it.
- **A closed panel does no work.** The Mod Matrix's 10 Hz tick and its graph-change refresh skip a closed matrix
  (`ModMatrixComponent::updateRowsIfOpen`); opening it catches up. The docked mixer works the same way: while its tab
  is not showing, `MixerPanelComponent::rebuildIfStale` and `rebuildWhenShown` only note that a check or a rebuild is
  due, and `visibilityChanged` runs it once when the panel shows again
  ([panel.md](../mixer/panel.md#a-rebuild-keeps-the-columns-that-did-not-change)). Rebuilding the hidden mixer after
  every edit stalled a macro drag on the Load test project for over a second.
- **A fold renders pictures only of cards that will be seen.** Unfolding every macro at once renders a member's
  picture for the fly-out only when its card lands inside the visible canvas (`MacroGroupControllerFold.cpp`); the
  others unfold without one.
- **A scrolled list paints only what is in view.** The timeline's clip lanes are laid out for every track and scrolled
  by offset, so `TimelineClipLaneArea::paintClip` culls each clip against the area being painted, in both directions;
  drawing every track's notes made a timeline scroll frame cost in proportion to the project.
- **The drag grid is one fill.** The dot grid a card drag shows (`paintDragPreviewGrid`,
  `Source/UI/Graph/DragPreviewGrid/`) is a tiled image of one dot (four tile px per canvas px, so it stays round zoomed
  in), not one ellipse per grid point: a zoomed-out view of the Load test project covers about 17,000 grid points, and
  an edge scroll repaints the whole view every tick. `TheDragGridPutsADotOnEveryMajorGridPointAtAnyZoom` holds the dot
  positions.
- **An edge-scroll tick does not recompute the landing preview every time.** See
  [layout.md](layout.md#edge-scroll-while-dragging).

`Tests/UI/Graph/GraphEditor/GraphEditorPaintWorkTests.cpp`, `GraphEditorCanvasTickTests.cpp` (same folder) and
`Tests/UI/Graph/CardGlide/CardGlideFrameCostTests.cpp` hold these as work counts (`graph_editor_paint::
workCounters()`), not timings. `Tests/App/ManyTracksProfileTests.cpp` is a disabled bench that prints the real per-frame
costs for 10 to 80 instrument tracks (`--gtest_also_run_disabled_tests --gtest_filter='*ManyTracksProfile*'`).

### The Load test project

Performance work reproduces on one saved project: `~/Music/AgentSynth/Load test.agsproj` (about 270 KB; 20 instrument
tracks, 20 macros, 264 modules, 412 cables, 39 modulation routings, no samples or hosted plugins). It is the project
whose track duplicates froze the app. It lives on the developer's machine, not in the repository. The same bench file's
`DISABLED_LoadTestProjectProfile` opens it (or `PROFILE_PROJECT=<bundle>`) and duplicates its first track
`PROFILE_DUPLICATE` times (default 10) through the real Cmd+D path, printing each duplicate's own time, the message-loop
work it leaves behind and the next paint:
`PROFILE_DUPLICATE=10 ./Tests --gtest_also_run_disabled_tests --gtest_filter='*LoadTestProjectProfile*'`.
`DISABLED_LoadTestDeleteUndoProfile` opens a temporary copy of it (autosaves left out, the copy deleted afterwards)
and prints the frames a user feels as lag (the idle tick, a pan, a zoom and a knob drag step, a timeline scroll, the
tick zoomed in on a card; `profileInteractions`, also run by `profile()` at N tracks, with
`PROFILE_SPIN_FRAME=<s> PROFILE_SPIN_KIND=tick|pan|zoom|knob|timeline` to loop one for `sample`), then the cost of
deleting the on-screen card with the most cables, undoing it, and a parameter-only undo: each
call, the one full repaint it asks for, and the average ghost frame (`profile()` prints the same at N tracks):
`./Tests --gtest_also_run_disabled_tests --gtest_filter='*LoadTestDeleteUndoProfile*'`.
Its audio-side counterpart, the per-block render cost of the same project, is `Tests/App/ModuleCpuProfileTests.cpp`
([audio-engine.md](../architecture/audio-engine.md#measuring-render-cost)).

## An idle canvas with moving flow dots draws one picture

With Animations On the flow dots move on every 30 Hz tick, so an idle canvas still repaints the visible cables' area
every frame. Painting that area directly strokes every wire, dashes every macro border and shapes every macro name, which
kept an idle Load test project at about a third of a core hidden and half a core on screen (most of it CoreGraphics
rasterising paths), against a few percent for a new project.

`synth::ui::CanvasStaticLayer` (`Source/UI/Graph/CanvasLayer/`) holds a picture of what `GraphContentComponent::paint`
draws under the cards and the dots: the background, the canvas frame, the wires (`CanvasMemo::CablePass::WiresOnly`),
the macro port strips and the dashed borders. The dots are drawn after it on every frame
(`CablePass::DotsOnly`), kept off a cable's knob and poly-bus badge, so a frame from the picture and a direct frame
look the same.

- **Only the tick's frame and the cards' own repaints keep the picture.** `CanvasMemo::tick` repaints through
  `repaintOver()` when nothing in the picture changed; any other repaint inside the editor (a card moving, a border,
  the editor's own repaint, a theme change, a pan or zoom) drops it. The layer finds out by installing a pass-through
  `juce::CachedComponentImage` on the editor (the viewport), which JUCE tells about every repaint inside it, so the
  layer never needs to know what it depends on. The editor must not have a cached image of its own. A card's own
  repaint (a meter or a mod ring, 15 times a second with audio running) is recognised by the note its
  `ZoomFrozenCachedImage` leaves just before JUCE passes the repaint up, and keeps the picture: the layer is drawn
  under the cards, and what it draws moves only when a card moves, which goes through `repaintCanvas()`.
- **A cable whose look changes is drawn live.** With audio running, the modulated cables change their activity on
  nearly every tick. A cable's first change marks it `VisibleCable::drawnLive` and repaints normally (dropping the
  picture); from then on the wires pass leaves it out and the dots pass draws it whole (wire, dots, knob, badge) over
  the picture, so its later changes keep the picture. A live cable is drawn over the macro port strips and borders
  rather than under them; the mark lasts until the cable memo is rebuilt.
- **The picture is taken after a quiet stretch**, `kQuietPaints` paints with nothing but the dots changing, so a pan, a
  drag or a glide keeps painting directly as before instead of taking a picture of a frame about to change.
- **It is aligned to device pixels.** The picture is the viewport's size times the display scale and is drawn back with
  nearest-pixel sampling; on a fractional display scale the layer always paints directly.
- **Cables on top** (the setting that draws cables over the cards) leaves the cables live in `paintOverChildren`; only
  the background and borders come from the picture.

`GraphEditorCanvasTick.AnIdleCanvasWithMovingFlowDotsDrawsNoWireOrBorderAtAnySize` holds an idle frame at no wire
stroked and no border dashed at 4 and 16 tracks, `AFrameDrawnFromThePictureLooksLikeADirectPaint` the pixels,
`AnyRepaintOtherThanTheDotsDropsThePicture` the drops, `ACardsOwnRepaintKeepsThePicture` and
`ACableWhoseLookKeepsChangingIsDrawnOverThePicture` the two that keep it. The picture is rasterised like the context it
is drawn into (a native image for the window, a software one for a software snapshot), so the two compare exactly. `Tools/ui-verify/idle_cpu.py` measures what Activity Monitor shows for an idle project. **A test-mode launch under-reports it**
(it plays through the silent device and skips the real audio device), so a CPU claim quotes `--table`, whose user-style column
launches like a user: on the Load test project with a real audio device, Animations On 29%, Off 26% (test mode 14%); the empty
app 7% On, 7% Off (test mode 8% On, 2% Off). Run-to-run spread is a few points on a busy machine, so the table takes the median
of three windows. The `sample` of a user-style launch puts most of the cost on the audio device thread (about 4% of a core for the
empty app, about 18% for Load test, the render itself); the main thread is about 7% on Load test, of which paint and timers are
a third and the rest is the window server compositing the dots' area every frame. Earlier test-mode figures for the same project
(Animations On 35% before the idle-canvas picture, 20% after; a new project 4%) were true for the silent device only.

**The dots themselves are cheap to place and fill** (`synth::ui::CableFlowDots`, `Source/UI/Graph/CanvasLayer/`).
Placing a dot with `juce::Path::getPointAlongPath` flattens the whole curve each time, and measuring its length
flattens it again; filling each cable's dots under its own colour builds a platform colour per cable. Each cable's
curve is now flattened once, with the tolerance `getPointAlongPath` measures with, and kept as its points and the
distance to each, keyed by the cable's two ends (a moved end gets a new track); a dot is placed by a binary search
and one step into its segment, so it lands on the same point. On the picture's frames the dots of every cable are
batched by colour and filled once per colour. `GraphEditorCanvasTick.AnIdleFrameMeasuresNoCableAndFillsItsDotsOncePerColour`
holds an idle frame at no cable measured and one fill per colour at 4 and 16 tracks; `CableFlowDotsTests` holds a dot
within half a pixel of where `getPointAlongPath` put it. With the hidden scopes' timers stopped too
([visualizers](visualizers.md#scopecomponent)), the Load test project on screen with Animations On measured
(interleaved runs against the build before): without audio 11.4% and 10.5% before, 9.9%, 10.1% and 9.1% after; with
audio 19.8% and 17.8% before, 17.1% and 17.4% after. A 10 s sample of the message thread: window paint 224 samples
before, 116 after; dot placement and fill 63 before, 20 after; scope ticks 18 before, none after. What is left with
audio is mostly the audio render, which keeps running for modules with no sound to make (that needs a graph-wide
silence design, beyond this canvas work).

## Gated timers, not free-running ones

- **`ModuleComponent::timerCallback` runs at 15 Hz** (`startTimerHz(15)`) and repaints only when the
  display needs to change: when RMS level changes, when active modulation routing changes, or when
  the sequencer step index changes. **It repaints only what changed, never the whole card**: the
  header's activity LED (`detail::activityLedArea()`) repaints only when what it draws changes, that
  is when it turns on or off or its alpha moves by more than 0.05 (`detail::activityLedState`, shared
  by paint and the gate), so a loud steady signal (alpha pinned at 1) or a quiet one (pinned at 0.3)
  whose level jitters repaints nothing; a moving routing
  repaints the ring it moves (`ModuleComponent::tickModulationRings()`, only the ring's drawn box, never the knob
  or the card; the whole card only when the driven control cannot be placed). A whole-card repaint re-rasters every child into the cache, so
  a kick drum or a modulated Filter did it up to 15 times a second and the Drum Kit and Filter
  cards flickered under a playing song. Guards: `DrumKitCard.AKickCrossingTheLevelThresholdRepaintsOnlyTheActivityLed`,
  `DrumKitCard.ALoudSteadySignalThatJittersRepaintsNoActivityLed`,
  `LevelRingMoves.AMovingRoutingRepaintsOnlyTheControlItDrives` (read the cache's stale area).
- **A modulated knob's ring steps on the editor's 30 Hz tick, and only the ring is re-rastered.** While a routing
  moves, `ModRingPump` (a hidden child of the editor) runs one frame per tick of the editor's 30 Hz timer: it
  rewrites the display cache's values from the live readings (`AudioEngine::refreshModulationDisplayValues`: atomics
  only, no graph walk, no allocation) and steps the rings of the cards on screen. It stops after 30 quiet frames and
  the editor's 30 Hz tick, which keeps the full rebuild for structure, starts it again, so an idle canvas runs no
  frames. The frames ride the tick, not each display refresh, so their repaints land in the window pass the tick
  already makes (cable flow, meters): at display rate the extra window passes and commits cost the playing Load test
  project about 20 points of main thread. A ring repaints only when it would draw differently from its last repaint (a value step of 1/2000 or more,
  its amount, polarity, hover or fade; every routing on a knob is compared, so two still sources repaint nothing). The
  ring is the card's live layer (next section), so a frame draws the card's picture and the ring and re-rasters
  nothing; a ringed knob's own picture (`RingedKnobPicture`, installed by `ModRingFades::holdKnob`) is drawn over the
  ring by the live layer, so the knob keeps its place above the ring and is not painted per frame. A card with no ring
  in motion is still followed by its own 15 Hz tick (fades, a new amount). The measured rate is in test mode (`modRingPump`:
  `ringFramesPerSecond`, `liveRingPaints`). Guards: `Tests/UI/Graph/ModDot/RingRepaintTests.cpp` (`RingRepaint.*`,
  `ModRingPump.*`).
- **An envelope or LFO card's playhead repaints only the strip it moves through.** `CurveEditorComponent::setPlayhead`
  invalidates the old and the new marker strips (`playheadMarkerBounds()`: the dot's reach plus the hairline, full
  height) and not the whole editor; the marker is drawn at paint time from the playhead, so what shows is what a full
  repaint shows. Guard: `CurveEditorPaintTest.APlayheadStepRepaintsOnlyTheMarkerStripsAndLooksLikeAFullRepaint`.
  A move under a tenth of a pixel is left undrawn.
- **The marker moves between audio blocks.** A module publishes its LFO phase or envelope progress once per block
  (`synth::AtomicPlayhead` in `Modules/VisualBuffer.h`: position, rate, a publish count and a restart count in one
  lock-free word), which at long blocks is far below the display rate. The card's 15 Hz tick only notices that the
  marker moved and starts a `MotionFramePump`; each frame `PlayheadFollower` runs the published rate forward, eases any
  error out without ever stepping backwards, and jumps on a retrigger, a new envelope stage or a stage end. The frames
  stop 30 quiet frames after publishing stops (bypass, mute, no device) or the marker rests, and a card scrolled out of
  view reads nothing. A free-running LFO never rests, so its card runs frames for as long as it is on screen. Guards:
  `PlayheadFollower.*` and `MotionFollow.EveryMovingMarkerReaderFollowsOnDisplayRateFrames`
  (`Tests/UI/ModuleViews/MotionFollowTests.cpp`), `ModuleComponentTest.LfoMarkerIsDrawnOnFramesThatRunWhileItIsPublished`.
- **The marker's look is one app-wide choice**: Dot and line (default), Dot only or Line only, in the right-click and
  Shift+F10 menu of the LFO card's curve (the Marker submenu) and of the envelope curve. It is saved as
  `curveMarkerStyle`, and every open curve editor cross-fades to it (`UI/ModuleViews/CurveEditor/CurveMarkerStyle.h`).
- **A display that follows a modulated value ticks faster only while it moves.** The Wavetable
  display reads the live position at 15 Hz and switches to 30 Hz only while the drawn or the live
  position moves (an LFO on Position), back to 15 Hz once both rest; the repaint stays gated on its
  change signature, so a held value repaints nothing and only the display's own bounds are
  invalidated in the card cache ([visualizers](visualizers.md#wavetabledisplaycomponent)).
- **A view that draws a moving value follows it at display rate only while it moves.** The morph map's cursor
  (`ShapeMapController::pollCursor`, from the card's 15 Hz tick and the shape window's poll) and the Filter's response
  curve (its 30 Hz timer) only notice the motion; `MotionFramePump` (`Source/UI/Layout/MotionFramePump.h`, a
  `juce::VBlankAttachment` on the view) then runs one frame per display refresh, each reading the modulated value and
  repainting the view's own bounds when it moved, and stops after 30 quiet frames. A gated tick drew an automated
  Morph X in 15 steps a second, which a screen capture shows as a stepping cursor. An idle view runs no frame. Guards:
  `MotionFollow.*`, `MotionFramePump.*` (`Tests/UI/ModuleViews/MotionFollowTests.cpp`).
- **A theme switch is exactly one re-skin pass**: `AppLookAndFeel::applyTheme()` into
  `sendLookAndFeelChangeMessage()` into one `repaint()`. No timer is started and no continuous
  repaint is added during or after a theme switch.
- **`applyToolbarIcons()` is gated** to narrow-mode transitions in `MainComponent::resized()`, not
  run on every resize frame, because rebuilding each button's recoloured `Drawable` art is
  expensive — see [chrome](chrome.md#toolbar-buttons).
- **The status bar polls at 5 Hz** and repaints only itself. There are zero `writeToLog` calls in
  the status-polling path.
- **Automation-to-UI reflection adds no new timer.** `GraphEditor::timerCallback()`'s existing 30 Hz
  tick drains `AudioEngine::getAutomationUiFeed()` and calls
  `ModuleComponent::reflectParameterValue()`, which only ever calls
  `slider->setValue(..., juce::dontSendNotification)` — no direct `repaint()`. The card's own gated
  15 Hz timer and buffered-image cache pick the change up on their own schedule, the same as any
  other control change.
- **The timeline panel's transport poll adds no timer.** It rides `MainComponent`'s existing 10 Hz
  tick, only while the panel is visible, and repaints the ruler only when the ruler's own state —
  time signature, loop trio — changed. The playhead's display-rate strip repaint is a permitted exception
  and runs only while the transport is playing; see
  [animation](animation.md#the-time-bounded-animation-rule).
- **The track headers' channel-chip meters share ONE gated 15 Hz timer**, the same shape as
  `ModuleComponent`'s meter poll and not a new animation exception for the same reason: the tick is
  unconditional but the **repaint is not**. `TimelinePanelComponent` — not each chip, since up to
  `TimelineDoc::kMaxTracks` rows would mean 256 independent timers — ticks every header's
  `tickChannelMeter()`, and `ChannelChipComponent::setMeterLevel` repaints only when the drawn level
  crosses a coarse threshold, returning whether it did, so the gate itself is testable without
  driving a real timer. The timer starts when the panel gets a `TrackHeaderHost` and stops when it
  loses one, and `timerCallback` returns immediately while the panel is hidden. The per-tick read is
  `TrackChannelLinkSurface::getChannelMeterPeak` — two atomic reads off a cached strip id — never
  `getChannelInfo()`, which re-derives the link from the live graph (a node scan plus two
  connection-list BFS walks) and is a per-click cost, not a per-row-per-frame one.

## Modulation rings draw over the card's picture

A card's modulation rings (and fader mod bars, the drop-target outlines, and the Sampler's grains, under the rings:
[`sampler-granular.md`](../modules/sampler-granular.md#the-grain-picture)) are not in its cached picture. The
card's `ZoomFrozenCachedImage` draws them live, straight into the window's context, right after it blits the
picture (`setLivePainter`; the card installs `paintModulationRings`). While the cache renders the picture
(`isRenderingPicture()`) the card's `paint()` leaves them out; a snapshot (`createComponentSnapshot`, which skips the
cache) paints them in `paint()` as before, and `lastRaster()` hands out a copy with the live layer drawn in, so a
glide or fold ghost keeps its rings. Because the live layer is drawn in the card's own paint slot, the cards above
still cover it and it takes the card's alpha and transform. A ring frame repaints through `repaintLive(area)`, which
leaves the picture valid and still marks the repaint as the card's own (so `CanvasStaticLayer` keeps its picture
too): a frame costs one blit of the picture under the ring's box plus the ring. Drawing a ring re-rastered the
card's box around it before, with the knob, its label and the canvas under it, which doubled the main thread on the
playing Load test project. The live layer runs on every paint that crosses the card (the cable
tick), so a card with no ring returns at once and each ring outside the paint's clip is skipped.

**A control the picture leaves out (a ringed knob or fader, `ModRingFades::heldKnobs`) is drawn by the live layer on
every frame, ring or no ring**, or it disappears (`ModuleComponentTest.AKnobStaysDrawnOnEveryFrameOfItsRingFadingInAndOut`).

**Anything the live layer draws stays out of the picture, and only a change that only the live layer draws may use
`repaintLive`.** Guards: `RingRepaint.TheLiveRingLooksLikeTheRingPaintedWithTheCard` (same pixels as the card painted
whole), `RingRepaint.ARingStepKeepsTheCardsPictureAndPaintsNoKnob`, `RingRepaint.TheCardsPictureLeavesTheRingOut`.

## Animations skip what is out of view

A card panned off the canvas (or beyond any view that clips it) draws nothing, so a display on it that keeps its per-tick
work only burns the main thread. `synth::ui::isScrolledOutOfView(component)` (`Source/UI/Layout/ScrolledOutOfView.h`) is
true when an ancestor's bounds clip the component away entirely; it walks the parents once, in the parents' own pixels,
so a zoomed canvas and a scrolled one are measured alike. A component with no parent, or under a parent not laid out yet
(an empty box), is never out of view.

Every display that polls a live reading asks it first and returns at once: the filter response, the trigger meter, the
gain-reduction meter, the sample view, the wavetable view, the scope and the EQ spectrum. The card's activity light also
repaints only on screen. The check sits before the reading, never after, and the display keeps its last-drawn state, so the
first tick after it is back sees the difference and repaints (at most one timer period later, 33 to 67 ms). A scope that is
out of view stops calling `markWatched()`, so a module that sleeps while unwatched may sleep.

Two things are never skipped: state that must stay in step with the model (the EQ's band sync and restore bookkeeping, the
card's undo and macro polling, a ring's fades), and a display's own frame rate while it is on screen (smoothness bar, no
caps). A new display with a timer asks `isScrolledOutOfView` as its first line. Guards: `ScrolledOutOfView.*` (in `ScopeTests.cpp`),
`ScopeTest.AScopeOutsideTheViewReadsNothingAndCatchesUpWhenBack`.

## All UI animation is time-bounded

Animations run for a finite transition duration and stop when settled. Never add a continuous or
per-frame animation outside the exceptions defined in
[animation](animation.md#the-time-bounded-animation-rule), each of which is bounded by an activity
rather than by a duration.
