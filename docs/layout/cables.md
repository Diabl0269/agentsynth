# Cables

One drawn wire on the patch canvas: what it is made of, how it is enumerated, hit-tested and
hovered, and how its colour is resolved.

## Cables are not graph edges

A **cable** is one wire as the user sees it, which is not the same thing as a
`juce::AudioProcessorGraph::Connection`:

| Drawn as | Backed by |
|---|---|
| Audio / MIDI wire | one graph edge |
| Attenuverter chain | two edges plus a hidden `AttenuverterModule` node |
| Poly bus | `voiceCount` parallel edges |

Anything that identifies, hit-tests, colours or removes a cable therefore keys on the logical view,
not on the raw edge. `GraphEditor::CableId` is that identity: `srcUid` / `srcPort` / `dstUid` /
`dstPort` plus `attenUid`, non-zero only for an attenuverter chain.

## One enumeration for paint and mouse

`GraphEditor::buildVisibleCables()` returns every drawn cable, in paint order, as `VisibleCable`
records carrying geometry, signal kind, source category, activity and bypass state. **Both**
`GraphContentComponent::paint()` and hit-testing consume that one list — they share the same literal
`std::vector`, not two independently-built ones.

This is load-bearing: computing the drawn curve and the clickable curve separately means they drift
apart the first time either is tweaked, and clicks silently miss the wire. For the same reason the
bezier lives in exactly one place, `synth::ui::makeCablePath()` (`Source/UI/Layout/CableCurve.h`),
which `GraphEditor::buildCablePath()` (paint and hit-testing) and `AppLookAndFeel::drawConnectionWire`'s
fallback curve both call. Cable geometry is canvas-space, so zoom and
pan alone can never move a cable — only a graph edit invalidates it.

