# Timeline View State

`Source/UI/Timeline/TimelineViewState.h` (`synth::ui::TimelineViewState`) is the single pure,
headless-testable beat↔pixel mapping shared by every consumer of the timeline panel, plus the snap
division that decides where an edit lands. This doc also covers the lanes grid painted from it and
every wheel, pinch and keyboard gesture that moves it.

The panel shell is [timeline](timeline.md); the strip the mapping is drawn into is
[ruler](ruler.md). The piano roll has its own horizontal mapping and shares only the snap division
— see [piano-roll](piano-roll.md#horizontal-mapping).

## Beat and pixel mapping

No JUCE dependency; `TimelinePanelComponent` owns the one instance and exposes it via
`getViewState()`:

- `pixelsPerBeat` — zoom, clamped to `[kMinPixelsPerBeat = 1.5, maxPixelsPerBeat]`. `maxPixelsPerBeat` is each view's
  own and defaults to `kMaxPixelsPerBeat = 512` (the piano roll and drum machine keep it). The timeline raises it on
  every zoom to 8 px per audio sample (`timelineMaxPixelsPerBeat()`, `TimelineZoomDepth.h`, read through the
  `TempoMap` seam), so single samples show. Anything wider than the view is painted clipped to it
  (`paintableRect()`): a clip can be hundreds of millions of pixels wide at that depth.
- `firstVisibleBeat` — horizontal scroll, clamped `>= 0`
- `beatToX()` / `xToBeat()`
- `zoomAroundX(factor, anchorX)` — keeps the beat under `anchorX` fixed on screen, clamps
  preserved. The anchor invariant yields to the `firstVisibleBeat >= 0` clamp at extreme zoom-out;
  the comment on the function states which one wins.
- `scrollBeats(delta)`
- `snapBeat(beat, beatsPerBar)`
- `trackScrollY` — vertical scroll of the track rows, shared with the header column
- `rowHeightScale` — vertical zoom, within `[0.5, 3.0]`; zooming also resets every track's own height, so all tracks end up equal ([`tracks.md`](tracks.md#one-tracks-height))

## Snap divisions

`TimelineViewState::Snap` is `Off, Bar, Whole, Half, Quarter, Eighth, Sixteenth, ThirtySecond,
SixtyFourth, HundredTwentyEighth`. Every non-`Bar`, non-`Off` value is a **note value** (a fraction
of a whole note), the DAW-conventional reading of the grid selector: `Whole` (combo label `"1"`) =
4 beats — a full 4/4 bar, `Half` = 2, `Quarter` (label `"1/4"`, the default) = 1 beat, `Eighth` =
0.5, `Sixteenth` = 0.25, then `"1/32"` = 0.125, `"1/64"` = 0.0625 and `"1/128"` = 0.03125. `Bar`
snaps to multiples of `beatsPerBar` (`tsNum * 4 / tsDen` off the transport's time signature — the
same formula `TransportService::getPosition()` uses). Ties round up, toward +infinity; beats are
never negative in practice.

**Why the three finest values sit at the end of the enum rather than in note-value order.** The
enum's int is persisted, so inserting in order would silently reinterpret every saved grid choice.

On top of the division sits a master switch, `TimelineViewState::snapEnabled` — the panel's `Snap`
button and the panel-wide **`J`** key toggle it. `J` is Cubase's snap key; `Q` is Cubase's
*quantise*, which is what the roll uses it for, so one letter never means two verbs depending on
which timeline surface has focus.

The snap choice lives in a `juce::ComboBox` docked in the transport bar's right-hand side, whose
items are `Off`, `Bar`, and then `1`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/64`, `1/128`
(`synth::ui::TimelineTransportBar` fills the rest of that strip, left-aligned — see
[transport](transport.md#layout-and-glyphs)). It persists under the `"timelineSnap"` int key, plus
`"timelineSnapEnabled"` for the switch, in `juce::ApplicationProperties`, set via
`TimelinePanelComponent::setApplicationProperties()` — a non-owning pointer setter, the same shape
as `AIChatComponent::setAccountService()`.

## Snap is magnetism, not visibility

**The switch governs MAGNETISM, not the grid.** `divisionBeats()` — what every magnetic edit reads
— returns 0.0 while the switch is off; `divisionBeatsRaw()` keeps returning the chosen division,
and **every grid PAINT site reads the raw one**.

**Why.** Turning snap off must not change which lines are drawn: it stops edits being pulled onto
the division, and a ruler that dropped its subdivision lines at the same moment would leave the
user eyeballing positions against nothing — exactly when free-hand editing needs the grid most. The
lanes-grid painter (`TimelinePanelComponent::paint()`) and the piano roll's gridlines both take
`divisionBeatsRaw()`; `TimelineClipLaneArea::floorSnappedBeatAt` / `ceilSnappedBeatAt` /
`minDrawLengthBeats` take `divisionBeats()`, because those ARE the magnetism.
`TimelinePanelGridDrawingTest.SnapOffKeepsTheSubdivisionLinesDrawn` pins the split. Picking a
division from the combo flips the switch back on.

## The lanes grid

`TimelinePanelComponent::paint()` draws the same bar/beat/subdivision hierarchy the ruler draws,
directly into the lanes region below it, from the shared three-level policy in
`Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h` (`GridLineLevel::{Subdivision,
Beat, Bar}`, `gridLineColourFor` / `gridLevelIsReadable`). `PianoRollComponent` paints its own grid
from the SAME policy ([piano-roll](piano-roll.md#gridlines)), so the two surfaces can never drift
apart in what is visible at a given zoom.

Per-level alpha is monotonic (`Subdivision` 0.28, `Beat` 0.50, `Bar` 0.85) and each line is lifted
halfway (`kGridLineContrastMix = 0.5`) from the theme's `border` token toward the background's
CONTRASTING colour (`background.contrasting(1.0f)` — black or white) before that alpha is applied.

**Why the contrast mix.** Raising alpha alone cannot fix a dark theme, where `border` is already
only a shade or two off `bg0`, so even alpha 1.0 reads as barely-there. Mixing toward the
contrasting extreme is what makes the line a LINE while keeping the theme's own hue in it, with no
new token to re-skin.

A whole level is DROPPED rather than drawn as a wall of touching pixels once its spacing falls
under `kMinGridLinePixels = 3.0` px (`gridLevelIsReadable`) — the same "no grid is better than a
smear" call the ruler's adaptive density makes, and Cubase's own rule. Beat lines gate at
`pixelsPerBeat >= 8` (`kMinBeatLinePixelsPerBeat`, `TimelinePanelLayout.cpp` — the same threshold
the ruler's beat ticks use). The subdivision level draws only when the current snap DIVISION is
finer than a beat, only when the beat level is ALSO drawn (the hierarchy stays monotonic — a
subdivision may never outlive its parent beat level, which the ~8 px/~3 px gap between the two
gates would otherwise allow), and only when it clears its own density guard.

## Wheel and trackpad bindings

`mouseWheelMove()` is implemented once, on the panel — JUCE bubbles an unhandled wheel event from
the ruler child up to it, so both regions share identical behaviour from one implementation.
The bindings follow Cubase:

| Gesture | Effect |
|---|---|
| Plain vertical wheel | Scrolls the track rows vertically (`TimelineViewState::trackScrollY`) |
| Shift+wheel, or a trackpad's own `deltaX` | Scrolls horizontally, converted to beats at the current zoom — a constant *pixel* distance per wheel unit, so the same physical gesture covers less musical time zoomed in |
| Cmd+wheel | Zooms horizontally around the cursor |
| Cmd+Shift+wheel | Zooms vertically, scaling `TimelineViewState::rowHeightScale` within `[0.5, 3.0]`, anchored so the row under the pointer stays put |
| Option + vertical wheel / two-finger scroll | Vertical zoom, the same `zoomTrackRows` path and anchor as Cmd+Shift+wheel; the trackpad's one-hand vertical zoom. An Option + sideways scroll stays a horizontal scroll. The test is `synth::ui::isOptionVerticalZoom()` (`ScrollPolicy.h`), shared with the piano roll, which answers Option + vertical wheel with pitch-row height the same way |
| Trackpad pinch (`mouseMagnify()`) | Zooms time (around the pinch x) and the track rows (around the pinch y) together by the same factor, so sizes grow and shrink as one, like the patch canvas. Option+pinch (or Shift+pinch) zooms the rows only; Cmd+pinch zooms time only. macOS reports a pinch as one scale factor with no axis, so a modifier is the only way to ask for one axis. Same mapping inside the piano roll (time and pitch rows; Shift or Option = pitch rows only, Cmd = time only) |

`rowHeightScale` multiplies the themed row height in BOTH `TimelineClipLaneArea::getRowHeight()`
and the panel's `layoutTrackHeaders()`. `trackScrollY` is shared with the header column: a
scrollbar drag on the header viewport writes the same value back via `HeaderViewport::onScrolledY`,
and `syncTrackScroll()` is the one re-sync point.

**The two zoom-decided branches read `synth::ui::dominantWheelDelta(wheel)`
(`Source/UI/Timeline/ScrollPolicy.h`), never a single axis.** macOS folds a Shift-held wheel
gesture into `deltaX` (the OS's own axis swap), so a branch that is selected by its MODIFIERS and
reads only `deltaY` — Cmd+Shift+wheel here, and its twin in the piano roll — would receive exactly
`0.0` under that fold and silently do nothing. `dominantWheelDelta` (`deltaY != 0 ? deltaY :
deltaX`) is the one-line guard both zoom branches share, verified against
`juce_MouseEvent.h`/`juce_Viewport.cpp` rather than assumed.

A plain-scroll branch, by contrast, reads the axis the gesture actually ARRIVED on
(`std::abs(deltaX) > std::abs(deltaY) ? deltaX : deltaY`): a Shift+wheel the OS left on `deltaY`
and a trackpad's own sideways `deltaX` are both still "the amount to move by", so picking the
dominant one there would be wrong.

**A mouse-wheel notch eases; a trackpad does not.** A plain-scroll event with neither `isSmooth` nor
`isInertial` (a notched wheel: one big jump per click) is not applied at once but fed to a
`synth::ui::ScrollTweenRunner` (`Source/UI/Layout/ScrollTween.h`), which eases the view origin toward
the accumulated target over ~120 ms (`easeOutCubic`, VBlank-driven). A notch that lands mid-ease adds
to the remaining distance and continues from the current position. Zoom events end the ease first, a vertical trackpad scroll takes the paced path below, and anything else that moves the view (a drag's
edge-scroll, follow-playhead) ends it too, as does hitting a clamp. A panel that is not showing
(headless tests) applies the amount immediately. Horizontal scroll repaints only the ruler and the
lanes region, never the track headers.

## Vertical scroll

A trackpad sends wheel events at its own rate (about 60 to 125 a second, unevenly), not the screen's. Each one used to move
the view, re-place the lane bodies and repaint at once, so one display frame could take three moves and the next none. Now a
trackpad's (`isSmooth` or `isInertial`) deltas, vertical and sideways, only pile up in a backlog per axis in
`synth::ui::ScrollFrameSmoother` (`Source/UI/Layout/ScrollTween.h`), reached through the panel's `WheelScrollRouter`
(`Source/UI/Layout/ScrollTween.h`, the one place a scroll surface routes a wheel event; code in
`TimelinePanelWheelScroll.cpp`). The sideways axis moves `firstVisibleBeat` and repaints the ruler and lanes once per frame, and
a move clamped at beat 0 repaints nothing. Once per VBlank frame
a share of the backlog (`1 - e^(-dt / 40 ms)`, about a third at 60 Hz) goes through `scrollTrackRows()` as one move, one
`syncTrackScroll()`, one repaint of the lanes rectangle. The step per frame stays even while the finger or the fling moves at a
steady speed; a clamp at an end drops the backlog, so a fling stops there without backing off; a reversal drops what is left of
the old direction. A zoom flushes the backlog first. A mouse notch keeps its 120 ms ease; a panel that is not showing applies at
once (tests drive the frames with `ScrollFrameSmoother::frameForTest`).

The header column and the content read one value: `trackScrollY` rounded to a whole logical pixel (`llround`) by the header
viewport and by every painter, so the two cannot shear. A move that does not change that rounding changes nothing on screen,
so it neither syncs nor repaints. Sub-logical-pixel (device-pixel) steps would need every painter to take the fractional
value; the measurement below shows no shear to fix, so they were left alone.

Measured on a 30-track panel with 4 clips per track (`TimelinePanelTrackpadScrollTests.cpp`, `FRO1778_PRINT=1` prints it; one
frame run by hand per display frame; the repaint figure is the area `syncTrackScroll()` asks for, headers and lanes):

| | Before | After |
|---|---|---|
| 60 Hz display, 125 Hz pad: view syncs in a frame | up to 3 | 1 |
| 60 Hz display, 125 Hz pad: repainted area in a frame | 1.73 million px | 0.58 million px |
| 60 Hz display, 125 Hz pad: step per frame | 8 to 12 px | 7.6 to 9.4 px |
| 120 Hz display, 60 Hz pad: step per frame | 0 to 4 px, 24 frames of 90 not moving | 1.3 to 2.3 px, none stopped |
| Header offset against content offset (device px at 2x) | equal in every frame | equal in every frame |
| Full paint of the panel (software image) | 2.1 ms | 2.2 ms |

So the stutter was the unpaced events and the repeated sync and repaint; the header snap was not a cause (both sides already
shared one rounding) and a paint of 2.1 ms is far inside a frame, so no cached image of the scrolling content was added.

Research: Cubase, Logic and Ableton apply a trackpad scroll once per display frame, pixel-aligned, with the header column and
the track list in one view (no separate header scroll). Measuring Cubase on this machine needs a run with the screen and was
not done here.

## Natural scrolling

`Settings → Preferences → "Natural scrolling"` (default ON) is the one plain-scroll preference
layered on top of the OS's own setting, and is where `ScrollPolicy.h`'s `scrollAmount(delta,
invertScroll)` matters.

**Why the OS flag is never re-read.** JUCE's wheel deltas are already OS-direction-adjusted:
`MouseWheelDetails::isReversed` only REPORTS whether the OS has "natural" scrolling on — the delta
itself is pre-flipped so `juce::Viewport` can always apply `viewPosition -= delta` and feel native
on every platform. "Natural" for every scrolling surface in this app therefore means copying that
Viewport convention, never re-reading `isReversed` to flip anything a second time.

`scrollAmount`'s `invertScroll` is the APP-LEVEL preference stacked on top:
`TimelinePanelComponent::setScrollInverted` / `PianoRollComponent::setScrollInverted`, both driven
by `MainComponent::applyNaturalScrollingPreference()`, installed as a `juce::ChangeListener` on
`appProperties.getUserSettings()` itself — a `juce::PropertiesFile` IS a `ChangeBroadcaster`, so a
settings-file write reaches both surfaces with no dedicated callback wired through the Settings
tab. One preference, not two: a user who wants the wheel flipped wants it flipped everywhere it
scrolls. It affects ONLY the timeline panel and the piano roll; the graph canvas pans rather than
scrolling and is unaffected.

The piano roll's pitch axis needs one more mapping on top of `scrollAmount` (screen-oriented: +y
means the view moves DOWN), since `firstVisiblePitch_` is the pitch at the TOP row and pitch grows
upward — a view moving down therefore DECREASES it, which is why that branch negates the result
(see [piano-roll](piano-roll.md#wheel-bindings)). The horizontal axis on both surfaces needs no
such remapping, since a view moving right IS a larger `firstVisibleBeat`.

## Zoom-scroll direction

`Settings → Preferences → "Scroll up to zoom in"` is a separate preference from Natural scrolling
(a checkbox, default ON, persisted key `zoomScrollUpZoomsIn`), **because zoom-on-wheel cares about
the FINGER rather than the content**. `ScrollPolicy.h`'s `wheelGestureIsUpward()` recovers the
physical gesture direction by XOR-ing the dominant delta's sign with `isReversed` — the one place
`isReversed` IS consulted, which a plain scroll must not do — so "scroll up enlarges" means the
same physical motion whether or not the OS has natural scrolling on.

Both editors' Cmd and Cmd+Shift wheel-zoom branches compute `zoomIn = wheelGestureIsUpward(wheel)
!= zoomScrollInverted_`, with magnitude still `|dominantWheelDelta|` through the existing
sensitivity curve. `MainComponent::applyZoomScrollPreference()` propagates over the same
settings-file `ChangeBroadcaster` path; the panel forwards both scroll preferences to its piano
roll.

## Keyboard zoom and grid commands

**Zoom** (Cmd+=/Cmd+- horizontal, Cmd+Shift+=/Cmd+Shift+- vertical) reaches the SAME
`zoomTimelineHorizontal` / `zoomTimelineVertical` (panel) or `zoomHorizontal` / `zoomVertical`
(roll) entry points the wheel and pinch gestures do, anchored at the visible centre rather than a
cursor position, and is routed per focused surface by `MainComponent::resolveEditSurface()` — see
[`shortcuts.md`](../control/shortcuts.md#zoom) for the full per-surface table and the
Graph-is-horizontal-only exception.

**Zoom to fit** (`TimelineViewFit`, `UI/Timeline/TimelineViewFit.cpp`) brings a span of beats edge to edge in one
key: Z the selected clips (else the Range tool's span), Shift+Z the whole song (beat 0 to the last clip's end), Alt+Z
the loop locators, Alt+Shift+Z back to the zoom before the last fit (a second press goes forward again). Four
rebindable Timeline actions (`timelineZoomToSelection`, `timelineZoomToSong`, `timelineZoomToLoop`,
`timelineZoomPrevious`), panel-scoped, also rows in the command palette. The target comes from
`TimelineViewState::viewFitting` (a 12 px margin each side; the zoom is clamped like every zoom, so a span too short for
the ceiling is centred at it and one too long stops at the floor) and every frame lands through
`TimelineViewState::setView`, so the clamps live in one place. The view glides there over 160 ms (`easeOutCubic`, the
locate glide's time: the centre beat moves linearly and the zoom geometrically); with Reduce Motion, Animations Off
or the panel off screen it lands at once, and a wheel zoom, scroll or drag mid-glide ends it. A fit stops following the
playhead (as a manual scroll does). With nothing to fit (no clips, no selection, no loop, no earlier zoom) a toast
says what to do. With a clip editor open the keys are the editor's: the audio clip editor answers them on its own view
([its zoom and scroll](clips.md#the-audio-clip-editor)); the piano roll has no fit verbs yet. Tests:
`TimelinePanelZoomFitTests.cpp`.

**The grid division** is likewise reachable from the keyboard, alongside the snap combo:
Ctrl+Shift+1..8 set it outright (`TimelinePanelComponent::setSnapValue`, `1/1` through `1/128`), and
Ctrl+Shift+Left/Right step it by one (`cycleSnapValue`), clamped coarsest↔finest and never wrapped
— holding the key parks on `Bar` or `1/128` rather than surprising the user by wrapping around. The
step stays inside the current kind: from a triplet it goes to the next triplet, from a dotted value to
the next dotted one. The triplet and dotted values each have a rebindable "Set Grid to 1/8T" style
command (`snapSetEighthTriplet`, `snapSetQuarterDotted`, ...), unbound by default so no existing
chord changes.

**The Snap box is the shared [note-length menu](../layout/note-length-menu.md#the-timeline-snap)**:
it shows the full name ("1/8T"), and its popup has S / T / D letters over one row with `Off` and
`Bar` in front. `TimelineViewState::Snap` is saved as a raw int, so the 16 triplet and dotted values
were appended after `HundredTwentyEighth` (ints 10 to 25) and no older value moved; an old project
opens with the snap it saved. A triplet or dotted step is not a power of two (1/8T is a third of a
beat, 1/8D three sixteenths), so the grid maths treats a step as an exact fraction of a beat
(`TimelineViewState::exactStep`): `snapBeat` rounds to the nearest multiple, `floorToGrid` and
`ceilToGrid` land on a line a rounding error short of it, and the ruler and lanes draw each line as
`k * step` from beat 0 (the snap grid), so thirds never drift and a dotted grid does not restart at
each bar.
From `Off`, both directions re-enter at the last musical division the user actually chose. Real
Ctrl, not Cmd, even on macOS — see [`shortcuts.md`](../control/shortcuts.md#timeline) for why that is
deliberate.

Every set and cycle call is a view-state-only change (nothing on the undo stack) that goes through
`setSnapValue`, the panel's ONE writer for the shared snap value, so the combo, these commands and
the cycle keys share one persist-and-repaint path.
