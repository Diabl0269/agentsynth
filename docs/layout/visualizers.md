# In-Card Visualizers

The real-time signal displays that live inside module cards — and, in two cases, edit the signal
too. Every one of them is subject to [rendering](rendering.md): a module card is buffered to an
image, so a visualizer that repainted unconditionally would invalidate that cache on every tick. The
card geometry they sit in is [module-card](module-card.md).

## FrequencyGrid

`Source/UI/ModuleViews/FrequencyGrid.h`. Not a component — the pure log-frequency and dB coordinate
maths shared by the two frequency-domain views, `FrequencyResponseComponent` for Filter and
`EQCurveComponent` for Parametric EQ. Both plot over the same 20 Hz to 20 kHz log axis, so
`freqToX` / `xToFreq` / `indexToFreq` / `formatHzLabel` / `findPeakBin` live here once.

**The dB axis is not fixed.** `dbToY` / `yToDb` take `minDb` and `maxDb` per call, because the
filter view needs an asymmetric -40 to +70 dB window (resonance peaks overshoot a long way, and the top 14 dB stay free for the peak dot and its label) while
the EQ view uses a symmetric +/-30 dB one. Each component still paints its own grid: they differ in
dB step, label set, and whether the 0 dB line is emphasised.

## FrequencyResponseComponent