**Direction rule.** `p1` is always the output (source) end and `p2` the input (destination) end, fixed
by the caller (the in-progress drag wire swaps its endpoints when the drag started on an input). The
cable leaves `p1` heading right and enters `p2` heading right, from the left. Forward cables use a
handle of half the run, at least 50 px (`kCableMinHandle`) but never more than half the vertical gap, so
anything 100 px or more apart is the plain half-run curve, a near-vertical cable still bulges out
sideways, and a short hop (a macro's interior jack to a member) doesn't overshoot into a kink. Backward
cables use a handle of the full backward run clamped to 50 to 300 px (`kCableMaxBackHandle`), which keeps
the loop out of the output visibly to the right of its card, so a cable never leaves over its own card or arrives from below.
**The wall.** The canvas clips what is left of x = 0, so `cableEndHandle` shortens the input-end handle just enough
that a loop into a card near the wall stays `kCableWallInset` inside it (continuously, so nothing jumps while a card
is dragged). Next to the wall there is no room beside the card, so that cable enters from above, behind the card.
Guard: `CablePathWall.*`.

`buildVisibleCables()` returns a **memoized `const&`**: it is rebuilt only when
`GraphEditor::repaintCanvas()` invalidates the memo or the routing set changes (see
[rendering](rendering.md#per-frame-work-does-not-grow-with-the-patch)), not on every call and not on every tick; the
tick refreshes cable activity in place. **The returned reference must never be stored across a `repaintCanvas()`, a `timerCallback()`
or a graph edit** — any of those can invalidate and rebuild the backing vector.

A collapsed macro re-anchors the cables crossing its boundary in a post-process pass at the end of
`rebuildVisibleCables()` — see [macro-cards](macro-cards.md#cables-re-anchor-around-a-collapsed-macro).
That pass runs AFTER the knob-landing pass below, so a cable that is both knob-bound and crosses a
collapsed macro's boundary ends up re-anchored to the macro card. The pass lives in
`GraphEditorMacroCableAnchors.cpp`.

### Nested macros

With nested macros (see [macro-cards](macro-cards.md#nested-macros)), every hidden node maps to its **outermost collapsed ancestor**: the collapsed
macro with no collapsed ancestor of its own, whose card is the only one on screen for it. The usual
rules then apply to that card:

- both ends under the same card (however deep each sits) → the cable is dropped;
- ends under two different cards → both ends anchor, each on its own card;
- one hidden end → it anchors on that card.

A port jack anchor is used only when the hidden end is a port of that outermost macro itself; a
nested child's port hidden under the card takes the card's directional edge anchor, like any other
interior member.

`buildVisibleCables()` itself, one step further out than `rebuildVisibleCables()`'s own post-passes,
overlays `MacroCrossingAnimator::applyTo()` on the freshly-rebuilt vector — the FRO41 cable-slide
tween a Cmd-drag that crosses a macro's hull can arm on finalize (see
[`docs/macros/menu-and-membership.md#cable-crawl-and-module-flash-fro41`](../macros/menu-and-membership.md#cable-crawl-and-module-flash-fro41)).
It lives at the memo-wrapper level, not inside `rebuildVisibleCables()`, purely so the tween can
overwrite a matched cable's endpoints without teaching that enumeration anything about macros; while
no tween is live it is a no-op and the memo's own live-graph anchors show through unchanged. It offsets
each matched endpoint from its LIVE anchor, so a slide started mid-drag stays attached to the moving card.

### Retracting removed cables

A cable that goes away does not vanish, and one that comes back does not blink in. `CableRetractAnimator`
(`Source/UI/Graph/CableRetractAnimator/`) is pure state, armed by `GraphEditor::retractCablesGoneSince(before,
growAdded)` with the cables drawn before a change (`snapshotCablesForRetract()`), and driven by one tween: 320 ms when a cable retracts, 220 ms otherwise.

- **Retract.** A cable no longer drawn pulls back into its source jack (`easeInOutCubic`), staying fully opaque
  until 87% of the tween (its end is then within 1% of the jack) and then fading to 0 linearly over the rest. Callers: `disconnectCable`, `disconnectPort`,
  `removeModulator` (and so the mod dot panel's remove button), `MacroGroupController::deleteMacroPortManually`
  (through the `GraphCanvasHost` seam), a delete that removes a macro (its cables retract while the
  card shrinks away) and `AppUndoManager::undo()`/`redo()`, so Cmd+Z taking a cable away
  animates too. The ghosts paint in `GraphContentComponent::paint` after the live cables.
- **Grow.** Undo and redo pass `growAdded`, and so does a cable dropped on a macro's port under Reduce Motion
  (`GraphEditor::armMacroPortSlide`, which slides it from the drop point otherwise; see
  [ports](../macros/ports.md#a-cable-dropped-on-a-folded-card)): a cable in the graph now that was not drawn before grows from its
  source jack out to its destination (`easeOutCubic`) while its opacity rises over the first 40%. The cable is real
  already, so the normal cable pass skips its id and the growing wire is drawn instead (no flow dots or knob until
  it lands). More than 16 cables in one step skip the grow (a mass undo shows them at once). Undoing the mod dot
  panel's remove button grows the cable back this way.
- **Chains.** A change that turns one cable into two (a module inserted on a cable) or two into one (the middle of a
  chain deleted and healed) is neither a retract nor a grow: `Options::morphChains` matches the cables on the jacks
  they share, and the new halves run out of the old cable, or the old halves run onto the new one, instead
  ([split and join](insert-motion.md#cables-around-an-inserted-or-deleted-module)). `GraphEditor::morphCablesSince` arms
  only that (the insert and the delete call it); `retractCablesGoneSince` (undo, redo, disconnects) also detects it.
  A cable that fits neither shape keeps its retract or grow.
- **Reduce Motion** is an 80 ms alpha fade, out or in, with no geometry change. **Animations: Off** shows the result
  at once.
- Each frame repaints only the area the moving wires were and are drawn in (`CableRetractAnimator::paintArea`).

New does not go through undo/redo and does not animate; a project opened on screen draws its cables out from their
source jacks instead, each once both its ends have appeared ([project load reveal](animation.md#project-load-reveal)).

## Cable layer

By default every connected cable is painted in `GraphContentComponent::paint`, before the module cards (children), so
a cable passes behind a card it crosses. Two things change that:

- **The wire being dragged out of a jack** is stroked in `paintOverChildren`, so it is in front of every card for the
  whole drag.
- **Settings -> Preferences -> Graph -> "Draw cables on top of modules"** (`"cablesOnTop"`, OFF by default;
  `GraphEditor::cablesOnTop`) moves the whole connected-cable pass to `paintOverChildren`, after the gliding card
  snapshots and before the knob-landing dots.
- **The "xN" pill of a poly bus** sits beside the wire's midpoint, slid along the wire to the nearest spot no card
  covers (`cable_curve_chips::polyBadgeRectIfClear`). When cards cover the wire end to end (Poly MIDI right beside the
  card it feeds) no spot is clear, and the pill is painted in `paintOverChildren` over the cards, so the whole label
  always shows. Hovering it shows a tooltip that explains it ("Poly bus: 8 voices travel on this one cable, one per
  note that can sound at once"; `cable_curve_chips::tooltipAt`, set from `GraphEditor::mouseMove`, which restores the
  canvas hint elsewhere); a curve chip has one too. Guard: `PolyBadgeTooltip.*`.

Both the default and the on-top layer run the one `GraphContentComponent::paintCables`, so they cannot drift. Hit-testing is geometric
([Hit-testing](#hit-testing)) and does not depend on the layer; a click inside a card still goes to the card.

## Knob landing

FRO312: a `ModCV` jack with a bound, VISIBLE knob (`ModuleComponent::sliderIndexForModTarget` /
`getModRingSliderIndex` >= 0) draws no gutter dot at all — see
[the drag-to-knob doc](../modules/modulation.md#drag-to-knob-modulation) for why the jack is hidden
and how the input column packs around the gap. A cable of ANY kind (`AttenuverterChain`, `DirectCV`,
or `ModRouting`/poly bus) whose destination is such a jack therefore has nowhere else to land: it
ends at the knob's ring-landing point instead, the same for every kind, because
`ModuleComponent::getPortCenter` itself returns that point for a knob-bound visible index — there is
no separate "gutter position" left to choose between. `GraphEditor::reanchorCablesToKnobTargets`
(`GraphEditorModHover.cpp`) still runs as a post-pass at the end of `rebuildVisibleCables()` and sets
`VisibleCable::landsOnKnob`, but by the time it runs `cable.p2` is normally already correct — the
pass exists to flag every kind uniformly rather than to move the point.

FRO313: the anchor (`ModuleComponent::getModTargetKnobAnchor`) sits just OUTSIDE the ring's own
drawn arc, not on it — same rotary-start angle (norm 0, lower-left) as before, but the radius is
pushed out by half the ring's stroke width (clears the arc itself) + half the landing dot's own
diameter + a 2px gap, so the dot never visually overlaps the arc it used to sit directly on. It
still shares `AppLookAndFeel::modRingAngleForNorm` (via `modRingPointForNorm` in
`ModuleComponentInternal.h`) with the ring drawn at [modulation rings on
knobs](../modules/modulation.md#modulation-rings-on-knobs), so the cable always lands at a fixed,
predictable offset from the ring, never a hand-rolled approximation.

`destNodeId`/`destChannel` carry the logical destination as a RAW channel (matching
`ModulationTarget::channelIndex`), set for every cable kind so they also serve as the
[hover-correlation](#hover) key.

**Fallback when the knob is out of view.** A knob on a tab that is not shown paints no ring and no dot, and its
cable cannot end on it. A target that also has a gutter jack (a stored tabbed layout, such as the old Wavetable pages) keeps that jack drawn on every tab
(`knobAnchorForVisibleInputJack` never binds a tabbed knob's jack, so the jack column is the same on every tab), and
its cable ends on the knob while the knob's tab is shown and on the jack otherwise. A knob-only target (every Pluck and
Mallet knob, the Wavetable's Unison, a Drum Kit pad knob) has no jack to fall back on: its cable parks at the card's
the control that brings its knob back, as a folded More row's does: the right edge of the tab button holding the knob,
or of the pad's tile in the Drum Kit's pad grid (`kParkedEdgeMargin`, 10 px from that edge to the dot's right edge, so
the dot's centre is 13.5 px in, level with the middle). A tab's title stays centred and glides aside only where the dot
would touch it; the pad's name is trimmed on the right to clear it; a pad hidden from the card falls back to 10 px in
from the card's left edge, level with the top of the pad panel. **Every cable parked on one tab or tile ends at its one
dot** (`ModuleComponent::parkedCableEnd`); only the hidden pad's fallback spot, which has no dot to share, steps them
6 px apart. A parked end draws the landing dot, in the cable's colour over the card like a knob's. The tab strip and the
pad grid let a press on the dot through to the card, so it never picks the tab or pad: a release under 3 px away
(`ModDotController::kClickThresholdPx`) is a **click** and opens the dot's
[modulation list](#the-dot-on-a-closed-tab); past that it is a **drag**, which picks up the
cable connected last by its input jack, as a drag from that jack does. Each dot also carries a focusable button
(`ModuleComponent::syncParkedDotButtons`), after the strip in the Tab order. A knob-only target of a folded More row ends
at the left edge of the More
button instead (`moreRowButtonForKnobOnlyJack`), never on a gutter row that belongs to the next real jack.

The Sampler's Start and End are [handles on its waveform](../modules/modules.md#sampler-region-handles) and draw no jack
either. While the wave has no handle (no sample yet, Instrument mode) their cables park the same way: on the Mode row's
Sample segment in Instrument mode, else on Load Sample (`ModuleComponent::parkedHandlePlace`), with no jack row, and a
press on the dot passes through the button or segment to the card. Start and End share that one dot, and a click on
it opens the same [modulation list](#the-dot-on-a-closed-tab), where a heading hands the keys to the button or segment
(it never switches Mode or loads a sample). Loading a sample or switching Mode glides the ends.

### On the Snapshots button

A cable on a module's Snap X, Y or Z ([snapshots](../modules/snapshots.md#on-the-card)) ends on that knob in the open
snapshots panel, and on the top right corner of the card's Snapshots button while the knob is not on show. All of a
card's ring cables share that one dot. It has a band of the surface colour round it, so it reads the same on the lit
button as at rest, and it sits in the same place in both.

The dot differs from a tab's in one way: a **drag sets the depth**, as on a knob's own dot, and Cmd+drag picks the cable
up. With several ring cables the drag sets the newest one, and a click lists them all.

A folded macro's button and panel take the same cables. While the macro is open they end on the left edge of its
border, on the header line; under a folded outer macro they end on that card's edge. A source inside the folded macro has
no wire: its dot alone shows on the button or the knob (`SnapshotsCard::undrawnCables`).

A cable let go on the button, or on the open panel beside its knobs, opens a list of Snap X, Snap Y and, with 3D on,
Snap Z. Below two snapshots the drop is [refused with the reason](#a-refused-drop-says-why). The open panel covers what
lies under it: `SnapshotPanels::covers` keeps drops, hover targets, end dots and names off the cards behind it.

**The landing dot.** `paint()` draws cables BEFORE module cards paint as children, so a cable
re-anchored deep into a card's knob has its final stretch drawn underneath the opaque card.
`GraphContentComponent::paintOverChildren` draws a dot (`ModuleComponent::kKnobLandingDotDiameter`,
7px), in the cable's own resolved colour, at `p2` for every `landsOnKnob` cable — the one part of a
knob-landing cable guaranteed to be visible on top of the card. The same dot is also the pickup
target: since the gutter jack a cable used to be picked up/disconnected from no longer exists for a
knob-bound target, a click within a few px of the dot claims the same
begin/drag/endConnectionDrag gesture a real input jack starts — see
`ModuleComponent::wantsCablePickupGestureFor`/`handleCablePickupGesture`, wired onto the knob itself
(`CardKnobSlider::wantsCablePickupGesture`/`onCablePickupGesture`) rather than into
`getPortForPoint`, exactly like the ring-amount-drag gesture already sitting on the same knob. Morph X / Y cables
always land on the Morph knobs, never on the morph map's sliders ([custom-filter](../modules/custom-filter.md#card)).
When the knob has at least one attenuverter routing, a plain press on the dot is NOT a pickup any
more: it is the [mod-dot drag](../modules/modulation.md#the-mod-dot-drag-an-amount-from-the-landing-dot)
(the amount of the last-chosen source), and **Cmd+press** keeps the cable pickup. A dot with no
attenuverter routing (a direct or poly cable, or a bare knob's drop spot) still starts the cable drag
on a plain press.

**Invalidation.** The knob-landing pass runs on every `rebuildVisibleCables()`, so it follows a
moved/resized card automatically (both already call `repaintCanvas()`), and a knob moved inside its card (the on-card
layout editor) through `ModuleComponent::childBoundsChanged`. A tab-page switch
changes which knob is visible without moving or resizing the card, so it explicitly calls
`GraphEditor::notifyModuleContentChanged()` (a public wrapper around the otherwise-private
`repaintCanvas()`) to invalidate the memo too.

## The dot on a closed tab

A card tab that is not shown, and a Drum Kit pad that is not picked, keeps one dot for all the cables waiting on it
([above](#knob-landing)). A click on it, or Return or Space on its button, opens `ModDotTabPanel`: the list of
what modulates the knobs there, titled like "String: 3 modulations", in the knob menu's frame beside the dot.

* **Rows.** One group per knob, each the knob menu's own rows (`ModDotSourcesPage::useAsGroup`: amount, curve, timeline,
  remove) under a heading with the knob's name, bypassed routings included. There is no Add source and no Pick on canvas.
  The list scrolls past the room on screen.
* **Headings.** A click or Return on a heading shows the knob's tab, or picks its pad, and gives the knob the keys.
* **Keys.** Up and Down walk headings and rows, Left and Right set an amount, Delete removes, Esc closes and returns to
  the dot.
* **Following the graph.** The editor's tick re-reads it, so an undo brings a row back and no row stays on a routing that
  is gone. Removing the last row closes the panel and takes the dot away.

A drag on the dot picks up the last-connected cable and opens nothing. Tests:
`Tests/UI/Graph/ModDot/ModDotTabPanelTests.cpp`.

## The end glides when the More row toggles

Folding or unfolding a card's More row moves where a cable lands on a control in that row: between the knob's ring
(`getModTargetKnobAnchor`) and the left edge of the More button (`moreRowButtonForKnobOnlyJack`). The end does not
jump. `CardBody::setMoreUnfolded` asks `CableEndGlide` (`Source/UI/Graph/GraphEditor/CableEndGlide.{h,cpp}`, owned by
`graph_editor_paint::CanvasMemo`) to record where each cable landing on the card is drawn, and for the row's fade time
(160 ms in, 110 ms out) `buildVisibleCables()` moves `p2` from that old place to the live anchor
(`easeOutCubic` opening, `easeInCubic` closing; a plain short linear move under Reduce Motion; at once under
Animations Off or off screen). Only the drawn end moves, never a card's bounds. The old place is stored relative to
its card, so a card the canvas pushes aside during the fade carries the end with it, and a toggle that reverses a
glide in flight starts from where the end is on screen. A knob-only control (no gutter jack, like Pan) of a row that is fading out already answers for the folded row
(`CardBody::isFoldingAway`), so its cable heads for the More button from the first frame and the landing dot goes with it.
A control that also has a gutter jack keeps its knob until the fade ends, since the jack joins the gutter column only
then, so when a fold begins `CableEndGlide::begin` asks the card where that jack will sit (`ModuleComponent::foldedJackCentre`:
the drawn column with the jack added back, by the same math as `getPortCenter`) and the end glides to that place, so it
does not jump when the fade ends. Each frame repaints the canvas and the glide stops repainting when it ends.

A tab switch (`CardBody::selectTab`), a Drum Kit pad pick and the Sampler's handles leaving or rejoining the wave move ends the same way through
`ModuleComponent::glideCableEnds` (`CableEndGlide::beginMove`): the old tab's cables leave their knobs for the parked
place or the gutter jack while the new tab's cables arrive on their knobs, over the fade-in time with `easeOutCubic`,
a plain short move under Reduce Motion and at once under Animations Off.

## Hit-testing

`GraphEditor::getCableAt(canvasPos, tolerance)` returns the topmost cable within `tolerance` canvas
px (default `kCableHitTolerance` = 7 px, wider than the wire so thin cables stay grabbable).
Distance is the perpendicular distance to the bezier via `juce::Path::getNearestPoint` — note that
method *returns* the distance **along** the path and writes the nearest point out by reference, so
the perpendicular distance is `pos.getDistanceFrom(nearestPoint)`.

Ties go to the later cable, matching paint order: mod wires draw over audio wires.

## A refused drop says why

A cable released on a jack that cannot take it (an output on an output, or a MIDI jack against an audio or CV jack:
Poly MIDI's Poly Out carries CV, so the Oscillator's MIDI input refuses it) makes no cable, and `GraphEditor::endConnectionDrag`
reports the reason through a toast with error severity (`GraphEditor::onDropRefused`, wired in `MainComponentSetup.cpp`; [toast](chrome.md#toast)), so a refusal is as visible as the cable it did not make. Nothing is said when the cable lands somewhere else
on the same release (a collapsed macro's card, a plugin's knob picker).

Every knob that can be modulated takes a cable (the rest are wiring switches and choices, which have no knob to drop
on), so a drop on a knob is never refused for being a knob.

## Hover

`mouseMove` resolves the cable under the cursor and stores only its `CableId`. The canvas repaints
**only when the hovered cable changes**, never on every mouse move. Hovered cables are drawn
brighter and one pixel wider by `AppLookAndFeel::drawConnectionWire`'s existing `hovered` parameter,
and the cursor becomes a pointing hand.

This does not violate the no-continuous-repaint rule: `GraphEditor` already runs a 30 Hz timer
calling `content.repaint()` for the wire-flow animation, so a hover change only marks the next frame
dirty rather than adding a new repaint source.

Only the `CableId` is retained between frames. Geometry is rebuilt each paint anyway, and holding a
stale `VisibleCable` across a graph edit would dangle conceptually — ports move, nodes disappear.

**Knob correlation.** Hovering a cable that `landsOnKnob` also sets
`GraphEditor::setHoveredModTarget` to its destination — `ModuleComponent`'s ring paint reads it back
and highlights that knob's ring. The same state runs the other way: hovering the knob itself (its
`CardKnobSlider`'s `onHoverChanged`) sets the same target, which the cable's own hover treatment
checks. Only the cable under the pointer is drawn hovered: of several cables into one knob, hovering one lights that
cable and the knob's ring, not its siblings (the knob's own hover lights every cable into it). See [modulation rings on knobs](../modules/modulation.md#modulation-rings-on-knobs) for the
ring-side treatment and the hover chip.

### Cable scope

Resting the pointer on a cable for 350 ms fades in a small box beside it (`CableScopePopup`, 168 x 84 px, in the
editor's space so the zoom never scales it) with the source's name and a live waveform of what **that cable** carries:
its own output channel, never the source card's one scope feed, which for a Math or a Comparator shows another output.
A modulation cable is read after its attenuverter, so the picture is the modulation that arrives. The waveform is the
card scope's own component (`ScopeComponent`) on the engine's one [cable probe](../architecture/audio-engine.md#cable-probe).

- **Which cable.** `CableScopeController` (owned by `CanvasMemo`, stepped by the editor's 30 Hz tick, no timer of its own)
  takes the cable the [port connections panel](#port-connections-panel) highlights, else the hovered one. The panel's
  highlight follows the row that holds the keyboard focus (its remove button, or a modulation row's amount), so that is
  the keyboard path. The box then stands beside the nearest spot to the wire's middle that is in view and not behind the
  panel; a wire wholly behind the panel puts it past the panel's edge, where the caption says which cable it is.
- **What it shows.** An audio cable (`VisibleCable::signal`) shows the last 1,024 samples; every other signal shows the
  last 2 seconds, so an LFO has a shape (the box opens mostly empty and fills over those 2 seconds). A MIDI cable shows nothing.
- **A cable that carries several channels** (a poly bus, a summed voice fan, a joined stereo pair) shows one channel at a
  time: it starts on the first, stays while that one sounds and, once it has been silent for 50 ms, moves to the
  loudest. The picture is always a signal that exists, and a note on voice 5 or a sound panned hard right still draws.
- **When it goes.** The pointer leaving the cable, a press on the canvas (a pan, a drag, a menu), a pan or zoom, an open
  menu or dialog, the cable or its module going. After a press, pan or zoom it waits for the next mouse move, since the
  pointer may stand on another cable by then.
- **Tooltips.** Over a cable with a scope the canvas' general hint gives way (it would lie over the box). A poly badge
  or curve chip keeps its own tooltip, and the scope stays away there.
- **The box never takes the mouse**, or the canvas would see the pointer leave the cable and hide it again.
- **Cost.** Nothing runs while no cable is looked at: the scope's 60 Hz timer lives only while the box is visible, and
  the probe is aimed one tick after the pointer comes to rest, so a sweep over many cables aims at none.

## Shaped outputs

An output jack whose modulation cables have a bent response curve wears a thin ring round its dot (radius 7.5 px,
stroke 1.6 px, the theme's text colour): the ring says "something leaving here is shaped" without a cable chip. It
shows on every card type with modulation outputs, in every theme.

- **What bends it.** Any `AttenuverterChain` cable from that output whose curve is not straight (read with
  `ModCurveEditTarget`), or, on a Macros card, that knob's own curve (`getMacroCurve(index)`). Direct CV and poly-bus
  cables have no curve and never count. A folded macro and a custom card face have no ring.
- **Counting is the editor's, not the card's.** `shaped_outputs::tick` (`GraphEditorShapedOutputs.cpp`) runs on the
  editor's 30 Hz tick, counts the bent cables per card and output jack from the memoised cable list, and hands each
  card its counts (`ModuleComponent::setShapedOutputs`); a card repaints only when its own count changed. A card's
  paint never calls `buildVisibleCables()`.
- **Motion.** Each ring is a `FadeAmount` (160 ms in, 110 ms out, 80 ms under Reduce Motion, none under Animations
  Off) painted in the card's live layer over its picture, so a frame re-rasters nothing (`ShapedOutputRing`,
  `ModuleComponentShapedRing.cpp`).
- **Hover.** The jack's tip reads "1 shaped cable" or "<n> shaped cables" (cables, not channels); with only the Macros
  knob's own curve bent it reads "Curve on all cables".
- **Preference.** "Show shaped outputs" (Preferences > Canvas, key `showShapedOutputs`, default on; also in the command
  palette). Off shows no ring. With it on, a Macros knob's own curve is also set and shown as the first row, "All
  cables", of that output's jack panel ([below](#port-connections-panel)).
- **Test mode.** Each card's `getState` has `shapedCables`, `shapedKnobs`, `ringAlpha` (the strongest ring, 3 decimals)
  and `rings` (`channel:alpha`). Guards: `ShapedOutputRingTests`, scenario `shaped-output-ring.yaml`.

## Port connections panel

A plain click on any jack (audio, CV or MIDI; a regular module, a macro boundary port node, Track In, Audio Output) opens a
small panel in a window beside the jack that lists what the jack is wired to. A port dot on a **collapsed macro card**
does the same (see below).
It is built from the [mod dot menu](../modules/modulation.md#the-mod-dot-menu)'s parts: the same window (`ModDotPanelFrame`
through the shared `launchInFrame`, which grows out of the jack and shrinks back, closes on a click outside or Esc), width
(`ModDotPage::kWidth`), palette, row look and remove button.

- **All cables row (Macros outputs only).** On the output jack of a Macros card the first row is "All cables" with the
  knob's own curve chip (`PortAllCablesRow`, the same `ModCurveChip` the cable rows use): it opens the curve box on
  that knob's curve, one undo step per gesture, and the curve bends every cable from the jack ahead of each cable's own.
  No other jack has it.
- **Keyboard.** A jack is a Tab stop; Return opens its panel, which takes the keys, and Esc closes it and returns the
  keys to the jack ([accessibility](../development/accessibility.md)).
- **One row per connection.** A collapsed stereo pair keeps a raw edge per leg (or a mono source feeds both legs), which
  the canvas draws as separate cables landing on one jack. `listPortConnections` merges cables with the same far module,
  far jack, signal and kind into one row (`PortConnection::group` keeps every cable), so the list shows the Filter once;
  removing the row removes all of them as one undo step (`GraphEditor::disconnectCable`'s second argument). The canvas
  still draws every cable. Test: `PortPanelStereoPairRowsTests.cpp`.
- **Row names.** A row reads "<card title> . <jack>", or "<card title> . <knob>" for a cable that lands on a knob. A
  modulated plugin parameter (it has a modulation slot, no knob target and no named jack) reads exactly as the Mod
  Matrix names it, "<card title> - <parameter>" (`hostedSlotLabel`, the one rule both lists call), never "In 18".
  Test: `HostedPluginCardModTests.cpp` (every row against the Mod Matrix).
- **Click.** A left press and release under 3 px apart that is the first click of its run. A drag from the jack still
  makes a cable and opens nothing; the right-click menu is unchanged. A second click on the same jack closes the panel.
- **Double-click.** With *Double-click port to disconnect* on, a jack with exactly one cable waits one double-click
  interval before opening, so the double-click that disconnects it never flashes the panel. A jack with none or several
  cables opens at once, and a double-click on one with several keeps the panel and disconnects nothing. The knob-bound
  CV jack's double-click is the mod dot's and is unchanged. A double-click on a modulation cable's middle removes that
  chain through `ModDotController::removeChain`, the app window's one removal, so it asks what the mod dot's Remove asks
  when it would delete an LFO. (Disconnect Cable and the port panel's row still cut the chain without asking.)
- **Collapsed macro cards.** A plain click on a port dot of a collapsed macro card (`MacroCardComponent::mouseUp`) opens
  the same panel for that port's node, anchored on the dot, listing the cables drawn to the card: an inlet's outside
  cables (its input jack), an outlet's cables out of the card. The title is the port's own name. The card's port node has
  no visible module card, so the controller takes a `PortRef` plus an anchor rectangle
  (`PortPanelController::jackReleased(anchor, area, ref, e)`, `open(anchor, area, ref)`); every other rule is the jack's. `ModuleComponent::mouseUp` (and `MacroCardComponent::mouseUp` for a collapsed card's port dot) hands a jack release to `GraphEditor::getPortPanel()`, and the double-click branch asks it first (a jack with several cables keeps the panel); no card opens its own popup. The panel's row motion is `ExitEnterRowSlots`, shared with the mod dot's rows.
  Hovering a dot draws a ring, not a delete: the press no longer deletes. The '+', '-', the chevron and a shift/cmd click
  keep priority over the click; a
  press that becomes a drag moves the card as before. With *Double-click port to disconnect* on, a double-click on a port
  dot with exactly one cable disconnects it (`MacroCardComponent::disconnectOnlyCableAt`, one undo step) and the macro
  stays closed; with none or several cables, or anywhere else on the card, it still expands the macro. Either way the
  card's own panel or a deferred open is folded away first. Remove, Disconnect all, Add destination
  and Pick on canvas behave as for any jack; the Add destination preview starts at the card's dot, and the cable
  highlight matches the cables drawn to the card by id.
- **Content.** The title reads "Module · port (N connections)" ("1 connection", "No connections yet"). One row per
  cable: a swatch in the cable's colour (`GraphEditor::colourForCable`), "other module · other port" and a remove button.
  A macro port reads as its own name; a cable landing on a knob names the knob's parameter. "Disconnect all" shows at
  two or more as one icon-only button at the right end of the title row (a 24 px `ModDotLinkButton::IconOnly` with the coloured
  unlink glyph, `ModDotGlyph::Unlink`), centred in the row and aligned with the rows' remove column; there is no footer
  row. Its name and tooltip are "Disconnect all connections", it is a focus stop with the accent focus ring, and it fades
  in and out with the rows (instant under Reduce Motion). The mod dot's sources panel has the same button in its title row. On a macro's port (a collapsed card's dot or an expanded macro's boundary port node) a **Delete port**
  link (tooltip "Delete this macro port") sits under the other buttons. The rows come from `listPortConnections`, a filter over `buildVisibleCables()` by the jack's visible index
  (a cable names raw channels, the card and the labels speak in visible jacks), never from graph edges. Zero and one
  connection still show the panel; with none, "Add destination" is its main action.
- **Modulation rows.** A cable that is a modulation (an attenuverter chain, `PortConnection::isModulation()`) is not a plain
  row: it is the mod dot sources panel's own row, `ModDotSourceRow`, embedded in `PortConnectionRow`. Rows are told apart
  per cable, never per module type, so a jack that carries both (an Oscillator's output into an audio input and onto a
  knob) lists its audio cables as plain rows and its modulations as mod rows, side by side. The panel is
  `PortConnectionsPanel::kWidth` (336 px) wide, 24 px wider than the knob's panel, so a mod row is one 30 px line
  (`PortConnectionRow::kHeight`, `ModDotSourceRow::Look{kHeight, kElasticName, timeline}`): the swatch, the name (elastic,
  up to `ModDotSourceRow::kNameMax` = 90 px, less what the fader needs), the amount bar (`kMinBar` = 48 px minimum, with
  the scroll bar's 10 px in), the
  typed percent (click it or press Return), the curve chip, **show in timeline** and the remove button. Plain rows are the
  same 30 px. It
  shows from a destination jack (the far end is the modulator) and from a source jack such as an LFO's output (the far
  end is the knob or jack it drives). `listPortConnections` fills each modulation's `attenuverterId`, its `modSource`
  and the knob it lands on (`modCard`, `modChannel`, macro ports looked through) from `knobModChains`, the list the
  knob's panel filters (one read per listing, the editor's cache first). Every control is wired by
  `wireModSourceRow` (`ModDot/ModSourceRowWiring.cpp`), the one wiring the sources panel uses too, so the two cannot
  drift: a drag of the bar is one undo step (`beginModAmountGesture` / `commitModAmountGesture`), a typed value is one
  step (`applyModAmount`), the chip opens the same curve editor (`wireModCurveChip`) and show in timeline is
  `ModDotController::revealSource` for that knob, the same call as the mod dot panel's (hidden when no routing names a
  knob). Its name and tooltip are "Show <far end> in timeline". Rows of both heights move through the shared row motion
  (`ExitEnterRowSlots` with a height per row): every row is `PortConnectionRow::kHeight` and a removed one shrinks from it; Cmd+Z grows it back.
  Audio, MIDI and plain CV rows are unchanged. Keys: Tab walks remove, bar, percent, chip and show in timeline in each
  mod row, left to right (`ModDotSourceRow` sets an explicit focus order, since sorting by top edge would visit the
  tall timeline button before the fader; the knob's rows read the same way); Up and Down move between rows.
  **Names.** `PortConnection::label` is what a row shows and `fullLabel` is always "<module> . <port>". The rule: the
  module is dropped only where it names the panel's own card (an LFO modulating one of its own knobs reads "Rate"); on
  another card's name `label` keeps its module, so the row reads in full whenever it fits. A name too wide for its area first gives up its module and shows only the port (`ModDotSourceRow::shownName`: "Pad 2
  level", since the port tells two rows of one module apart), then is elided with an ellipsis if still too wide; and the name area
  (`ModDotSourceRow::nameArea()`, a plain row's whole row) carries the full name as its tooltip, title and the remove
  button's name, on both this panel and the knob's panel (`KnobModSource::fullName`, `spokenName()`).
  Tests: `PortPanelModControlsTests.cpp`. Its `EverySurfaceThatListsAModulationOffersAmountPercentAndCurve` lists every
  surface that shows a modulation (the knob's sources panel and the port panel from either end; a new surface that
  lists modulations is one more entry there). Its output-row tests cover an LFO on two knobs, an Oscillator used as
  audio and as a mod source, the drag, the chip, the reveal against the mod dot panel's, the Tab order and the
  undo. FRO1665 / FRO1676 add a long-name case (elided text, tooltip, title), the panel height at 1, 8 and 32 rows under
  a cap, and the one-line row fit (no overlap, nothing clipped, bar >= 48 px) in every built-in theme.
- **Edits.** Remove is `GraphEditor::disconnectCable` (one undo step, the cable retracts; an attenuverter chain goes
  through `removeModulationChain`), "Disconnect all" is `GraphEditor::disconnectPort` (one undo step), "Delete port" is
  `MacroGroupController::deleteMacroPortManually` (one undo step, the cables retract; the node is gone, so the panel
  closes). The panel follows
  the graph on the editor's 30 Hz tick, so an undo brings a row back. Removing the last connection keeps the panel open.
- **Canvas highlight.** Hovering a row, or keyboard-focusing its remove button, draws that cable as hovered and dims
  every other cable to 35%, wire, glow, casing, travelling dots and knob landing dot alike (`PortPanelController::highlightedCable`, read by the canvas cable paint); it clears when the
  pointer or focus leaves the row, the row goes, or the panel closes.
- **Add destination.** Under the rows sits a split button in the mod dot's look
  (`SplitButton`): **Add destination** and **Pick on canvas**. Add destination swaps the list for a search page in the
  same panel, a cross-fade (the list's alpha 1 to 0, the page's 0 to 1) while the panel's height settles to the
  page's: 160 ms ease-out going in, 110 ms ease-in coming back; under Reduce Motion an 80 ms fade with the height
  changing at once. Focus lands in the search field. A **Back** link, Esc (after the search is cleared) or a pick
  returns to the list. The search page (`PortTargetSearchPage`, modelled on the mod dot's Add source list) lists what
  the jack could be cabled to with the cable drop's rules: an output lists input jacks and an input lists output
  jacks of other modules (never its own), MIDI only with MIDI. A target already wired to the jack is greyed with
  "Connected" and is not pickable. A jack that is an audio or CV output also lists the other modules' knobs
  ("Filter 1 · Cutoff", from `getModulationTargets()`; a knob already modulated by it shows "Connected"). Modules are
  ordered nearest this jack's card first (canvas distance, title breaking a tie); a module with exactly one target is
  ONE row "Module · port", one with several is a foldable group with its targets underneath. Typing uses the
  [shared search](chrome.md#shared-search) (matched letters highlighted, aliases searched but not painted) and adds
  "New <module>" rows (the New tag) for authorable module types with a compatible jack, once per class. Down from the
  field enters the rows, Up/Down walk them, Return with nothing focused picks the best match (lowest `searchScore`,
  existing targets before New rows), Esc clears the query and then goes back. Hovering or focusing a row previews a
  dashed cable from the jack to its target on the canvas (`PortPanelController::setPreview`, painted over the cables;
  it clears when the pointer or focus leaves, or the panel closes).
- **Picking.** A pick is one undo step and goes through `PortConnector` (`Source/UI/Graph/PortPanel/`), a friend of
  `GraphEditor`: a jack uses `connectJacks`, the **same function the cable drag's drop calls**, so a poly fan, MIDI, a
  mono CV jack through its attenuverter, the macro-boundary auto ports and a Track In's auto channel behave exactly
  as dropping a cable there would; a knob uses `GraphEditor::connectModulationSource` at the mod dot's new-source
  depth; a "New <module>" row creates the module beside this jack's card (right of an output, left of an input; it
  joins this card's macro) and cables its first compatible jack, all in the same undo step. The new cable grows out of
  its source jack (the [cable grow-back](animation.md#motion-rules) armed after the connect), the panel swaps back to
  the list and the new row grows in.
- **Pick on canvas.** The next press on the canvas connects a knob, a jack or a whole module to this jack
  ([picking on the canvas](#picking-on-the-canvas)). The panel stays open, the list shows the new row selected and in
  view.
- **Keyboard.** Tab visits each row's remove button, the two halves of the split button (Left/Right hop between
  them), then "Disconnect all" and "Delete port" (Up/Down move between them), Return/Space press, Esc steps back (a row's curve box, the choice
  list, stop picking, clear the search, return to the list, close). Every control has a name and a tooltip.

Code: `Source/UI/Graph/PortPanel/` (`PortPanelController`, `PortConnectionsPanel`, `PortConnectionRow`,
`PortConnectionList`, `PortTargetList`, `PortTargetSearchPage`, `PortConnector`, `PortModuleMatch`, `CableCardDrop`),
with the pick's pointer label, choice list and veil in `Source/UI/Graph/CanvasPick/`; the card hands a jack release and a jack double-click to the controller from
`ModuleComponentInteraction.cpp`. Motion: [animation](animation.md#motion-rules) (Port connections panel row).

## Connecting to a whole module

A press on a module's body while picking, and a new cable let go on a card's body, both mean "connect to this module".
`matchModule` (`PortModuleMatch.h`) gives the one answer for both, and for the words at the pointer:

- Jacks match by `PortRole`: audio to audio and never to a sidechain, modulation CV to modulation CV, pitch to pitch,
  gate to gate, MIDI to MIDI. Exactly one free match connects at once.
- Anything else the jack may reach (no match, several, or the match is already fed) opens a small list at the pointer
  (`PickChoiceList`): the module's jacks in card order, the connected ones greyed with "Connected". An output is never
  taken, so a module's outputs all stay free when an input picks among them.
- From an input jack the same rule chooses among the module's outputs.

A jack or knob under the pointer always wins over the body. A plugin's card has no fixed list: for an output it opens the
plugin's parameter search, as a cable let go there does.

In the list Up, Down, Home and End move, Return or Space connects, Esc or a press outside closes it with nothing
changed; the arrows never reach the canvas. Each connection is one undo step.

**A cable let go on a card.** `CableCardDrop` (owned by `PortPanelController`) answers a drag from a jack: while the cable is
over a card's body a label names what a release would do, and the release connects or opens the list. It stays out of the
way for a cable picked up from a fed input, a release on the source's own card, a folded macro's card (which has
[its own answer](../macros/ports.md#a-cable-hovering-a-folded-card)), a refused jack, Esc and a loading project.

## Picking on the canvas

"Pick on canvas" in this panel and in the [knob's panel](../modules/modulation.md#the-mod-dot-menu) is one layer,
`ModDotCanvasPicker`. The owner judges each thing under the pointer (`Rules::judge`: can it be picked, and what the label
says) and does the edit; the marks, the label and the press all come from that one answer.

| Under the pointer | A press does | The label |
|---|---|---|
| A knob (from an output) | modulates it at +25 percent | "Modulate Cutoff, +25%" |
| A jack | a plain cable | "Connect to Key, full level" |
| A module, one clear jack | connects that jack | "Connect Noise to Audio" |
| A module that leaves a choice | opens the list | "Connect to Compressor" |
| Something already connected | nothing, picking goes on | "Connected" |
| Anything else | nothing, picking goes on | "Nothing to connect to here" |

- **Look.** What can be picked wears a thin accent outline and the rest of the cards fade back. The card under the
  pointer is outlined in full with each jack and knob that can be picked marked.
- **Under the panel.** While picking, the panel's window fades back and passes the pointer through (`PickThroughVeil`), so
  what it covers can be picked too; only its own Pick button stays a button. No tooltip comes up meanwhile (`HoverTipBlock`): the label is the one
  readout, and juce would leave the button's tip up once the pointer is over another window.
- **Ending.** One pick ends it. So do Esc (after an open list), the button again and the canvas being rebuilt. The
  wheel still scrolls the canvas. The press that made the pick never closes the panel: `ModDotPanelFrame` ignores a press
  that landed on the layer.
- **Keyboard.** Add destination and Add source list the same targets.

## Dropping a cable on empty canvas

A new cable released over nothing opens a short menu at the pointer: up to six likely modules, each row written
`<module>: <jack>` (an Envelope's output offers `VCA: CV`, `Filter: Cutoff`, `Oscillator: Level`, `Filter: Resonance`).
An output offers destinations, an input offers sources, a MIDI jack offers MIDI modules. Picking a row adds the module at
the drop point (its near edge there) and cables that named jack, as one undo step; a drop inside an expanded macro's
border puts it in that macro. The card grows in, then its cable.

The menu does not open when the cable landed on a card (which means [that module](#connecting-to-a-whole-module)) or knob, was refused, was cancelled with Esc, was released outside
the canvas or over a toolbar or the minimap, when the drag picked up a cable already in an input, or while a project
loads. Esc or a press outside closes it and nothing changes.

Code: `GraphEditorCableDropMenu.cpp` (the rows, `cableDropSuggestions`, and when the menu opens) and
`PortConnector::addModuleAndConnect` (the pick, shared with the port panel's "New <module>" rows). A new row is one
entry in the table; `EveryCableDropRowNamesARealJackOfItsModule` fails on a module or jack name that does not exist.

## Per-note Pitch cable

A module whose notes each have a place of their own (a Custom Filter's [shapes](../modules/custom-filter.md#per-note-cursors),
any module's [snapshots](../modules/snapshots.md#notes-that-move-the-ring)) needs each voice's pitch. Picking the mode
cables the module's Pitch input itself, in the mode's own undo step (`PortConnector::connectNotePitch`, reached by the
card through `notePitchHooks`). The source is `voicePitchSource`: what plays the chain that feeds the module, else what
its Gate cables come from (an ADSR, a VCA), else, for a Noise, which has nothing upstream, the same from the modules it
feeds.

A cable drop can do it too. `PortConnector::connectJacks` notes which modules wait for a Pitch cable and have no source
before the drop; if the new cable gives one of them a source, its Pitch input is cabled through `GraphEditor::connectPorts`
inside the same `ScopedUndoGroup`, so one undo takes both back. It runs only on that before/after change, never when a
project loads (load does not go through `connectJacks`) and never for a source that was already there, so a Pitch cable the
user deleted is not brought back. Code: `PortConnectorNotePitch.cpp`.

## Right-click menu

Right-clicking a cable opens a menu with **Disconnect Cable** and, on a mono modulation cable, **Edit curve...** (see [the modulation curve](../modules/modulation.md#the-modulation-curve); built by `GraphEditorCableMenu.cpp`, poly bus cables get no item). With the preference Show curves on cables on, a 26 x 18 chip sits beside each attenuverter cable's midpoint knob (`GraphEditorCableCurveChips.cpp`); a press on it opens the box and never starts a knob drag. `cable_curve_chips::layout` places every chip at once: right of its own knob, or, where that spot is on another cable's knob grab area (15 px) or another chip, the nearest free spot beside its own knob (left, above, below, then stepped away), so cables that share a source or a target (an LFO into Cutoff, Resonance and Drive) each show a chip that can be seen and pressed. The paint, the hit test, the tooltip and the morph repaint all read that one layout. It is mouse only. Before this the only way to remove a
connection was to right-click one of its *ports*, which is not where users aim.

`GraphEditor::disconnectCable()` removes every graph edge behind the cable as **one** undoable
action — the whole attenuverter chain via `AudioEngine::removeModRouting()`, or all `voiceCount`
parallel edges of a poly bus. One visible wire, one undo step.

## Colour resolution

Wires are coloured through a single resolver, `synth::ui::resolveCableColour()` in
`Source/UI/Graph/CableColour.h`. Nothing in the paint path picks a wire colour directly:
`GraphEditor::colourForCable()` is the only caller, and the Appearance settings swatches resolve
through the same function, so a swatch can never show a colour the canvas does not actually use.
`GraphEditor` renders whatever mode and overrides it is handed via `setCableColourMode()` /
`setCableColourOverrides()`; it never reads `ApplicationProperties` itself.

| Mode | Persisted id | Behaviour |
|---|---|---|
| **By signal type** (default) | `signalType` | Colour encodes what the cable carries: Audio, MIDI, Mod CV, Poly Bus, Pitch, Gate. Preserves signal semantics — a gate fan reads differently from a pitch fan at a glance. |
| **By source module** | `sourceCategory` | Colour follows the module the cable leaves from, grouped into the eight `cableCategory` buckets. |

The mode is a canvas-wide setting under **Settings -> Appearance -> Cables**, persisted as
`cableColour.mode`.

**Why colouring by source is per category, not per module type.** 22 module types would mean 22
colour pickers, which nobody configures, and a newly added module would render uncoloured until
someone updated a table. With categories, a new module inherits its group's colour for free. The
eight category ids and their default colours are in [theming](theming.md#cablecategory).

In the default *By signal type* mode each routing maps to one colour token: `AttenuverterChain` and
mono `DirectCV` to `modWire`; `PolyBus` to `polyBusWire`; port role `Pitch` to `pitchWire`; role
`Gate` to `gateWire`. **Role wins over kind**, so a poly *pitch* fan is pitch-coloured, not
poly-bus-coloured. Plain audio edges use `audioWire` and MIDI edges `midiWire`.

### A cable into a port carries its source's signal

A macro's boundary port (Macro In / Macro Out) is a pass-through whose jacks have the Audio role, so a plain edge
into one says nothing about what it carries. `plainCableSignal()` (`Source/UI/Graph/GraphEditor/BoundaryCableSignal.h`)
follows the edge back through any chain of ports to the module that produces it: a ModCV output (a Macros knob, an
LFO, an envelope) draws the leg into the port with `modWire`, the same colour as the leg inside the track that lands
on the knob. Anything else stays `audioWire`. Before this, a Macros output cabled onto an Oscillator track's knob drew
its outside leg white.

The leg inside the track lands on the knob's own raw channel because `resolvePolyLink` only ever sees one head per
jack: a module must not let an unused raw channel head a jack that a real target already heads (the mono
Oscillator's raw 7-12 once did, and a cable from a Macro In's audio-role jack picked the empty channel over Glide).
Guard: `MacroPortCable.ACableFromAnyKindOfJackOntoAKnobsJackReachesThatKnobsOwnChannel`
(`Tests/UI/Graph/GraphEditor/GraphEditorPolyLinkTests.cpp`), every module type, mono and poly.

## Every built-in theme must set every wire token

Every built-in theme (`Source/UI/Theme/BuiltInThemes.cpp`, and by extension any future
theme-construction helper) MUST explicitly set all six wire tokens (`audioWire`, `midiWire`,
`modWire`, `pitchWire`, `gateWire`, `polyBusWire`) and the full 8-entry `cableCategory` array.

**A field the constructor does not set silently falls back to `Theme.h`'s Obsidian (dark)
defaults** — exactly the bug that shipped in `makeDaylight()`: it set every wire token except
`midiWire` and never set `cableCategory`, so both fell back to Obsidian's dark-tuned values, giving
a lavender MIDI wire that washes out on Daylight's near-white background. Guarded by
`Tests/UI/Graph/CableColourTests.cpp`'s
`EveryBuiltInThemeWireIsLegibleAgainstItsOwnCanvas` (a WCAG contrast floor against both `bg1` and
`surface`, for every built-in theme) and `DaylightMidiAndCategoryColoursAreFixedNotInherited`.

## Activity and hover treatment is theme-polarity aware

The core stroke's activity and hover treatment lives in `synth::ui::wireCoreColour`
(`Source/UI/Graph/CableColour.h`), called from `AppLookAndFeel::drawConnectionWire` — **never inline
a brightness ramp at a paint site**.

Dark themes keep the idle-dim law: 50% brightness at idle, the token colour at full activity, hover
is `brighter(0.3)`. Light themes draw an idle wire at its exact token colour and mark activity by
darkening a touch, hover is `darker(0.3)`.

**Why the two differ.** The dark-theme dim law darkened every hue toward black on a light canvas —
indigo read navy, violet read near-black — destroying the palette's identity. Pinned by
`LightThemeIdleWireKeepsTokenColourIdentity`, `DarkThemeIdleWireStillDimsTowardCanvas` and
`HoverEmphasisFollowsThemePolarity` in `Tests/UI/Graph/CableColourTests.cpp`.

A bypassed modulation cable is drawn at 30% alpha: `resolveCableColour()` applies
`kBypassedCableAlpha` (0.3) after mode and overrides. `resolveCableBaseColour()` is the same
resolution *without* the bypass alpha — that is what the settings swatches render, so a pinned colour
is shown at full strength.

## User overrides

Theme tokens supply the defaults; the settings panel writes a **sparse override layer** on top — the
same relationship a code editor has between a colour theme and its colour customisations.

- An **unset** override means "follow the theme", so a theme switch moves any colour the user has
  not explicitly pinned.
- Clicking a swatch pins it (`cableColour.signal.<id>` / `cableColour.category.<id>`, stored as
  `#AARRGGBB`). Pinned swatches are drawn with a brighter ring.
- Right-clicking a swatch, or **Reset Cable Colours**, *removes* the key rather than writing the
  theme's current value in — that is what lets it follow the theme again.

Overrides are stored **globally, not per theme**. Someone who picks green cables wants green cables,
not green-until-the-theme-changes; Reset covers the case where a pinned colour clashes with a newly
selected theme.

`MainComponent::initialiseCommon()` restores the mode and overrides at launch. This matters:
`AppearanceSettingsTab` is built lazily when the Settings window opens, so leaving the restore to the
tab would mean the canvas ignored the user's saved colours until they went looking for them.