`Source/UI/ModuleViews/FrequencyResponseComponent.h`. A frequency-response curve with an optional
FFT spectrum overlay (`FilterSpectrumAnalyser`, shared with the Custom shape window: a 4096-point FFT of the
module's spectrum buffer, with meter-like rise and fall timed in seconds; while the module is muted it reads no samples and every point releases to the floor from where it is, so a mute is one fall; a buffer whose newest 64 samples are digital silence, as when a source upstream is muted and the signal stops mid-window, is treated the same way, because the abrupt end would splatter and the trace would rise before it fell), used by `FilterModule` cards. **Hidden by default** on the card — a "Show
Response" toggle reveals it, the same opt-in pattern as "Show Scope" — and the nested "Show
Spectrum" control appears only while the response view is open. The open panels (scope, response, spectrum) are
remembered on the module and saved in the project as the node's `"cardView"`
([`project-bundle.md`](../architecture/project-bundle.md#projectbundle-agsproj)); a card restores them when it is built,
through the same code a toggle's click runs (`ModuleComponentCardView.cpp`). Its 30 Hz timer starts in
`visibilityChanged` only while visible, so a closed Filter card pays no animation cost.

**The stroked path is not clamped to the bottom of the view.** Magnitudes may fall below `minDb`
(`plotDb` only caps peaks at `maxDb`), and `paint` lets those points map to `y > height`, so a steep
low-pass roll-off exits the clip region instead of drawing a horizontal floor along the right edge.

Paint elements: Hz axis labels at 100 Hz, 1 kHz and 10 kHz, drawn 3 px right of each vertical
frequency gridline, with the 10 kHz label right-justified to stay within bounds at narrow widths; dB
axis labels at -20, 0 and +20 dB at the left edge of each horizontal gridline; and a resonance peak
marker — a filled accent-cyan dot (`0xff00b4d8`) with a dark outline ring, plus a small text callout
using `formatHzLabel` at the magnitude peak, skipped when the component is narrower than 44 px.

**Public static helpers** (headless-testable, no component state needed):

| Helper | Signature | Notes |
|---|---|---|
| `findPeakBin` | `static int findPeakBin(const float* mags, int numBins)` | Index of the maximum value; -1 for null or empty |
| `formatHzLabel` | `static juce::String formatHzLabel(float hz)` | `100` becomes `"100Hz"`, `1000` becomes `"1kHz"`, `10000` becomes `"10kHz"` |
| `freqToXStatic` | `static float freqToXStatic(float freq, float width)` | Log-scaled freq to x pixel; mirrors private `freqToX` (minFreq 20, maxFreq 20000) |
| `dbToYStatic` | `static float dbToYStatic(float db, float height)` | dB to y pixel; mirrors private `dbToY` (minDb -40, maxDb 70) |
| `plotDb` | `static float plotDb(float db)` | Caps at `kPeakCapDb` (56 dB, 14 dB under the top of the view) so the peak stroke, dot and label stay inside the plot at maximum resonance; leaves values below `minDb` unclamped so the stroke can leave the view |

All axis helpers forward to `synth::ui::FrequencyGrid`; they stay as the component's public API so
existing callers and tests are unaffected.

## EQCurveComponent

`Source/UI/ModuleViews/EQCurveComponent.h`. An interactive response curve for `ParametricEQModule`,
in the traditional DAW idiom. It is used twice over the same module — inline on the card and inside
the pop-out `EQWindow` — and both views stay in sync automatically, each one's timer picking the
other's edits up on its next tick.

The plot is drawn into the component's bounds reduced by the focus ring's inset (stroke plus gap, `focusRingInset`), and the frequency/gain mapping, hit tests, dots and readouts use that same rectangle (`plotArea()`, `xForFreq`, `yForDb`), so the ring frames the whole plot and the curve stays inside it; a response past the plot's top or bottom is clipped to it. `FocusRingSweepTests` rule 5 checks every custom-painted plot the same way.

On the card the curve is 150 px tall and laid out *beside* the port labels (`x` from 88 to
`width - 88`, starting at `y = 60`) rather than below them. The labels occupy only a narrow gutter
down each edge, so on a six-input module this reclaims about 125 px of otherwise dead space at the
top of the card.

**Gestures.** Every band starts disabled, so the curve starts empty with a "Double-click to add
an EQ point" hint. The curve shows all 24 slots (it reads them through the module's band snapshots, so the card's
parameter hiding does not apply to it). A dot's ring takes its band's kind colour (`EQBandKinds.h`, the fixed `eqKind*`
theme tokens: bell, shelf, cut, notch, tilt, band pass), nudged toward white or black until it keeps 3:1 against the surface and against the spectrum fill (`eqDotRingColour`), so it reads in every built-in theme; the dot is 9 px in radius (`EQCurveComponent::kHandleRadius`, the one number for painting, hit test and readout offset) with its band number at 10 pt, centred on the ink's centroid (`drawLabelCentredOn`), not the box middle; the selected or hovered dot grows 1.5 px and takes an accent halo (5 px, 0.45 alpha) plus an accent ring just outside its own ring; a floating readout
above a dot shows while the pointer is over the dot or its chip, while it is dragged, and for one second after the last change of one band (a key nudge or hold, a Q step, a drag), never for a selection alone and never for a group; it is faded in and out (the type's glyph in a kind-coloured pill, frequency, gain, Q).

| Gesture | Effect |
|---|---|
| Double-click empty space | Adds a point on the second press, and holding that press drags it ([one undo step](../control/point-editing.md#the-add-on-the-second-press)): slots 1-4 by home frequency (`findBandForNewPoint`), then the lowest free slot as a Bell parked at the click (`findFreeBand`), up to 24 |
| Double-click a point | Removes it (disables that band; its settings are kept) |
| Overlapping points | The band touched last (press, drag, key or wheel edit, selection by mouse, keys or chip) is drawn on top, with its halo and readout; bands never touched keep slot order. A press grabs the topmost dot drawn under the pointer (`getStackOrder`, `hitTestBand`). The order belongs to the view: the card and the window each keep their own, and it is not saved |
| Drag a point | Sets frequency (x) and gain (y); dragging one of several selected bands moves them all by the same octaves and dB (each stops at its own limit) |
| Drag a box on empty space | Selects the bands inside it (Shift, Cmd or Ctrl adds); a bare click on empty space ends a group, keeping the selected band; Shift- or Cmd-click on a dot adds or removes it |
| Scroll over a point | Widens or narrows it (Q), multiplicatively |
| Right-click a point | Opens the type menu (`EQBandTypeMenu`, through `launchPopover`, growing from the dot): the eight types, and for a cut the nine slopes, with "Delete band" under the types, set apart in red ([destructive rows](theming.md#destructive-rows)) (the same removal as Backspace, one undo step). A choice is one undo step |
| Hover | Halos the handle and shows its floating readout; hovering the band's chip does the same to its dot |
| Click elsewhere in the card or window | Ends a group selection, keeping the selected band (its chip stays open; a press on a control or the curve is theirs). A click on the canvas or another card changes nothing: the open chip follows the selected band, never focus |

**Band strip.** `EQBandStrip` sits under the curve on the card and in the pop-out window: one chip (`EQBandChip`) per
band that is on or switched off and kept (`ParametricEQModule::isBandShown`; an off chip is dimmed with a dashed
outline and stays selectable) in creation order (the band number, ascending: 1 2 3 as shown), showing the band number and the type's response-curve glyph (`paintEqBandTypeGlyph`, see below; test mode still reports the label "7 Bell"), tinted by kind, and a
trailing + chip that adds a Bell in the widest gap. Pressing a chip selects the band and the selection follows the curve
both ways (`EQCurveComponent::Listener`). Chips glide (`KeyedRectTween`) when one is added or removed or the row wraps (a band dragged past a neighbour changes nothing in the strip), wrap to more rows
when the width asks for it (the strip's height is the tallest layout with any one chip open, so picking a band never resizes the card; `EQBandStripOffBand.PickingAnyBandNeverChangesTheStripsHeightEvenWithTwentyFourBands`), and are named like "Band 7, Bell, 2.4 kHz"; Left/Right walk the chips, Up/Down are
`ArrowKeyNavigation`, Return switches the focused chip's band on or off (the + chip: adds); every other EQ key (Alt+arrows with their holds, Up/Down, S, T, Cmd+D, +) acts on the focused chip's band through `EQBandStrip::forwardKeyToCurve` (the + chip passes on only the add key); Left/Right between chips also select that band (the + chip leaves the selection alone). Delete on a focused chip removes its band and moves the keys and the selection to the next chip; the round cross on a chip's top left corner (`EQChipDeleteCross`, shown on the chip under the pointer or holding focus, `EQBandStrip::kCrossOverhang` px outside the rows, so owners place the strip with `setRowsBounds`), or the type menu's Delete band (right-click a chip), removes its band; a double-click on a chip deletes nothing, and which row a chip is on never depends on which chip is open. The cross, the menu and Delete behave alike (when the deleted band was the only selected one the next chip takes the selection, otherwise the selection stays; one undo step; the keyboard path is the curve's Remove Band action). The + chip is pinned at the right edge of the first row and never moves; the band chips flow left of it. The chip order is the band number, never the frequency: a chip is always its band index, so a band added later sits last, just before the + chip, and Left/Right, the accessible names, the dot numbers and Delete's next selection all follow that one order (`shownBandsInOrder`); Shift+arrow and Cmd+A still run along the frequency axis, as the dots do. Research: FabFilter Pro-Q numbers bands by creation and never renumbers them; Ableton EQ Eight, Logic Channel EQ and Cubase Frequency have fixed numbered bands and state no order rule.
A new chip grows out of its own middle at the end of the row; a chip whose band left shrinks into its middle and is deleted once it lands
(`retireChip`, `pruneLeaving`). Scenarios: `eq-bands-strip.yaml` (add, type, remove, undo of each) and
`eq-bands-card-mixer.yaml` (the card's knobs follow the selected chip; the Mixer thumbnail's count badge and tooltip).
**The open chip.** The selected chip is laid out at its open width (`EQBandChip::openWidth`): after the number and glyph
come a thin divider, a power icon and a headphones icon, both 12 px and centred optically on the chip's midline with
the number and glyph (their weight sits low, so they are drawn 0.6 px above their box's centre). Hovering or pressing one
thickens its stroke; nothing is filled behind it, so no disc or ring appears. Selecting another band closes the old chip and opens the new one in the strip's one glide (the chips between
slide along the row; when the pick re-wraps the rows, every chip that changes place grows in at its new place from
that place's right edge instead, so no chip ever crosses another, guard `NoTwoChipsEverOverlapWhileAPickReflowsTheRows`;
`openness()` follows the drawn width, so the icons fade with the edge). Option+arrows on the power or headphones
button step on to the next control (the chip lets them pass instead of handing them to the curve, where they move the
dot), and Return on a chip is a click, so it reaches the chip's click path like any button's. The strip owns one power and one headphones button (`EQChipIconButton`, `getPowerButton` /
`getSoloButton`), hosted by whichever chip is selected, so the card binds MIDI Learn of the band's On parameter to the
same button however the selection moves. Power switches the band off and keeps it (`EQCurveComponent::toggleBandOn`),
headphones solo it (lit in `trackSoloOn`, no ring); both are Tab stops after their chip. The open chip is three click targets:
its number and glyph open the type menu (hover thickens the glyph, as it thickens the power and headphones icons), as T and a right-click on any chip do. Alt-click any chip switches its band on or off
without selecting it. The corner badge (a cable's mod dot) sits on the chip's outline at its top-right corner's 45 degree point (`EQBandChip::badgeCentre`), half over the chip, and the chip cuts a gap of the card's colour (1.2 px) in its outline around it (`setCornerBadge`, set from the card's mod-dot sync); it stays there as the chip opens, closed, open or off.

**Type glyphs.** A band's type is never written out where it is shown: every surface (the chip, the readout pill over the dot, the type menu's rows) draws the one shared `synth::ui::paintEqBandTypeGlyph` (`Layout/ActionGlyphs.h`), a tiny stroked drawing of that type's response curve. The name stays in tooltips, screen-reader titles and beside the glyph in the type menu. When a band's type changes, the readout glyph cross-fades with the dot's colour morph and the chip's glyph fades with a local `FadeAmount` (80 ms under Reduce Motion, none with Animations Off). `EQBandTypeGlyphSurfaces.*` fails when a new place calls `eqBandTypeName(` without being listed with a reason. Scenario: `eq-type-icons.yaml`.

**Undo and redo.** Cmd+Z and Cmd+Shift+Z glide the dots and the curve to the restored bands in 160 ms (frequency, gain, Q and
on/off together; an added band fades in and out where it stands), on the card and in the pop-out window alike; drags
land at once (a key tap eases, a held key glides: see Selection and held keys below), and Reduce Motion fades the dot instead. See [undo-glide.md](undo-glide.md#points-dots-and-clips).
The keys themselves are left to the app: the curve ignores any press with Cmd or Ctrl held (except its own rebindable chords, Cmd+D by default) and `EQWindow` relays them.

**Keyboard.** The curve is a Tab stop (card and pop-out alike) with the accent focus ring. Its verbs are rebindable
actions in Settings > Shortcuts, section EQ (`eq*` ids, resolved through `ShortcutManager` like the drum grid's; the
shipped defaults below stand when no manager is installed). They act only inside the focused curve and are tried
before the app's own commands, so Cmd+D copies the band instead of duplicating the module. See
[shortcuts.md](../control/shortcuts-eq.md#eq).

| Key (default) | Effect |
|---|---|
| Left / Right | Select the previous / next band (all 24, on or off; stops at the ends). Tabbing in selects band 1 |
| Shift+Left / Shift+Right | Extend the selection one band along the frequency line (bands that are on; reversing shrinks it back toward where it began) |
| Cmd+A | Select every band that is on |
| Alt+Left / Alt+Right | Frequency down / up a tenth of a semitone (about 5.8 Hz at 1 kHz; Ctrl+Shift: a quarter of that); every selected band moves. Hold the key and the dots glide on from a slow start, speeding up the longer it is held; two arrows held go diagonal; the whole hold is one undo step |
| Alt+Up / Alt+Down | Gain +0.1 / -0.1 dB (Ctrl+Shift: 0.025 dB); holds glide like Alt+Left / Right |
| Up / Down | Wider / narrower: Q down / up a quarter octave (Shift: a quarter of the step) |
| S | Solo the selected bands together (toggle) |
| T | Open the selected band's type menu beside its dot |
| + (also Shift+=, number pad +) | Add a Bell in the widest gap |
| Backspace | Remove the selected bands like Delete: the next chip along (else the last one left) takes the selection; Return switches one off and on instead |
| Cmd+D | Duplicate: copy the band into the lowest free slot, two semitones up, and select the copy; one undo step; nothing when all 24 are on |
| 1-4, Return, Page Up / Page Down, Delete, Escape | Fixed: select band 1-4 (a free slot is switched on); switch on or off (off keeps the chip); Q narrower / wider; remove the selection and select the next chip along (else the last one left); end this curve's solo |

**Solo.** S, the headphones button in the selected chip and Option-click audition every selected band that is on, all
together, through `ParametricEQModule::setSoloBands` (Option-click on a dot outside the selection picks that dot
first). Each soloed dot gets a bright outer ring and the other dots dim, eased through a `KeyedTween`
(`getSoloLook`; Reduce Motion fades it, Animations Off lands it), and the open chip's headphones light in the
solo colour while any selected band is heard.

A solo the curve started follows the selection (`followSelectionSolo`): adding a band (Shift+arrow, Shift-click, a
box) adds it to what is heard, dropping one drops it. A box counts once, on
release, not band by band while it is drawn. Picking a separate band ends the solo, so that band is heard in
the mix first (as Waves F6 lets go on a band change; FabFilter Pro-Q and EQ Eight solo one band by hold). A band
switched off leaves the solo and comes back into it when switched on; the solo ends with its last band. Escape ends
it before the window closes. A solo a curve started ends when that curve is destroyed (closing the pop-out), so
audio never stays soloed with nothing on screen. Another curve's solo on the same module is shown but never ended by
this one. The sound never jumps on any of these changes ([how](../modules/fx-modules.md#parametric-eq-module)).

A band that is off is selectable (Return switches it on) but is not moved by the arrows. A press
that cannot change anything (gain already at its limit) opens no undo step. Every key that edits is
one `onGestureStart` / `onGestureEnd` bracket, the same undo path as a drag; a held Alt+arrow opens it at the first real
move and closes it at key-up (a hold against a limit never reaches the undo stack).

**Selection and held keys.** The selection is the shared `PointSelectionModel` keyed by band slot (the cursor is the
band the keys, strip and type menu act on), the box is the shared `PointBoxSelect`, and a held Alt+arrow runs the
shared `KeyHold` / `KeyGlide` (`EQCurveKeyGlide.cpp`; pace: a fifth of the axis range a second at first, up to 1.2 ranges
a second, like every other editor). The model wants keys in order along the line and a slot is not a place in frequency,
so Shift+arrow and Cmd+A run it on each band's rank in frequency (`EQCurveSelection.cpp`). A tap eases the dots to the
new place (`EqBandGlide::sync` with `eased`, 160 ms; plain under Reduce Motion and Animations Off), the frames of a hold
land at once. Shared rules and the per-editor matrix: [point-editing.md](../control/point-editing.md).

**Screen reader.** The curve is named "EQ curve" and its value is the selected band, e.g. "Band 2,
1.2 kHz, +3.0 dB, Q 0.7" ("Band 2, off" while off; "No band selected, 2 of 4 bands on" before a
band is picked). The wording lives in `ModuleViewAccessibility.h`; the keys and the handler in
`EQCurveKeyboard.cpp`. A value-changed event is posted only when the text changes.

The mouse handlers are thin wrappers over public `addPointAt` / `removeBand` /
`dragBandTo` / `nudgeBandQ` / `hitTestBand`; the gestures themselves are also tested through real events
(`EQCurvePointEditingTests.cpp`) (`EQCurveInteraction.*`).

**Undo.** `onGestureStart` / `onGestureEnd` bracket every parameter-changing gesture;
`ModuleComponent::wireEqGestureCallbacks` binds them to `AppUndoManager::beginGesture` /
`endGesture`, so one drag is one undo step. They are deliberately *not* opened on
`mouseDown` — a click that never becomes a drag would otherwise push an empty undo entry.
`dragBandTo` itself does no bracketing, since it is called repeatedly during a drag. Both are wired
through a `Component::SafePointer`, so a pop-out window that outlives its card becomes a no-op
rather than a dangling call.

- **dB window**: symmetric +/-30 dB, so 0 dB sits at the exact vertical centre and boosts read as
  the mirror of cuts. Gridlines at +/-12 and +/-24; the 0 dB line is drawn brighter as the reference
  the curve is read against. `gainAtY` clamps to the parameter's +/-24 dB, since the view is
  deliberately wider than the range.
- **Curve source**: `ParametricEQModule::responseDb()` — the analytic prototypes the module's biquad
  coefficients are derived from, so the drawing and the DSP cannot drift apart, locked by
  `ParametricEQAudio.MeasuredResponseTracksTheAnalyticCurve`. Sampled at 512 log-spaced points; the
  gradient fill hangs off the 0 dB line rather than the bottom edge, so a cut fills downward and a
  boost upward.
- **Band handles** (`bandPosition` keeps each centre `kDotEdgeClear` from every edge of the component, so a dot at 20 Hz, 20 kHz or +-24 dB is whole, ring and halo included): one numbered ring per *enabled* band at (centre freq, band gain) — the parameter
  pair, so a vertical drag maps 1:1 to gain. A shelf's handle sits at its corner frequency at the
  full shelf gain, which is above the curve there, because a shelf reaches its full gain only well
  past the corner.
- **Spectrum overlay**: a 1024-point FFT of the module's `VisualBuffer`, drawn *behind* the curve
  over its own -80 to 0 dB window, smoothed with an exponential moving average. **On by default**
  here, unlike the Filter card, because the curve is meant to be read against it.
- **Repaint discipline**: a 30 Hz timer that repaints when a band setting or the output trim
  changed, when hover or selection changed, or while the spectrum has actual signal. The analyser
  gates on peak below 1e-5 and repaints one final frame on the transition to silence, so a
  default-on spectrum still settles to **zero repaints on an idle patch**. That gate is what keeps
  this compliant with [rendering](rendering.md). Never make it unconditional.

## Read-only views: names and tooltips

`ScopeComponent`, `FrequencyResponseComponent`, `WavetableDisplayComponent`,
`SampleWaveformComponent` and the meter half of `ThresholdControlComponent` only show a signal. Each
has a `setTitle`, a one-line `setDescription` and a tooltip, and none of them is a Tab stop. The
wavetable display ignores the mouse so a drag over it reaches the card, which means its tooltip is
never shown on hover; the title and description still reach a screen reader.

## EQWindow

`Source/UI/ModuleViews/EQWindow.h`. The editor for one Parametric EQ: a content-only `juce::Component`, the body of
[the All EQs window](#the-all-eqs-window).
It hosts a second `EQCurveComponent` over the same module (resizable), the band strip under it and a hint line between
the two (below). Its spectrum toggle and Suggest button belong to the window around it (`bindControls`). Escape ends a solo the window's curve started, else stops a
Suggest or drops its suggestion, else closes the window. The curve in this window edits with the same keys as the
card's curve (see the EQ curve's Keyboard table above); Tab visits the curve, the band chips (the selected one's power
and headphones), with the clash labels of a comparison and the hint line's link between the curve and the chips.

### The All EQs window

`Source/UI/ModuleViews/AllEqs/`. One window edits every EQ in the project. A card's button, the Mixer's EQ curve and
the Mixer's E key all call `AllEqsHost::showEq(uuid)`; a second EQ switches the open window, the same one only brings it
to front. It is not modal, so the canvas and the Mixer stay usable behind it, and its bounds are saved
(`allEqsWindowBounds`).

### Opening the window

The Mixer's **All EQs** button (top bar, just before Reset Meters, popped-out Mixer too) and the "All EQs" row of the
command search both call `MixerPanelComponent::openAllEqs`: the selected channel's first EQ, else that of the strip that
last held the keys, else the first EQ of the list (`AllEqsHost::showForChannel`). With no EQ in the project the window
opens empty, with the list and its hint. Closing it gives the keys back to the control that had them. From the button the content grows out of the button; the window itself does not
move, so its saved place is never one of mid-animation.

**Previous and next** (Cmd+[ and Cmd+], `allEqsPrevious` / `allEqsNext`) live only in this window. They walk the EQs in
[the track list's](#the-track-list) order, stop at both ends, and count from a switch still on its way. The list's filter
field hands them on instead of typing the bracket.

- `AllEqsHost` lives as long as the canvas (`CanvasCardKeyboard::getAllEqs()`). It remembers the edited EQ by uuid and
  holds the Compare ticks (`EqTicks`), so a tick the current EQ cannot use is hidden, not lost.
  Ticks belong to the open window: a new one starts with none, unless [the card](#compare-on-the-card) that opens it has
  its own.
- `AllEqsShell` is the window's content and holds one body, an `EQWindow`. A switch **destroys** the old body before it
  makes the new one, which ends a solo its curve started. The spectrum choice carries over, the band selection does not.
- `AllEqsToolbar` holds the list button, the spectrum toggle (the card's glyph), [Scan song](#scanning-the-whole-song)
  and Suggest. They outlive every body:
  `AllEqsShell::setBody` binds them to the new one, `detachBody` lets go before the old one goes, and with no EQ they are
  disabled. Under 500 px the captions give way to icons with tooltips. A suggestion's row slides out under the toolbar.
- `EqBodyState` is what a rebuilt body gets back: selection and the control of the body that had the keyboard.

A switch the user asks for happens on the next message, because the control that asked may be inside the old body.

**The curve glides** from the old EQ's response to the new one over 160 ms; a band both have travels, one only one of
them has fades. The old body is gone by then: `EqBodyState` carries its drawn curve as plain data
(`EQDrawnResponse`) to `EQCurveComponent::glideFrom`. Opening the window does not glide; Reduce Motion and Animations
Off land at once.

**Lifetime.** The shell holds the edited `Node::Ptr`, so a removed node's module outlives the curve drawn over it. Every
route that removes nodes calls `beforeNodesRemoved(ids)` (or `beforeAnyNodeRemoved()` when it cannot name them), which
drops an open drag's undo step. `GraphEditor::updateComponents()` then calls `graphSettled()`: the same module changes
nothing; a new module under the same uuid (an undo that rebuilt the graph) gets a new body with its state back; an EQ
that is gone gives way to the next one down [the track list](#the-track-list) (else the nearest above); with none left
the window stays, says so and offers to add one. Loading another project closes it at once.

The window opens at 1125x526: a 32 px toolbar, then the list (305 px) beside the line above the curve (34 px) and the
820x460 body. Without the list it is 820 wide; its smallest content is 480 wide.

### The line above the curve

`AllEqsEditLine` says what is edited and what it is compared with: `Editing [name] compared with [chips] +N [pickers]
[Swap]`. A track with several EQs names the EQ too.

- **Chips** follow the order of ticking; the cross unticks. At most 4 with the list shown, 3 with it hidden, 1 in a
  window under 500 px; fewer when they do not fit, never none. The rest is `+N`, which names them in its tooltip and
  opens the Compare list.
- **With nothing compared** the line says the EQ is on its own; with the list hidden it offers **Pick tracks**.
- **With the list hidden** the name is a button for the Edit menu (`EqEditPopover`, one row per EQ) and **Pick tracks**
  or **+ Track** opens the Compare list. Showing or hiding the list closes both menus.
- **Swap** is there when exactly one channel is compared and it has an EQ: it edits that channel's first EQ.
- **The ticks follow a switch.** Picking a ticked channel to edit (list, Edit menu, Swap) puts the channel edited before
  in its place (`swapTicksForSwitch`, from `AllEqsHost::editEq`). Another EQ of one channel, a card, an undo or a
  deletion leave the ticks alone.
- **Nothing pops**: items fade in and out and slide to their places; at once under Reduce Motion.

### The track list

`AllEqsTrackList`, at the left of the shell in a [`SidePane`](side-pane.md): every channel of the project in track
order, then buses and Master, then the EQs no channel holds under "Not in the mixer". `EqDirectory` is the pure model
behind it: the rows, and which EQ comes next when one goes. A channel with several EQs lists each under its own row.

- **Edit**: the name switches the window to that EQ; beside it the EQ's curve (`MixerEqThumbnail` in its line style,
  6 dB to either edge) and its power, one undo step. A channel without an EQ offers **Add EQ**, which puts one at the end
  of its chain and edits it, in one undo step (`addToChain`, which the Mixer's "+ Insert" uses too). Where the chain
  cannot be edited row by row the button is disabled and its tooltip says why.
- **Compare**: a box per channel, the same ticks as the Compare list of the line above the curve, since both change the one
  `EQCompareModel`. A folder or bus box stands for the tracks in it and shows a dash when only some are ticked;
  "Playing at the same time" does the same for those tracks. A channel the EQ plays into has a disabled box
  (`CompareChannels::playsInto`).
- **Filter**: by name; Escape clears it first, then does what it does in the body.
- **Keys**: the rows are one Tab stop. Up, Down, Home and End move the cursor, Return edits (or adds an EQ), Right ticks,
  Left unticks, P switches the EQ off or on. Space stays play/stop, on the button that shows the list too.
- **Room**: the list hides itself in a window too narrow for it and the smallest body (785 px) and comes back with the
  room; that never changes the stored choice. Pressing its button while there is no room widens the window.

**Lifetime.** Every row listens to its EQ's module. `beforeNodesRemoved` and `beforeAnyNodeRemoved` make every row let go,
whichever nodes go, and `graphSettled()` binds them again. A row also holds its `Node::Ptr`, so a removal route that
forgets the call still frees nothing a row listens to.

### EQ window sizes and hints

**Zoom.** The window's curve zooms along the frequency axis ([keys and gestures](../control/point-editing.md#zoom)); the card's does not. `EQCurveZoom.cpp` widens the axis rectangle (`axisArea()`) that `xForFreq` and `freqAtX` map through, while `plotArea()` stays the plot on screen and clips; the dB labels stay at its left edge.

Opening the window must never show less than the card. The card's curve draws at its own pixel sizes and the canvas zoom scales it on screen; the window's curve multiplies every dot size, the grab radius, the readout (offset, box, text) and the grid labels by one factor, `EQCurveComponent::dotScale()` (`EQDotMetrics.h`, turned on by `setScalesWithWindow()`). The factor is `max(1, the card's on-screen scale)` plus a growth that follows the square root of the curve's area (0 at the smallest window, about 0.3 at the opening size, at most 0.75), so a resize moves it smoothly and a zoomed-in canvas raises it. `EQDotSizeTests` holds it, and `WindowNotSmallerThanCard` lists every window the app opens: a new one is added there, checked or named as a gap.

The hint line (`EQHintLine`, 22 px, the window only) says what the selection can do: nothing selected (or only an off band), add and box-select; one band, its mouse gestures and its solo and remove keys; several, move, add or drop, solo, remove. Its words and keys come from `EQHints.h`, read from the live bindings; each part starts with a capital, a part that does not fit is left out whole, and a change cross-fades over 130 ms (at once under Reduce Motion or Animations Off). The "All keys" pill at its right end is a Tab stop (Return; Space stays play/stop) that opens `EQKeyList`, every gesture and key, in the shared popover: it grows from the pill and Esc closes it, leaving the window open.

The words under the curve grow with the window too. Up to the opening size the hint line, the band chips and the key list are their own size; above it `EQWindow::textScaleFor` magnifies each as a whole, in step with the curve's dots and grid labels (to about 1.33). The factor comes from the window's size, not the curve's, so a taller strip cannot feed back into it. The toolbar, the line above the curve, the track list and the zoom bar (which draws no text) stay app size, and the card's own strip stays at 1. `EQWindowTextScale` (in `EQDotSizeTests.cpp`) holds the proportion.

### Comparing with other tracks

The window's track list and its Compare list (opened from the line above the curve) name the project's other channels. Each ticked one is drawn behind the curve in
its own colour, as it sounds after its fader, and the places where it clashes with the edited channel turn red. Who is
in the list and what "playing at the same time" means: [What an EQ can be compared
with](../architecture/channel-listening.md#what-an-eq-can-be-compared-with); what counts as a clash is the same doc's.

The code is in `Source/UI/ModuleViews/EQCompare/`. `EQCompare` owns the parts and is made by `EQWindow::compareWith`:

| Part | Does |
|---|---|
| `EqCompareSource` | the project: channels and taps by uuid, and a broadcast when either may have changed. The app sets one on `CanvasCardKeyboard`; without one there is nothing to compare |
| `EQCompareModel` | the ticks and the newest frame. Calls `ChannelListener::setChannels` only when the set of taps changed, and keeps the old frame until the new set has one |
| `EQComparePopover`, `EQCompareMenu` | the list: tracks playing at the same time, folders and buses, then tracks, with no limit; and what opens it from any button |
| `EQCompareLook` | the lines and the red, every change eased over 160 ms. Drawn from the curve's one hook, `paintBehindCurve` |
| `EQCompareLabels` | pure: which clashes get a label, and where |
| `EQCompareLayer` | sits on the curve: the timer, the labels, their tip and their keys |

- **Ticks** belong to a channel's uuid and are never saved. A deleted track that an undo brings back is still ticked,
  and its new tap is looked up.
- **Listening** runs only while something is ticked and the window can be seen; minimised, it stops.
- **Outlines**: a compared track is drawn as a smooth outline over its peaks, not as every harmonic, so its hills read at
  a glance; one or two tracks also get a faint fill.
- **Many tracks**: the lines thin out down to a readable floor, so any number may be ticked.
- **Labels**: at most 3 on a plot under 700 px wide, else 5, strongest clash first. Clashes in one place share a label
  ("Vocal +2, 2.6 kHz"). A label stays 1.5 s after its clash ends, keeps its row, and never covers a dot, a readout, an
  axis label or another label. One under the pointer or with the focus does not end.
  Labels closer than a quarter octave merge. Only a clash both channels still sound in earns a label, and once every
  channel has been silent for 400 ms the labels leave with the spectra.
- **Pointing** at a label, or resting on red for 350 ms, dims the other tracks and shows a tip with who is loud where.
  Double-click a label, or Return on a focused one, adds a Bell there at 0 dB and gives the curve the keys.
- **Keys**: Return opens the list and ticks a row; Up, Down, Home, End walk it; Left unticks, Right ticks. Left and
  Right step between labels. Space stays play and stop throughout; Esc closes the list, then the window.
- **Reduce Motion**: the lines, the red and a label's move land at once; fades take the shared 80 ms.
- **An EQ that plays into no single channel** is measured at its own output, before any fader; the hint line says so.
- **In the plugin** only this project's tracks can be heard, and the list says so.

Guards: `EQCompare*` in `Tests/UI/ModuleViews/EQCompare/` and `CompareChannels.*`.

### Compare on the card

The Parametric EQ card has the same Compare in the row above its curve, left of the two icon toggles:
`EQCardCompare` (`Source/UI/Graph/ModuleComponent/ModuleComponentEQCompare.*`), the parts above and no copy of them.

- **Compare** (**Compare N** with N tracks ticked, accent border and fill then) opens the same list; Escape, a click
  away and the button close it. It is the card's first keyboard stop: Return or Space opens it with focus in the list,
  and Escape gives focus back.
  Here the list opens **above** the button, so the curve and the names stay in view while ticking; with little room above
  it shows fewer rows (never under six), and with less than that it opens beside the button.
- Beside it, the compared tracks' names with their colour dots: up to three, then "+N", whose tip names the rest. Long
  names are cut to the room before the icons (`EQComparedNames`). The card never changes size.
  The button's width and fill and the names ease over 160 ms; Reduce Motion lands at once.
- The lines and red areas are drawn behind the card's curve. The card names **no clash on the plot**
  (`EQCompareLayer::setNamesClashes`); the tip over a red area stays.
  While that tip shows, the curve's own help tooltip is kept away, on the card and in the window.
- **Ticks** belong to the EQ, by uuid, for as long as the canvas lives (`EQCardTicks`, beside `AllEqsHost` in
  `CanvasCardKeyboard`). They survive a card built again (undo, a graph rebuild), are not saved, make no undo step, and
  are dropped when the EQ is deleted or another project loads.
- Opening the window from the card **copies** its ticks into the window's; with none ticked, an open window keeps its
  own. Changes on either side do not come back.
- A card with nothing ticked asks nothing of the project and listens to nothing. A hidden card (a folded macro) stops
  listening. With no project to compare with there is no button.

Guards: `EqCardCompare*` in `Tests/UI/Graph/ModuleComponent/`; the `eq-card-compare-*` scenarios.

### Scanning the whole song

**Scan song** in the toolbar plays the whole song silently, faster than realtime, and counts where each track clashes
with the edited one. What a scan is, what ends it and what makes it out of date:
[channel-listening.md](../architecture/channel-listening.md#scanning-the-whole-song). The window's side is in
`Source/UI/ModuleViews/EQScan/`; `AllEqsHost` alone listens to the scan (`AllEqsHostScan.cpp`) and hands every part a
plain value to show:

| Part | Shows |
|---|---|
| `EqScanButton` | "Scan song", the percent over a fill while it runs, "Scan again" once the song has changed. As wide as its longest words, so nothing beside it moves |
| `EqClashCount` | how many places a track clashes in, on its row of [the list](#the-track-list) |
| `EqScanResultLine` | what the scan found, at the foot of the list; also said to a screen reader when a scan ends |
| `EqClashPlacesPopover`, `EqClashPlacesMenu` | a track's places, right of its count: a lane of the song with its sections and the playhead, and a row per place |
| `EqScanText` | every word of it |

- **Pressing** Scan song opens a hidden list, since the counts are there; a press while it runs stops it. While no scan
  can start (recording, an empty song) the button is dim, its tooltip says why, and a press says it under the list too.
- **While it runs** the sound is not at its usual speed, so Compare, Suggest and the spectrum hold still. The counts of
  the scan before stay until the new ones are there.
- **Only single tracks have a count**: not the edited one, not a folder or a bus. A track that never clashes has none.
- **Out of date**, the counts are dashed and grey, never red, and still open; the popover says so in its foot.
- **A place** says its bars, where in the spectrum it is loudest, and Go. Going there loops those bars and moves the
  playhead; playback neither starts nor stops. "Playing here" marks the place gone to for as long as its loop is set.
- **Keys**: Tab goes from the rows to the count of the cursor's row; Return opens it. In the popover Up, Down, Home and
  End walk, Return goes, Left and Right step to the place before or after and go. Escape closes only the popover and
  gives the count the keys back. Space stays play and stop.
- **The popover closes** when the list hides, another EQ is edited, a scan starts, or its track or the window goes.
- **Animations**: the counts, the words and the popover's marks fade; at once under Reduce Motion.

Guards: `EqScan*` and `AllEqsScan*` in `Tests/UI/ModuleViews/EQScan/`; the `eq-scan-*` scenarios.

### Suggesting bands

The toolbar's Suggest button listens to 8 seconds of what the EQ puts out and offers up to a few broad bands that even it
out. They show as a dashed curve with hollow dots over the user's own and are heard at once; nothing is written until
Apply. How the bands are found: [Suggesting bands](../modules/fx-modules.md#suggesting-bands); how they are heard without
being saved or printed: [Trying a suggestion](../modules/fx-modules.md#trying-a-suggestion).

The code is in `Source/UI/ModuleViews/EQSuggest/`. `EQSuggest` owns the parts and is made by `EQWindow::compareWith`:

| Part | Does |
|---|---|
| `EQSuggestModel` | the states (idle, waiting for sound, listening, showing), the preview in the module, Apply |
| `EQSuggestMeasure` | what was heard: one mean power per band over 8 s of sound, then frozen by value |
| `EQSuggestGhost` | the dashed curve and hollow dots, eased. Drawn from the curve's hook `paintOverCurve` |
| `EQSuggestButton`, `EQSuggestBar` | the button; the row under the toolbar with Amount, Before and After, Dismiss, Apply |
| `EQSuggestText` | every word of it |

- **What it hears**: the balance comes from the EQ's own output, before the fader, so a fader never changes the answer.
  With tracks ticked in Compare it also hears the edited channel and the ticked ones after their faders, and only
  compares those two with each other. It works with nothing ticked.
- **What counts**: only sounding time. Before it counts it waits until the spectrum's window and release hold nothing
  from before (a preview, a solo). An edit of the EQ, a solo or a changed tick starts the count again; automation of a
  band does not, its curve is averaged instead.
- **Free bands**: only slots the EQ does not show are used. Bands the user adds while a suggestion shows push out its
  weakest at once, so Apply writes exactly what was heard.
- **Apply** is one undo step for all bands and selects them. Amount scales the gains; at 0 % Apply is off.
- **It ends** with Apply, Dismiss, Escape, an undo or redo, closing the window, or when no slot is left.
- **Nothing pops**: the row slides in and the curve gives it the height; the dashed curve grows out of the user's own,
  and goes back into it, or stands still while the real bands arrive under it. Under Reduce Motion it only fades.
- **The hint line** keeps saying which side plays and that Escape drops the bands for as long as they show; what
  Amount does stands in for it for a moment.
- **When there is none** the hint line says why: already even, all 24 bands in use, muted, bypassed, a frozen track, or
  another window trying one. The button is dimmed then but still answers.
- **Keys**: Return presses the button; Tab goes Compare, Suggest, Amount, Before/After, Dismiss, Apply. Amount: arrows
  5 %, with Shift 1 %. Return turns Before/After over. Space stays play and stop.

Guards: `EQSuggest*` in `Tests/UI/ModuleViews/EQSuggest/`.

## ScopeComponent

`Source/UI/ModuleViews/ScopeComponent.h`. An oscilloscope waveform display used by every module that
has a `VisualBuffer`.

It draws horizontal amplitude grid lines at +/-0.5 and +/-1.0 in `theme.colors.border` at 0.6 alpha,
a slightly brighter centre (0.0) line (`border.brighter(0.3f)`) serving as the waveform baseline,
and a centred "No Signal" empty-state text in `textDisabled` when the buffer peak is at or below
0.02. That empty state **replaces** the waveform path draw entirely — the `return` is early, so no
waveform is drawn on silence.

**A stereo module's scope and analyzer show the mid of both legs.** With Dual I/O split and a right leg in the block,
the module pushes `(left + right) / 2` (`VisualBuffer::pushLegs`, which uses `pushStereoBlock`): with a balance pan to one side the other leg is near silent, and a left-only tap would show
"No Signal" while the right plays. A joined or mono module keeps the left leg, which is the same signal. The Parametric
EQ, Distortion, Bitcrusher, Pitch Shifter, Ring Modulator, Filter (scope and spectrum), VCA and a stereo Macro Out
port tap this way; control-signal taps (envelopes, LFOs, comparators) and the oscillators stay on one channel. Guard:
`StereoScopeTap.*` in `Tests/FX/StereoScopeTapTests.cpp`.

**It costs nothing while nobody can see it.** Its 60 Hz timer runs only while the scope itself is visible
(`visibilityChanged`), and a tick inside a hidden card or panel returns before it reads the buffer. A tick repaints
only when the copied waveform differs from the one drawn, so a silent or held signal repaints nothing. Every card
with a `VisualBuffer` owns a scope, shown or not, so a big project used to copy 1,024 samples per card 60 times a
second with every scope closed. Guards: `ScopeTest.AHiddenScopeRunsNoTimer`,
`ScopeTest.ASilentScopeRepaintsOnlyWhenTheWaveformChanges`, `ScopeTest.AScopeInAHiddenCardDoesNotReadItsBuffer`.

**Public static helpers** (headless-testable):

| Helper | Signature | Notes |
|---|---|---|
| `isNoSignal` | `static bool isNoSignal(float peak) noexcept` | `true` when `peak <= 0.02f` |
| `amplitudeToY` | `static float amplitudeToY(float amp, juce::Rectangle<float> bounds) noexcept` | Maps amplitude [-1,1] to a y pixel; +1 is top, -1 is bottom, 0 is centre; uses 45% height per side |

**Themed colours** resolve via `dynamic_cast<AppLookAndFeel*>`: `border` for the grid,
`textDisabled` for the no-signal label, `accent` for the waveform. When the cast fails (headless),
hardcoded fallbacks are used (`0xff2A2F38`, `0xff5C6470`, limegreen).

## ThresholdControlComponent

`Source/UI/ModuleViews/ThresholdControlComponent.h`. A live threshold readout used by Sample & Hold
(meter-only, bipolar), ADSR (slider plus unipolar meter) and Comparator (slider plus bipolar meter).
`TriggerMeterComponent` is a compatibility alias for the same type. A Decibels scale is available as
a third `ThresholdScale`; no module currently selects it.

Two presentations:

- **Meter-only**: a thin 18 px bar. The module keeps its own rotary for Threshold.
- **Slider plus meter**: a caption, a level bar, and a linear slider whose thumb is the threshold
  slice. The bar fills to the current input, so the slice can be set by eye.

The bar switches to the `gateWire` colour while the detector is armed. A marker sits at the
**effective** threshold, knob plus Threshold CV. It reads `ThresholdMeterSource`:
`getMeterLevel()`, `getEffectiveThreshold()`, `isOverThreshold()`, `getTriggerCount()`.

**Why it is a separate component, not something `ModuleComponent::paint` draws.** The card is
buffered to an image, so painting a live meter inside its `paint()` would invalidate that cached
image and re-run the module's text layout on every meter tick — exactly the repaint storm
[rendering](rendering.md) prohibits. Instead this owns a 20 Hz timer and repaints *itself* only when
a displayed value moves past a visible amount (see `needsRepaint`), leaving the parent's cached image
untouched.

**Keyboard and screen reader.** The meter is read-only and is not a Tab stop; it has a title, a
description and a tooltip ("Trigger meter", or "<parameter> meter" in slider mode). In slider mode
the attached slider is the Tab stop: Up/Down (and Left/Right) adjust the threshold, Page Up/Page
Down and Home/End jump, it shows the accent focus ring, speaks its own value through the stock
slider handler, and is named after the parameter. The container is deliberately not a second stop
for the same value.

**Public static helpers** (headless-testable):

| Helper | Signature | Notes |
|---|---|---|
| `valueToNormalized` | `static float valueToNormalized(float, ThresholdScale, float minDb)` | Maps native units to [0, 1] |
| `valueToX` | `static float valueToX(float, float x, float width, ThresholdScale, float minDb)` | Maps native units to an x offset; the bipolar default matches the original meter |
| `needsRepaint` | `static bool needsRepaint(...) noexcept` | Mirrors the `timerCallback` repaint gate |
| `getFlashFrames` | `static constexpr int getFlashFrames() noexcept` | Ticks the fired-flash stays lit |

## Gain-reduction meter

`Source/Modules/GainReductionMeterSource.h`. The data behind the `gainReduction` card view the
Compressor and Limiter defaults place (`GainReductionMeterComponent`, registered in `CardBodyViews.cpp`:
a caption and a bar that fills left to right over 0 to 24 dB, with the reading in decibels; read-only,
so not a Tab stop, with a title, description and tooltip). The source is the
dynamics counterpart of `ThresholdMeterSource`: `GainReductionMeterSource::getGainReductionDb()` is
a lock-free atomic load (audio thread writes, any thread reads), in positive decibels, 0 meaning
the module is not touching the signal. The module feeds it once per block through
`synth::GainReductionMeter`, which takes a deeper reduction at once and lets a shallower one fall
at 40 dB/s, so a view polling at its own timer rate sees transients. The view binds with
`dynamic_cast<GainReductionMeterSource*>(module)`, and — like `ThresholdControlComponent` — owns its
own 20 Hz timer (running only while it is on screen) and repaints only itself, and only when the
reading changes by a tenth of a dB, so a card buffered to an image is not invalidated on every tick. See
[`../modules/fx-modules.md#compressor-module`](../modules/fx-modules.md#compressor-module) and
[`../modules/fx-modules.md#limiter-module`](../modules/fx-modules.md#limiter-module).

## Band meters

`Source/Modules/BandMeterSource.h`. The multiband counterpart of the gain-reduction meter: a module with bands (the
Multiband Compressor) implements `BandMeterSource` (`getNumMeterBands`, `getMeterBandName`, and per band
`getBandCutDb` and `getBandLiftDb`, positive decibels, lock-free atomic loads) and feeds it once per block through
`synth::BandMeters`, one `synth::GainReductionMeter` per band and direction, so each reading takes a deeper value at
once and falls at 40 dB/s. The card shows it in the same `gainReduction` view: `CardBodyViews.cpp` builds a
`BandMeterComponent` instead of the single bar when the module is a `BandMeterSource` (and sizes the view to match). It
draws a caption ("Band gain") and one row per band whose bar is centred on 0 dB: the cut fills left in the
gain-reduction colour, the lift fills right in the accent, each full at 24 dB, with both readings at the bar's ends.
Read-only (not a Tab stop) with a title, description and tooltip; the same own 20 Hz timer, gated on showing and
`isScrolledOutOfView`, repainting only when a reading changes by a tenth of a dB. See
[`../modules/fx-modules.md#multiband-compressor-module`](../modules/fx-modules.md#multiband-compressor-module).

## WavetableDisplayComponent

`Source/UI/ModuleViews/WavetableDisplayComponent.h`. The wavetable frame view on the `Wavetable`
module card. It draws the frame the oscillator plays now as a solid trace, with
`kGhostFrames` (3) receding low-alpha traces sampled slightly further along the stack, so the scan
direction and the table's depth read as three-dimensional. It is captioned with the table name and
`frame/total`.

**It shows the modulated position, not the knob.** The frame, the ghosts and the caption follow
`getModulatedScanPosition()` and the trace is warped by `getModulatedWarpAmount()`: knob plus the
Position (Warp) cable at the end of the last audio block while a note sounds, the knob alone at rest
(no note held, nothing on the cable, bypassed). So an LFO on Position sweeps the drawn frame in time
with the sound, and a released note or a removed cable settles it on the knob. What counts as
"sounding" is in [wavetable](../modules/wavetable.md#the-display). Between the audio thread's values
the drawn position glides toward the live one (a one-pole of `kGlideMs`, 60 ms, under full
Animations; a jump under Reduce Motion or Off, `motionMs`). Another table's wave eases in over 160 ms the same way. The 15 Hz tick notices a moving position or warp
and starts a `MotionFramePump`, which draws it on display-rate frames until it rests (the tick never speeds
up; test mode: `positionFramesPerSecond`). Getter, glide and frames:
`WavetableLiveDisplayTests.cpp`. The guard over every display that does the same is
[`DisplaysShowModulatedValue`](#every-display-shows-the-modulated-value).

**The trace is drawn warped.** `getDisplayWaveformAt()` runs the same `readWarped()` the audio path
does. A Warp knob whose effect is invisible is a knob users do not trust.

**Repaints are gated.** The timer compares a change signature — quantised drawn position, table
name, frame count, and `getWarpSignature(amount)` (warp mode plus the quantised live amount plus
interpolation mode) — and calls `repaint()` only when it differs, so a held value repaints nothing. This is required by [rendering](rendering.md):
the display is always visible inside a buffered module card, so an unconditional per-tick repaint
would invalidate that cache 15 times a second.

**Public static helper** (headless-testable):

| Helper | Signature | Notes |
|---|---|---|
| `quantisePosition` | `static int quantisePosition(float position, int steps = 200)` | Clamps to [0,1] and quantises the scan position into `steps` buckets — the repaint gate's change signature |

**Themed colours** resolve via `dynamic_cast<AppLookAndFeel*>`: `bg1` for the panel, `border` for
the frame and zero line, `accent` for the traces, `textMuted` for the caption, falling back to
hardcoded colours when the cast fails.

The card chrome this display sits in — the two-column jack gutter, the tabbed control body and the
chrome band beside the ports — is [module-card](module-card.md#wavetable-card).

## Every display shows the modulated value

A display shows what the sound does: a parameter's processor-side current value (knob plus
modulation, as `FilterModule::getCurrentCutoff` and `WavetableOscillatorModule::getModulatedScanPosition`
publish it, one relaxed atomic per value stored once per block), never the stored knob value while a
cable or LFO moves the sound. The guard `DisplaysShowModulatedValue`
(`Tests/UI/ModuleViews/DisplaysShowModulatedValueTests.cpp`) finds every file under
`Source/UI/ModuleViews/` that paints or ticks and fails until it is registered with what it shows (a
live value, a live signal, editor data, a live-fed display, or a known base-value display); a
live-value display must read a `getModulated...`/`getCurrent...` getter, and a live-fed one (the Morph map
cursor, card and shape window: painted from a value `ShapeMapController::syncCursor` feeds from
`ModuleShapesAdapter::getCursor`) has its feeder read `getModulated...` for both the Filter and the LFO, and no display outside the known list may read a
stored value (`->get()`, `getValue()`, `getScanPosition()`...) in `paint` or `timerCallback`. The
known list of displays still on the stored value is empty and stays empty. Where each display gets its live value:
the Sampler waveform's playhead and granular scan position (`SamplerModule::getPlayheadPosition`, Position CV included),
the EQ curve (`ParametricEQModule::getBandSnapshots`, the resolved band values), and the ADSR graph
(`ADSRModule::getModulatedAttack/Hold/Decay/Release/Sustain`, the card's 15 Hz tick notices a moving stage and starts a `MotionFramePump` that draws it, the nodes gliding, on display-rate frames until it rests; dragging a node shifts
only its knob by the drag's change, so the handle stays under the pointer). The knob mod ring's tip is the live modulated
value; its resting arc end and depth band come from the knob on purpose (how far it could move).

**A live value never rescales its display's axis.** Only the thing that moves moves: an axis fitted to the modulated
value would swim under a CV (the whole grid breathing with one cable). `DisplaysShowModulatedValue` registers every
`Source/UI` file that reads a `getModulated...` getter with its axis rule: fixed (the filter response's 20 Hz-20 kHz, the
wavetable's frame positions), none (the Morph cursor feeds), or fitted to the knobs, which needs a frame test holding
the grid still under a CV. The ADSR graph is the knob-fitted one: its time axis is the knob total plus the editor's
usual 10% headroom (`setVisibleRangeOverride`), so a cabled stage's node and the nodes after it slide on a still grid.
A modulated envelope longer than that axis grows it once, to 1.25 times the reach, and it stays grown while the
modulation runs; after about half a second with every stage on its knob (the cable removed, undone or silent) the axis
fits the knobs again. A stage whose knob is zero is drawn 3% of the axis wide instead of the editor's fixed-width zero
segment, so a CV lifting it off zero never shifts the grid (`ModuleComponentEnvelopeCardTests.cpp`). This is how Serum's
lock-to-fit and Logic's Sculpture autozoom behave: the view fits what you set, not the modulation.

## What a source moves

A source draws one shape; what that does to a knob is a number in the knob's own units. The **Show what this moves**
button (a dot with three lines, `CardIconToggle::Glyph::moves`) opens a panel beside the card that lists every knob the
source drives: the module and knob name, a bar of the knob's travel (the reach of the cables as a band, the value as a
tick) and the value with its unit. It sits at the end of the LFO's curve toolbar (on the Shape row for every other
shape, cross-fading with the toolbar), beside Show Envelope on the ADSR, and beside Reset in the enlarged modulation
curve window, which lists only that cable's knob. With no cable it is greyed and its tooltip says why.

- **Values** (`ModReadoutModel`) come from the module's own published value where it has one (the Filter's
  `getCurrentCutoff` and friends, the ADSR stages, the Wavetable's Position and Warp), else the knob plus what every
  cable on it adds. Other sources on the same knob are part of the number; the row's tooltip says how many. With the
  cable off, the source bypassed or the envelope at rest, the row is dimmed.
- **Order**: the knob connected last comes first; a direct cable has no order and comes last.
- **Lifetime** (`ModReadoutTrigger`): one panel is open at a time. It refreshes on the canvas's 30 Hz tick (no timer of
  its own), stays open while the curve is drawn on, and closes on the button, Escape, a press elsewhere, a pan or
  scroll that takes the button away, or when no knob is left. It grows from the button and shrinks back into it
  (`ModDotPanelFrame`'s motion, a fade with Reduce Motion).
- **Keys**: Return on the button opens it with the first row focused; Up and Down move between rows; Return on a row
  brings that module into view; Escape closes it and the focus returns to the button.

## CurveEditorComponent

`Source/UI/ModuleViews/CurveEditor/`. A generic breakpoint curve editor: a curve drawn through
nodes, each segment carrying a bend value, with draggable nodes and bend handles. Split by concern —
`CurveModel.h/.cpp` (pure data and edits, no `juce::Component`), `CurveEditorGeometry.h/.cpp` (pure
pixel mapping, testable without a component), `CurveEditorComponent.h` plus
`CurveEditorComponent.cpp` (interaction and mouse), and `CurveEditorPaint.cpp` (paint).

It is wired into the ADSR envelope card (`ModuleComponentEnvelopeCard.cpp` — see
[modules.md](../modules/modules.md#adsr-envelope-module)'s ADSR "Card UI" entry for the two-way sync, undo and playhead details)
using `CurveMode::Fixed`, the fixed origin / attack-peak / hold-end / sustain / release-end topology
this component was built for. `CurveMode::Free` (add, remove and reorder points) is the second
supported topology, with two callers: the LFO card's Custom-waveform section
(`ModuleComponentLfoCard.cpp` — see [lfo.md](../modules/lfo.md)'s "Card UI"
entry) and the modulation curve box ([modulation.md](../modules/modulation.md#the-modulation-curve)).
`setLineClickEditing(true)` is the box's opt-in: a single press on the drawn line adds a point (that press can go on
into a drag, one gesture) and a right-click on a point removes it; the LFO and envelope cards leave it off and keep
their double-click.

**Bend is `EnvelopeGenerator::shape`.** A segment's value at `progress` is
`start + (end - start) * shape(progress, bend)`, using `synth::EnvelopeGenerator::shape` by default;
the model accepts an alternative shape function. This is deliberate: the curve the editor draws is
exactly what the envelope's DSP plays, never a separately re-derived approximation.

**Zoom.** `setZoomEnabled(true)`, which only the editor windows call, lets the x axis zoom and pan
([`control/point-editing.md`](../control/point-editing.md#zoom)). The view is part of `CurveGeometryConfig`, so paint,
grid, labels, hit-test and every gesture go through it; the grid gets finer while zoomed, and the line past the view is
clipped at the plot.

**Keyboard.** The editor is a Tab stop with the accent focus ring; the keys act only inside it and
are not rebindable actions. They are the shared point-editor map ([`control/point-editing.md`](../control/point-editing.md)).

| Key | Effect |
|---|---|
| Left / Right | Select the previous / next point that can move (a pinned origin is skipped; stops at the ends), collapsing any selection to it. Tabbing in selects the first |
| Shift+Left / Shift+Right | Extend or shrink the selection toward that side, like text selection: the cursor moves one point and everything between it and the anchor is selected. A fully pinned point is never selected |
| Alt+Left / Alt+Right | Move every selected point in time. A tap is one step; holding the key glides (below) |
| Alt+Up / Alt+Down | Move every selected point in level |
| Up / Down | The same level move without Alt (nothing selected: the key falls through to the app) |
| Shift added to the Alt moves | A fifth of the step, and no snapping |
| Ctrl+T | Free mode only: insert a point halfway (time and level) between the cursor point and the next; it becomes the selection. One undo step. A press with no room (the last point, a full curve) does nothing. The physical Control key on the Mac; Cmd+T stays the app's Add Track |
| Delete / Backspace | Remove every selected point (Free mode only; a Fixed curve leaves the key to the app). The cursor goes to the next remaining movable point |
| Cmd+A | Select every movable point |
| Cmd+C | Copy the selected points (spacing from the first, level, the bend between neighbours) to one process-wide curve clipboard; with nothing selected the key falls through to the app |
| Cmd+V | Free mode only: paste the clipboard so the group starts just after the cursor point, keeping its spacing, clamped to the curve's range and the room left (the curve holds at most `CurveModel::kMaxNodes`); the pasted points become the selection |
| Cmd+D | Free mode only: paste a copy of the selection, leaving the clipboard alone. Where it starts is the Timeline preference Duplicate points (default: one tick, 1/960 of the x range, past the last selected point; or one point-spacing after; or whole grid cells on while snapping). One selected point is copied a fiftieth of the range on, in every choice ([`timeline/automation-points.md`](../timeline/automation-points.md#duplicating)) |

**Selection.** The selection is a set of point indices (`getSelectedIndices()`) plus a cursor
(`getSelectedIndex()`, what Left/Right continue from and what a screen reader reads) and an anchor
(where a Shift range began). With the mouse, Shift- or Cmd-click toggles a point without moving it, a
plain click on an unselected point collapses to it, and dragging a point of a multi-selection moves the
whole selection (a plain click on one of them without a drag collapses to it on release). A group move
is rigid: the delta is clamped so no point leaves the curve's range or crosses an unselected neighbour,
and a point's pinned axis stays put while the others move; in a Fixed curve the earliest selected point
carries the later ones along, as a single drag does. Every selected point is painted in the selected
style. The logic is in `CurveEditorSelection.cpp` (selection, group move, remove) and
`CurveEditorClipboard.cpp` (copy, paste, duplicate).

A step is one grid cell while snap-to-grid is on (the LFO card) and otherwise a hundredth of the
visible time range and a hundredth of the level range. A key move goes through the same
rules a drag does: it honours `xMovable` / `yMovable`, runs `onNodeChanged` (once per moved point) /
`onPointsChanged`, and is wrapped in exactly one `onGestureStart` / `onGestureEnd`, so the envelope
and LFO cards record one undo step per press, whatever the number of points. A press that changes
nothing (a pinned axis, a limit) opens no gesture. A screen reader reads the cursor point, e.g. "Point 3
of 5, time 0.25, level 0.80", led by "3 points selected" when several are ("Curve with 5 points" before
one is picked). The keys and handler live in `CurveEditorKeyboard.cpp`.

**Holding an Alt+arrow or Up/Down** glides instead of repeating (`CurveEditorKeyGlide.cpp`, the shared `KeyGlide`
model the lanes and the morph map use). The press is the one step above; if the key is physically down the hold then
carries the cursor point on (the group rigidly, by the same move path as a press) at 0.15 of the axis range per second
rising to 1.2 over two seconds, Shift (fine) a fifth of that, and with snap-to-grid on in whole grid cells, jumping from
line to line. The gesture opens at the first real move and closes at the key-up, so the tap and the hold are one
`onGestureStart` / `onGestureEnd` pair and one undo step; a hold against a limit opens none. A tap and a snapped step
ease the drawn points 160 ms `easeOutCubic` (`KeyedPointTween`; the model is final at once); nothing eases under Reduce
Motion or Animations Off ([motion rule](animation.md#motion-rules)). The line, its fill and the bend handles are drawn through the gliding nodes (`segmentTweenOffset`). `setModel(model, glideMoved)` glides the nodes of a same-shaped curve the same way when an undo or redo moved them, and morphs the whole line when the restore changed the number of points ([undo-glide.md](undo-glide.md)).

Five display and interaction rules:

- **A zero-duration segment always occupies exactly `kZeroSegmentPx` (12 px) on screen.** The model
  value stays 0 — this is a display convention only. The remaining width is shared among the
  real-duration segments in proportion to `duration / visibleRange`, where
  `visibleRange = max(totalDuration * 1.1, minVisibleRange)` (or a caller-set explicit override)
  leaves headroom to the right of the last node to drag it further out. This is what keeps a
  fixed-topology envelope's hold-end node separately grabbable from its attack-peak even when hold
  is 0 ms — the two are never pixel-coincident.
- **Overlapping nodes stack by what was touched last.** The selection's cursor point (press, drag, key,
  box) is painted above everything and stays there after a deselect, then the other selected points, then
  the rest in index order (`stackOrder`). A press takes the topmost dot drawn under the pointer, else the
  nearest within `kHitRadiusPx` (10 px), a tie going to the higher one (`pickStacked`, `PointStack.h`).
  The order is view state: not saved, no undo step. An automation lane follows the same rule (`handleStackOrder`,
  `hitTestHandle`): the last point under its selection cursor on top and drawn even in a crowd, then selected, then
  drawn, later beats above earlier. Where dots crowd both take the nearest one, so every dot can be picked
  ([crowded dots](../control/point-editing.md#crowded-dots)). Nodes take priority over bend handles, checked first and
  unconditionally, so a handle is never returned while any node is in radius. A node with neither
  axis movable — a Fixed-topology origin, for example — is never hit.
- **No bend handle on a zero-duration segment, a non-bendable segment, or one whose start and end
  levels are equal.** None of the three can show a visible bend, so `bendHandlePosition` returns
  `nullopt` — not drawn, not hittable — rather than a handle that does nothing when dragged. The
  handle that IS shown sits at the point ON THE CURVE at progress 0.5, so it visibly tracks the
  curve as bend changes rather than sitting at a fixed geometric midpoint.
- **A node drag freezes the visible range for its duration**, captured at `mouseDown` on a Node hit
  and cleared at `mouseUp`. Without this, `currentGeometry()` would recompute the range off the
  model's just-edited total duration on every `mouseDrag`, rescaling the pixel-to-time mapping under
  the cursor mid-gesture — a runaway feedback loop when dragging the last node near the view's drag
  headroom. A bend-handle drag never freezes anything, since bend never moves x.
- **`setModel()` preserves a live drag, hover or selection when the new model's topology matches**
  (same node count and `CurveMode`). Only an actual topology change, or an active index now out of
  range, resets that state, pairing a still-open gesture's `onGestureEnd` right there. This is what
  lets a host push a fresh model back mid-drag — the envelope card's own parameter round trip, for
  example — without cancelling the user's gesture after its first event.

**FRO114 additions, all opt-in and no-ops for the envelope card's existing usage:**

- **`CurveGeometryConfig::zeroSegmentPx`** (default `kZeroSegmentPx`, 12 px) replaces the constant
  `buildSegmentPixelSpans` used to use for a zero-duration segment's pixel width. The LFO card sets
  it to 0 (`CurveEditorComponent::setZeroSegmentPx`) so a step in a custom waveform draws as a true
  vertical line rather than a visible plateau.
- **`setGrid(std::optional<CurveGrid>)` / `setSnapToGrid(bool)`.** `CurveGrid{xDivisions,
  yDivisions}` replaces the default nice-tick time grid with a fixed division count when set;
  `paintGrid` then draws `xDivisions + 1` vertical and `yDivisions + 1` horizontal lines (the
  middle horizontal line, when `yDivisions` is even, at 0.7 alpha — the zero/centre reference).
  With snap enabled, `dragNodeTo`/`addPointAt` round the target to the nearest grid cell in MODEL
  units (after `timeForX`/`levelForY`), unless their `bypassSnap` parameter is set — the mouse
  handlers pass `e.mods.isShiftDown()` for it. A bend drag is never snapped, coarse grid or not.
- **`onContextMenu`** (`std::function<void(const juce::MouseEvent&, CurveHitResult)>`): `mouseDown`
  calls it and returns with no drag armed when `e.mods.isPopupMenu()` — the LFO card's right-click
  Shapes/Tools/Grid menu, via `ModuleComponent::showContextMenuHook_` so it stays testable
  headlessly, same as every other menu that component builds.
- **`setFillBaselineLevel(float)`** (default 0): `paintCurve` fills down (or up) to this level
  instead of always 0. The LFO card sets 0.5 for a bipolar wave (fill from the zero line) and 0 for
  unipolar.
- **`setAxisGuides(std::optional<AxisGuides>)`** draws exactly the given labelled lines (`AxisGuide{position,
  label, emphasised}`, x in model units, y as a level in 0..1) in place of the even grid, for an axis that is not
  linear: the Filter shape editor labels 100, 1k and 10k on its log frequency axis and draws 0 dB (y = 0.8) bright.
- **`CurveModel::kMaxNodes`** (64, the same cap `LfoCustomWave::sanitise` applies when the points are saved):
  `CurveModel::addPoint` returns -1 and adds nothing at the cap, and `addPointAt` returns -1 without opening a
  gesture, so a full curve neither grows past what it can save nor leaves an empty undo step.
- **`CurveWaveConversion.h`** (`curveModelFromWave`, `waveFromCurveModel`): the Free-mode `CurveModel` <->
  `synth::LfoCustomWave` mapping the LFO card and the Filter shape editor share (end points pinned in x, y over 0..1).
- **`CurveModel::playheadForX(double x)`**: the first segment with `x <=` its end node's `x` and a
  non-zero duration (the same convention `CurveEditorGeometry::segmentForTime` already used for
  drawing/hit-testing — a boundary value still belongs to the segment ENDING there, not the one
  starting there), progress clamped to `[0, 1]`, `{0, 0}` for an empty model. Turns a raw phase
  into the `CurvePlayhead` `setPlayhead` takes, without a caller re-deriving segment search.
- **Gesture-ordering fix**: `addPointAt`, `removeNode` and `resetBend` now fire their change
  callback (`onPointsChanged`/`onBendChanged`) BEFORE `endGesture()`, not after — so a card's
  `onGestureEnd` handler (which reads the just-written state, e.g. to diff before/after for an
  undo record) always sees the change already applied. The envelope card never reads state inside
  its own `onGestureEnd`, so this is invisible to it.

**One curve of several** (`CurveEditorShown.cpp`), for an owner
that swaps curves through one editor ([what the curve shows](../modules/custom-filter.md#what-the-curve-shows)):

- **`show(Shown, ShowHow)`** takes a curve with its colour and whether it is read only. `switchShape` glides the line and
  the colour from the old curve over 160 ms while the old points shrink out and the new ones grow in, all on the drawn
  line; Reduce Motion cross-fades the two curves. `follow` is the same read-only curve a moment later and leaves a
  running glide alone; `restore` is an undo or redo of the same curve. The playhead keeps its place in time.
- **Read only**: no points and a paler fill; it stays focusable. A press or an editing key is used up and shows the
  owner's hint over the plot for 2.6 s (and announces it), so Delete never reaches the canvas behind.
- **`setReferenceLine(model)`** draws a dashed line behind the curve, faded in and out; the playhead's dot rides it.
- **`setMarkerDotAllowed(false)`** when the shown curve is not what plays: the marker is its vertical line alone,
  whatever the marker style.

**No `juce::Timer` of its own.** It repaints only when the model, hover/selection, or playhead
actually change. `setPlayhead(std::optional<Playhead>)`, where
`Playhead { int segment; float progress; }`, is a plain setter drawing a marker dot on the curve
plus a faint vertical line; it no-ops on an unchanged value, and `nullopt` hides it. The envelope
card drives this setter from `ModuleComponent`'s own EXISTING gated 15 Hz `timerCallback` rather
than giving this component a second, independent timer — the established per-module gated-tick
pattern the `FrequencyResponseComponent` and `ScopeComponent` timers above follow, rather than a
third exception to the [time-bounded animation
rule](animation.md#the-time-bounded-animation-rule).

**Mouse handlers are thin wrappers** over public primitives (`dragNodeTo`, `dragBendBy`,
`addPointAt`, `removeNode`), the same pattern as `EQCurveComponent`: `mouseDown` hit-tests and
records the target with no gesture opened yet, since a plain click that never becomes a drag would
otherwise push an empty undo step; `mouseDrag` opens the gesture on its first call; `mouseUp` closes
it. The second press of a double-click adds (Free mode, empty space) and holds the new node; a double-click removes (Free mode, a node), or resets a bend handle
to 0 (either mode). A press on empty space (no node, no handle) is a box select, not a gesture: no undo step
opens (`CurveEditorSelection.cpp`, [`point-editing.md`](../control/point-editing.md#mouse)).

## MorphMap

`Source/UI/ModuleViews/MorphMap/`. The morph map of the Filter's Custom type and the LFO's Custom shape: one dot per shape (its colour from
`morphShapeColour`: the colour the user picked for it (`Dot::colour`), else the palette colour by shape index, from theme tokens) and a dark cursor dot on a square map whose coordinates run
0..1 (x to the right, y downwards). It edits nothing itself and reports through callbacks; `ShapeMapController`
(`Source/UI/ModuleViews/ShapeEditor/`) turns them into shape-list edits with their undo steps, so the module card's map
and the shape editor window's map behave identically. The behaviour is in
[`custom-filter.md`](../modules/custom-filter.md#morph-map). Pointer: drag a dot or the cursor, click empty space to
add a shape, double-click a dot to edit it, right-click a dot for Edit / Duplicate / Rename / Colour... / Delete (Colour... and Alt+C open the shared colour picker beside the dot: `onPreviewDotColour` shows each tick without an undo step, `onCommitDotColour` hands the owner the original and the final pick so it records ONE step, or none when the pick ended where it began; `MorphMapKeyboard.cpp`) (the menu opens beside the dot; the shape editor window leaves Edit out, since a press already selected the dot: `setEditItemShown`), right-click a slider for its Morph knob menu (`onStripMenu`: the owner opens the usual Automate / MIDI Learn menu of that Morph X / Y parameter beside the slider, on the card and in the window alike). Keyboard: the map,
then each dot, then the cursor are Tab stops (transparent, mouse-inert `Stop` children carrying the name, tooltip and
focus ring over the painted dots, the `PianoRollHeaderChip` idea); an arrow moves the focused dot or cursor one step (Shift for a
bigger one) and, held, glides it on (`MorphMapGlide`, the timeline cursor glide's curve at 0.15 to 1.2 map units a
second; two arrows are diagonal; one gesture for the whole hold; a refresh keeps the existing `Stop`s so the focused one
survives), Return opens a dot's menu (Edit first), Delete removes it and focuses the next dot, F2 renames it, Shift+F10 opens its menu (a slider's too), Escape returns to the map.
A press on a dot, the cursor or a slider (and a key step on any of them) shows a value readout beside the map (`MorphMapDragReadout.cpp`): the bare number ("0.42") for a slider, "X: 0.40, Y: 0.62" for the cursor and a dot, two decimals like the XY pad. It never covers the map: it is a `PointerChip` (a click-through child of the top-level component, so the map does not clip it) placed below the map under the X thumb, left of it level with the Y thumb, right of it level with a dot or the cursor, and on the opposite or another side when the window has no room or another control is there. It fades 160 ms in and 110 ms out, stays while the button is held, and after a key step lingers 1.2 s; hover tips are held off meanwhile. Test mode reports `dragReadout`, `dragReadoutAlpha`, `dragReadoutOverMap` and `topDot` (the dot painted on top) on `morphMapState`. Tests: `MorphMapNamesTests.cpp` (guard `TheReadoutNeverCoversTheMapAndStaysInTheWindow`), `scenarios/morph-map-drag-readout.yaml`.
**Four corners** (`ShapeMapController::fourCorners`) is the map's one-step setup, on the right-click menu of a dot or of
empty space, on the Edit shapes button's menu (right-click or Shift+F10; a map only shows from two shapes up) and on
Shift+F10 from the focused map or cursor, with focus staying on the map. The first four shapes take top left, top right,
bottom left and bottom right in list order, empty corners get a built-in shape not already used (LFO: soft sine,
triangle, ramp up, square; Filter: the factory shapes), further shapes stay where they are and the cursor goes to the
middle. It is applied with the motion of an undo (`AppUndoManager::runAsRestore`), so dots, cursor, knobs and the curve
under the map ease into place. Only x and y change: every dot keeps its depth (and any further position value) and the cursor keeps its depth.
An added shape is placed as Add places one: with 3D on at the cursor's depth, with 3D off with no depth stored. Deleting
shapes afterwards, to fewer than four too, leaves the others in their places. It is one undo step (the cursor gesture brackets the whole graph) and turns a hidden map on. Dots and cursor
glide there, new dots grow in, and the cursor ignores the modulated reading until audio has caught up.

Overlapping dots stack by what was touched last (press, drag, key step, Tab or screen-reader focus, a pick by the
owner): that dot is painted on top, and a press takes the topmost dot drawn under the pointer, else the nearest
(`getStackOrder`, `dotAt`). Untouched dots keep list order; a rename keeps its level. Each map (card, shape window)
keeps its own order, which is not saved and adds no undo step. The cursor is always above the dots.
These keys belong to the focused control, so they are documented here and not rebindable actions
([accessibility](../development/accessibility.md#the-rule)). Thin sliders hug the bottom edge (Morph X) and the left edge
(Morph Y), 10 px thick with the thumb at the cursor; a press, drag or arrow key sets that one coordinate, through the
cursor's callbacks. The plot runs to the right edge, less a 6 px margin (`kPlotMargin`, room for the focus ring); the left and bottom keep the sliders' room (`stripReach`). A dot and the cursor travel only the `getTravelArea()` (the plot less `kDotInset`, 12 px), so a dot with its selected ring and its keyboard stop's ring stays inside the plot's border at 0 and 1; `toPixels`/`toMap`, the sliders, the grid and the keys all use that area. A map as tall as it is wide has an exactly square plot (`MorphMap::squareHeightFor`). Beside each slider a thin bar shows the Morph knob's modulation, read-only; a cable never
lands on a slider (it lands on the Morph X / Y knob), and a right-click opens that knob's menu (`stripAt`,
`stripAnchor`). Tab order: the map, each
dot, the cursor, the X slider, the Y slider. With the module's 3D switch on, a third slider (Morph Z) takes the right
edge: see [3D](../modules/custom-filter.md#3d) (`MorphMapDepth.cpp`). Directions 4 to 6 add a bar each to its right
(`MorphMapDirections.cpp`, `setDirections`), every bar 20 px apart, and a caption above the plot names what they set; the
bars are the last Tab stops, in order: see [Morph 4, 5 and 6](../modules/custom-filter.md#morph-4-5-and-6).

### Notes on the map

`MorphMapNotes`, one per map. It draws a `MorphNoteDots::Dots` (eight voices, read without a lock from the module) as a
small dot with the note's name ("C3") for each sounding voice, so the Filter's map, its window and the
[snapshots](../modules/snapshots.md#on-the-card) map show notes the same way.

- **Place.** A note in the open is drawn where its voice is. One that would cover a dot, the cursor, a name or another
  note stands beside it instead, in a small grid (below, above, right or left, whichever covers least), and its offset
  eases as it moves in or out of the crowd. A note on a snapshot has that dot's colour; one that follows the cursor is
  hollow.
- **Not a note.** Sound with no pitch that sits on the cursor (an Oscillator left running before the first key) has no
  dot; one that Random sent to a snapshot has a dot with no name. Where only the keys can tell, a voice whose key is up
  is no note either (`ShapeListAdapter::pollHeldNotes`).
- **Motion.** Grows in and shrinks out with the controls' motion, glides because the voice glides. Reduce Motion fades,
  Animations Off is instant.
- **Cost.** Fed by `ShapeMapController` on the display frames the cursor already uses; a frame that moves nothing repaints
  nothing, and with nothing sounding the frames stop.
- Painted, not components: a press goes to what is under it. The key strip and the note's own sound carry the same facts
  for a screen reader.

Tests: `MorphMapNotesTests.cpp`, `SnapshotsNoteDotsTests.cpp`.

