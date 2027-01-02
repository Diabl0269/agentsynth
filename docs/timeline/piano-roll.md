# Piano Roll

`Source/UI/PianoRoll/PianoRollComponent/PianoRollComponent.h` (`synth::ui::PianoRollComponent`) is
the per-clip MIDI note editor shown INSIDE the timeline panel's lanes region — no separate window.
The Scale Assist panel and the scale engine are [scale-assist](scale-assist.md).

Selection is backed by `synth::ui::NoteSelectionModel`
(`Source/UI/PianoRoll/NoteSelectionModel.h`), `ClipSelectionModel`'s sibling keyed on
`synth::NoteId` with the identical add/remove/toggle/setSelection/retainOnly contract, plus a
`noteHitTestMarquee` free function mirroring `clipHitTestMarquee`.

Notes are clip-relative in the doc (`MidiNote::startBeat`); every doc read and write here converts
to absolute beats via `clip->startBeat` and back.

## Source layout

`Source/UI/PianoRoll/PianoRollComponent/`, split by concern:

| Unit | Concern |
|---|---|
| `PianoRollComponent.h` | The class declaration, shared by every unit below |
| `PianoRollComponent.cpp` | Construction/teardown, clip open/close entry points, horizontal geometry |
| `PianoRollScaleAssist.cpp` | The scale-assist panel and its Generate action |
| `PianoRollPainting.cpp` | `paint()`, header chip glyphs, the local playhead line |
| `PianoRollEditTools.cpp` | Editing gestures, the edit-tool verbs, split-tool hover preview, tool cursors |
| `PianoRollAccessibility.cpp` | The focused note and its ring, the grid's screen-reader value, the keyboard buttons over the header chips (`PianoRollHeaderChip.h`) |
| `PianoRollAudition.cpp` | Keys-column audition, note audition, clip-overrun after resize, tooltips |
| `PianoRollClipPreview.cpp` | Play clip: gives the shared `ClipLoopPreview` this clip's range |
| `PianoRollMidiFunctions.cpp` | The Functions chip: `performMidiFunction`, its menu, tooltip and the verbs keys |
| `PianoRollClipboardAndKeys.cpp` | The note clipboard, arrow-key editing (nudge/transpose/navigate), the quantise verbs |
| `PianoRollGroove.cpp` | The Groove chip: its panel, the dashed outlines, `performGroove` |
| `PianoRollMouse.cpp` | Mouse handling and edge-auto-scroll |
| `PianoRollNoteMenu.h/.cpp` | The note's right-click menu (and Shift+F10 on the focused note): "Ask Synthy about this" |
| `PianoRollCopyDrag.cpp` | Option+drag note copy: live copy/move toggle, ghost painting and settle tween, commit, Esc cancel |
| `PianoRollZoom.cpp` | Anchored zoom and `keyPressed` dispatch |
| `PianoRollVelocity.cpp` | The velocity strip's wiring (its `Host`, layout band, remembered visibility), the header's value box and Humanize |
| `PianoRollInternal.h` | Private shared constants and helpers; not a CMake source file |
| `PianoRollTypes.h` | `NoteHit`, `NoteOrigin`, `ClipboardNote`, `NoteGeometry`, `LineRange`; not a CMake source file |

**The header declares; the units document.** `PianoRollComponent.h` carries only what a caller can
get wrong from outside — nullability, thread affinity, call ordering, units, ownership — and each
member's maintainer-facing rationale lives as a doc comment next to its out-of-line definition in
the matching `PianoRoll<Concern>.cpp` unit, where the edit that invalidates it lands in the same
diff hunk. See the root `CLAUDE.md`'s "Code structure" section and
[`development/header-comment-guard.md`](../development/header-comment-guard.md) for the guard that enforces it.

The velocity strip itself is a collaborator in `Source/UI/PianoRoll/VelocityLane/`, a child
component that never sees `PianoRollComponent` (see **Velocity strip**):

| Unit | Concern |
|---|---|
| `PianoRollVelocityLane.h` / `.cpp` | The strip component, its `Host` seam and its vertical mapping |
| `PianoRollVelocityLaneGestures.cpp` | Stick / pen / ramp drags, Escape-cancel, the one commit on release |
| `PianoRollVelocityLanePainting.cpp` | Background, the 127 / 64 / 1 scale, sticks, the value readout |
| `VelocityLaneMath.h` / `.cpp` | Pure maths: y <-> velocity, stick picking, pen/ramp line values, humanize |
| `VelocityLaneSlide.h` / `.cpp` | The strip's open fraction and the tween that moves it (show / hide slide) |

`PianoRollTypes.h` is a self-contained header (own `#pragma once` plus includes) defining those
types at namespace scope inside a nested `synth::ui::pianoroll` namespace, so generic names like
`LineRange` cannot collide. `PianoRollComponent.h` re-exposes each as a nested-type alias (`using
NoteHit = pianoroll::NoteHit;`, at the same access-section spot each would otherwise be defined
inline), so every `PianoRollComponent::NoteHit`-style qualified reference elsewhere keeps compiling
unchanged. `AutoScrollTimer` stays defined inline in the class itself: it is constructed with a
reference to the owning `PianoRollComponent` and calls its protected `autoScrollTick()`, so it has
no reason to live outside the class.

## Entry and exit

Double-clicking a clip in `TimelineClipLaneArea` fires its `onClipDoubleClicked(ClipId)` callback,
which `TimelinePanelComponent`'s constructor wires to `openPianoRoll(ClipId)`. That call hides
`clipLaneArea_`, shows `pianoRoll_` (same rect — see **Z-order**), and calls
`PianoRollComponent::openClip`, which frames the clip: the pitch scroll centres on its median note
pitch (60 for an empty clip), and the roll's own horizontal mapping is set so the clip's START sits
at the keys column's right edge, zoomed so the whole clip fits the grid width, clamped to
`TimelineViewState`'s pixels-per-beat bounds.

A drawn "◀ Clips" back button (top-left of the header strip) and Escape (when nothing is selected —
a first Escape only clears the selection) both call the roll's own `requestClose()`, which closes
itself immediately, so `isOpen()` is accurate even with no owner wired, and fires
`onCloseRequested`; the panel wires that to `closePianoRoll()`, which re-shows `clipLaneArea_`. The chip and the
clip name after it are shared with the drum machine's header (`UI/Layout/ClipEditorHeader.h`). On a Drum Kit clip the roll uses the drum view's chip rect, so a narrow window shrinks it to the triangle in both views.

If the edited clip disappears from the doc — any mutation, from any path, since
`TimelinePanelComponent::timelineChanged()` calls `pianoRoll_.refreshFromDoc()` on every doc
notification, mirroring the clip-lane area's own refresh seam — `refreshFromDoc()` notices the clip
is gone and closes the roll the same way. Panel API: `openPianoRoll(ClipId)` / `closePianoRoll()` /
`isPianoRollOpen()`.

## Z-order

`pianoRoll_` is added via `addChildComponent` (not `addAndMakeVisible`, so it starts invisible)
right after `clipLaneArea_` and before `playhead_` — so only one of clip-lane-area and piano-roll is
ever visible, and the playhead overlay stays topmost and untouched either way, with the same bounds
and the same `viewState_.beatToX` mapping it always had.

## Vertical layout

Toolbar row, then ruler, then note canvas, then the velocity strip.

While the roll is CLOSED nothing is unusual: the ruler is the top row of the lanes region and the
roll occupies exactly `gridLanesBounds_`, the clip-lane rect. While it is **open**, the panel
reserves `PianoRollComponent::kToolbarHeight` from the top of the lanes region for the roll's chip
toolbar *before* placing the ruler, and gives the roll a rect spanning the whole unit. The roll's
own `resized()` is the single carve-up:

| Band | Height | Owner |
|---|---|---|
| Chip toolbar | `kToolbarHeight` | the roll (its own chrome) |
| Ruler | `rulerBandHeight_` | **left blank** for `ruler_`, a sibling drawn on top of it |
| Note canvas | the remainder | the roll (keys-column gutter plus grid) |
| Velocity strip | `PianoRollVelocityLane::kDefaultHeight` (64), 0 while hidden | `PianoRollVelocityLane`, a child |

**Why the middle band exists.** It puts the chrome **above** the ruler rather than sandwiching it
between the ruler and the notes. The owner pushes the ruler's real height in via
`setRulerBandHeight()` (0 by default, which collapses the layout back to toolbar-then-canvas for a
bare roll or a test), and the panel calls `ruler_.toFront(false)` while open because the roll was
added to the panel *after* the ruler and would otherwise paint over it.

The strip is carved from the **bottom** first and spans the full width, so the scale panel, the
keys column and the grid all stop above it. **`canvasBottom()` is the other edge's seam**: every
"how tall is the grid" read (`gridRegion()`, row counts, the scroll clamp, the dim band, the playhead
strip) goes through it rather than `getHeight()`, which would run the grid under the strip.

**`canvasTop()` is the one seam** every grid, row and hit-test coordinate reads — `kToolbarHeight +
rulerBandHeight_`. Introducing it is what lets the ruler sit between the chrome and the canvas
without a y-offset having to be found and corrected at twenty separate call sites, and it is why a
standalone roll (`rulerBandHeight_ == 0`) has bit-for-bit the pre-toolbar-row geometry.
`openPianoRoll` / `closePianoRoll` both re-run `resized()`, because `isOpen()` is what the panel's
carve-up branches on. The playhead overlay's skipped region is the union of the ruler and the
**roll's own rect** (not `gridLanesBounds_`), so the overlay does not draw its line across the
chips. Adding a second context toolbar later is one more `removeFromTop` in that one carve-up plus
a constant — no other y-coordinate in the file moves. Pinned by `PianoRollLayoutTest`.

## Horizontal mapping

**The roll owns its own horizontal mapping.** The keys column is a real 44 px GUTTER
(`kKeysColumnWidth`): `PianoRollComponent::beatToX(absBeat)` is `leftGutterWidth() + (beat -
firstVisibleBeat) * pixelsPerBeat` against the roll's OWN `TimelineViewState` member (`rollView_`),
so `x == leftGutterWidth()` is the first visible beat and the clip's opening bar is reachable.

`leftGutterWidth()` — `kKeysColumnWidth` alone, or `kScalePanelWidth + kKeysColumnWidth` (170 + 44
px) while the Scale Assist panel is open — is the single function every place that needs "the
grid's left offset" goes through, so the panel opening or closing can never leave one call site
reading the old offset while another reads the new one.

The roll's zoom and scroll are its own. The panel-wide `TimelineViewState` is still shared, but for
exactly ONE thing — the **snap division** (`snapBeat` / `divisionBeats`), so the roll's gridlines,
its snapped edits and the panel's snap selector can never disagree.
`TimelineViewState::divisionBeats(beatsPerBar)` exposes the EFFECTIVE snap grid as a plain beat
value (0.0 while the snap toggle is off); `divisionBeatsRaw()` is the chosen division regardless of
the toggle — what `performQuantise()` feeds `quantiseNotes` / `moveNote`, since neither takes a
`TimelineViewState::Snap` directly.

Vertically, pitch maps at `pixelsPerSemitone_` px/semitone (default `kPixelsPerSemitone` = 10;
Cmd+Shift+wheel scales it within `[kMinPixelsPerSemitone, kMaxPixelsPerSemitone]` = `[4, 40]`), and
`firstVisiblePitch_` names the HIGHEST pitch drawn at the grid's top row, clamped to `[0, 127]`.

A 20 px header strip sits above both the keys column and the grid. Its chips are the shared chip
(`AppLookAndFeel::drawChip`, [theming](../layout/theming.md#themed-widgets)) holding plain
`juce::Path` and text shapes, never a Unicode glyph through a themed font — the same "draw it,
don't asset it" rule the shared icon glyphs (`Source/UI/Theme/IconGlyphs.cpp`) follow, and the reason every label
here goes through `AppLookAndFeel`; see `Source/UI/CLAUDE.md`'s themes-don't-swap-fonts invariant.

## The keys column

**The keys column is a virtual keyboard.** Pressing a key there auditions that pitch through the
SAME `onAuditionNote` path a note click uses (**Note audition** below), so it reaches exactly the
destination modules the track plays through, with exactly the same no-stuck-note guarantees.

Mouse-down on a key is the note-on; dragging up or down the column re-articulates **once per key**,
gated on the pitch actually changing, so sliding inside one key costs no MIDI and no repaint; and
mouse-up is the note-off. A drag that strays sideways off the column is clamped to the column's own
y-range rather than abandoned: a finger sliding down a keyboard drifts horizontally all the time,
and dropping the gesture there would leave the note held with no way to release it.

Velocity is a fixed `kKeysColumnVelocity` (102, ~0.8 of full scale) — a virtual keyboard has no
velocity sensor, and previewing everything at 127 misrepresents how the patch sounds under the
notes being written.

The held key paints in the theme's `toolActive` token — the same "this control is switched on"
colour the edit-tool strip and the follow-playhead button use — over the key's OWN rect, so a black
key lights up across just its narrower flush-left area and the white showing through beside it
stays white. `keyFill` itself is reassigned rather than only the drawn colour, so `labelColourFor`
still contrasts the note name against what is actually underneath it. Repaints are confined to the
one or two key rows involved (`keyRowRect`), never the column.

**A keys press starts no document gesture**: no drag mode, no selection change, no undo step. It is
tracked by its own pair of members (`keysColumnPressing_` / `keysColumnPitch_`) rather than a
`DragMode`, precisely so none of the note-gesture machinery can mistake it for an edit —
`mouseDrag` handles it and returns before any of that runs. `endKeysColumnPress()` only drops the
*pressed paint*; the note-off comes from `stopAudition()`, which `mouseUp` and every cancel path
(`openClip` / `closeRoll` / `visibilityChanged` / a tool switch / the destructor) already call
unconditionally, so there is exactly one owner of the release. Pinned by `PianoRollKeysColumnTest`
plus two `PianoRollAuditionIntegrationTest` cases that drive the real panel down to the host
recorder.

## Key labels

The keys column paints alternating white/black-key row tints from `colors.pianoKeyWhite` /
`pianoKeyBlack` (see [`layout/theming.md`](../layout/theming.md#colours)), so the column reads as an
actual keyboard.

`PianoRollComponent::KeyLabelMode` (`AllNotes` default, `OctavesOnly`) controls label density:
`AllNotes` labels every visible key row, subject to the readability floor below; `OctavesOnly`
labels only the C rows. `keyLabelFor(pitch, mode, rowHeightPx)` is the single, static,
headless-testable decision point both the paint call site and tests assert on directly — an empty
string means "draw no label at all".

**Below a 9 px row height, every mode collapses to C-only labels**, regardless of what the toggle
says, since a name does not fit a row that short and a half-drawn label is worse than none. The
mode is set via `setKeyLabelMode()` / `getKeyLabelMode()`.

`PreferencesSettingsTab` carries the toggle ("On labels every key in the piano roll's keys column.
Off labels only the Cs."), backed by the string key `"pianoRollKeyLabels"` (`"all"` default /
`"c"`), read by `TimelinePanelComponent::reloadPianoRollAppearancePrefs()` — called once from
`setApplicationProperties()` and again from `MainComponent::changeListenerCallback` on every
settings-file write, the same "re-read on notify" treatment `applyNaturalScrollingPreference` and
`applyZoomScrollPreference` get, so an Appearance or Preferences edit shows up in an already-open
roll immediately with no restart. `"all"` matches `KeyLabelMode::AllNotes`'s own default, so an
install that never opens the tab is unaffected.

## Playhead delegation

`TimelinePlayheadOverlay` maps beats through the SHARED view state, so inside the roll's rect its x
is simply wrong. Rather than adding a second timer, the overlay carries a delegation seam:
`TimelinePlayheadOverlay::LocalPlayheadClient` (`isLocalPlayheadActive()` plus
`setPlayheadBeat(absBeat)`), plus `setLocalPlayheadRegion(rect)` — the client's rect in the
overlay's own coordinates, set by `TimelinePanelComponent::resized()`, the only place the sibling
offset is known.

While a client is active the overlay:

- confines `paint()` and every repaint strip to `getSharedRegion()` — everything **above** the
  client's rows, i.e. the ruler strip only; and
- hands the client the DRAWN beat (position minus output latency, clamped ≥ 0) on **every**
  `refreshLine`, *before* its own "did my x move?" gate, because a differently-zoomed mapping can
  move on a frame where the shared one did not.

`PianoRollComponent` runs the identical confinement contract on its own side: its
`requestRepaintStrip(Rectangle<int>)` is the paint-count seam (same pattern, same test style as
`TimelinePlayheadTests.cpp`), a beat whose rounded x is unchanged requests **nothing** (so a
stopped transport costs zero repaints), a moved beat requests the union of the old and new strips
clipped to the grid rect, and the FIRST beat after an open costs exactly one strip, since there was
no line on screen yet. The line is drawn in `paint()` before the keys column and the header, so
both clip it exactly the way they clip a note that has scrolled off to the left. **There is exactly
ONE playhead timer in the whole panel** — the overlay's, playing-only.

## Gridlines

Drawn from state alone, faintest level first so a bar line always wins a shared pixel, and from the
SAME `GridLineLevel` / `gridLineColourFor` / `gridLevelIsReadable` policy
(`Source/UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h`, see
[view](view.md#the-lanes-grid)) the clip lanes paint their own grid from, so the two surfaces can
never disagree on what is visible or how dark it is at a given zoom: the current snap division
(`GridLineLevel::Subdivision`, alpha 0.28 — only when it is finer than a beat, and `Snap::Off` has
no division at all), beats (`Beat`, 0.50), bars (`Bar`, 0.85), each lifted halfway toward the
background's contrasting colour before that alpha applies. Each level is dropped entirely when its
spacing falls under `kMinGridLinePixels` (3 px, `gridLevelIsReadable`), the same adaptive-density
idea the panel's own grid uses.

`visibleLineRange(spacingBeats)` is the ONE range computation `paintGridLines` and the
`getGridLineCountForTest` seam both walk, so the assertion can never drift from the paint. Changing
the snap selector repaints the roll (`TimelinePanelComponent`'s `snapCombo_.onChange`); no timer.

**Snap is magnetism, not visibility.** `currentGridBeats()` (snap-aware, `0.0` while the switch is
off) is read ONLY by code that snaps an edit; `drawnGridBeats()` (`divisionBeatsRaw` — the chosen
division regardless of the switch) is what `paintGridLines` draws. Sharing one function would erase
the sub-beat gridlines when snap is switched off, which is backwards: free-hand editing is exactly
when the user needs to see the grid they are placing notes against. Only `Snap::Off` — no division
chosen at all — genuinely has no sub-beat level; the beat and bar levels are unconditional either
way. Pinned by `PianoRollGridVisibilityTest`. Same rule, panel side:
[view](view.md#snap-is-magnetism-not-visibility).

## Rendering

Grid-row backgrounds alternate white/black-key tint (`colors.bg1` / `colors.surfaceHi` — the keys
column itself uses `colors.pianoKeyWhite` / `pianoKeyBlack`), a per-key or C-only label in the keys
column per `KeyLabelMode` (mono font via `juce::Font::getDefaultMonospacedFontName()`, resolved to
the theme's mono family by `AppLookAndFeel::getTypefaceForFont` — never a raw family string), and
the clip's span outside `[clipStart, clipEnd)` dimmed.

Notes are rounded rects whose fill and border colours come from the single resolver
`synth::ui::resolveNoteColour()` (`Source/UI/PianoRoll/NoteColour.h` — see
[`layout/colour-overrides.md`](../layout/colour-overrides.md#note-colours)): velocity brightens the
fill, a note the active
scale flags as outside it gets `noteOutOfScale` regardless of any per-pitch-class override, and
selected notes get a `noteSelected`-coloured border. Repaints happen only on doc/listener refresh,
interaction, and view-state changes — no timer.

## Select-tool gestures

Everything below is `EditTool::Select`'s table; the other five tools replace it entirely (see
**Edit tools**). Each previews locally — a member delta, length or velocity read back by `paint()`
through `effectiveGeometryFor()` — and commits ONCE via `AppUndoManager::recordTimelineChange` on
mouse-up, so a multi-note move, scrub or delete is one undo step. **Undo of a delete selects the notes it returns** (the
roll sees an undo or redo through `RestoreWatch`, diffs its note ids and glides the first returned note into view (at once under Reduce Motion); one
returned note is the focused note, so Alt+Left/Right and Delete act on it); a redo that deletes them again leaves nothing
selected, as Delete does. A paste, duplicate or edit from another view never takes the selection.

**An undo or redo that adds or removes notes moves them** (`NotePresence`): a returned note grows from its own middle
(110 ms, `easeOutBackGrow`) and a removed one shrinks into it (`easeInCubic`), with its velocity stick rising or
sinking alongside; reversing mid-way continues from the size drawn. A leaving note is drawn only, never hit. Reduce
Motion fades instead; Animations Off and a hidden roll land at once. Notes added or deleted directly land at once.

| Gesture | Effect |
|---|---|
| **Single click on empty grid** | DESELECTS (click-through). Creates nothing, writes no undo step |
| **Double-click on empty grid** | Creates ONE note: pitch from the row, start at the **left line of the grid cell clicked** (floor, never the nearest line; exactly where clicked when Snap is Off), length exactly **one snap division** (1 bar quantise → a 1-bar note; 1/4 → a quarter; 1/16 beat when Snap is Off), velocity 100, channel 1. Selected, one undo step. Snapping up past the clip's end steps back one division rather than creating nothing |
| **Drag from empty grid** | Marquee (intersection hit-test) — a plain drag REPLACES the selection; Shift or Cmd/Ctrl makes it additive. A press that never crosses the drag threshold is still just the deselect click above, the same deferred-click promotion the clip lanes use, and the roll has no drag-to-pan (scrolling is wheel-only). The box's first corner stays on the beat and pitch row it started on, so an edge scroll grows the box over what scrolls in |
| Click a note | Selects it; **Shift** toggles it in or out of the selection, **Cmd** adds it (never removes — the drag that may follow scrubs the whole selection) |
| Drag a note's body | Moves it plus every other selected note, by one shared snapped beat delta and one shared semitone delta |
| Drag within 5 px of a note's right edge | Resizes (trims) **every selected note** by one shared length delta, Snap-quantised. The grabbed note takes the pointer's own (snapped, division-floored) length; every other snapshotted note gets its OWN original length plus that delta, floored individually at `kMinNoteLengthBeats` — see **Multi-note resize**. Grabbing a note that is not in the selection replaces the selection with it, so it resizes alone |
| **Cmd**+drag on a note's right edge | The same resize with the grid BYPASSED: the note's end follows the RAW beat under the pointer and the floor drops to `kMinNoteLengthBeats`, for continuous sub-division trimming. Latched at mouse-down (`resizeUnquantized_`), never re-read from the live modifiers — a gesture must not change meaning half way through because Cmd was released. Composes with the multi-note rule: the delta the group takes is unquantized too. Tested BEFORE the Cmd body-move row below, since a right-edge hit is the more specific of the two Cmd gestures |
| Mouse-DOWN on any note | **Auditions it** — see **Note audition**. Every note-hit branch sounds the note (select, move, copy, resize, velocity scrub, even a Shift+click that deselects it), so "clicking a note plays it" never depends on which modifier is down |
| **Double-click a note** | Deletes it, one step — the standard DAW mirror of double-click-to-create |
| Delete / Backspace | Deletes the selection, one step; returns `false` when the selection is empty |
| Escape | Cancels an in-flight velocity-strip drag or any note drag first (move, copy, resize, velocity scrub, draw, marquee: nothing committed, no undo step); otherwise clears the selection; closes the roll when nothing is selected |
| **Cmd**+drag on a note's BODY | Moves it, and the rest of the selection, with the grid **BYPASSED** — the note follows the raw beat under the pointer. One modifier, one meaning: Cmd on a note says "do this smoothly", whichever part of it you grabbed. Latched at mouse-down (`moveUnquantized_`), never re-read from the live modifiers |
| **Cmd**+CLICK on a note (no drag) | Additive-select **toggle**: adds an unselected note, removes an already-selected one. Cmd+click and Cmd+drag are indistinguishable at mouse-down, so the note is ADDED immediately (the move needs it in the selection) and mouse-up completes the toggle *only if nothing moved* — the same deferred-classification trick `pendingEmptyClick_` uses for the empty-grid press. A Cmd+drag therefore never deselects what it is moving |
| **Ctrl**+vertical-drag on a note (macOS) / **Ctrl+Alt**+vertical-drag (Windows, Linux) | Scrubs velocity, ~1/px, clamped to `[1, 127]` independently per note (a multi-selection scrubs all by the same delta). Off Cmd because Cmd means "unsnapped" on both halves of a note, and one modifier meaning "smooth" on the right edge and "change the volume" two pixels to its left is ambiguous; off Option because Option is the copy drag below. The chord is `isVelocityScrubChord` (`PianoRollInternal.h`): `(ctrl && !command) \|\| (ctrl && alt)` — on macOS JUCE's `isCommandDown()` is Cmd and `isCtrlDown()` is Ctrl, so plain Ctrl matches; on Windows/Linux Cmd IS Ctrl, so plain Ctrl is the unsnapped move and the scrub is Ctrl+Alt. Tested BEFORE the Cmd and Option branches. Still additive, never a toggle |
| **Option**+drag on a note's BODY | **Copy drag**: the originals stay put at full opacity and a ghost of the grabbed note (or of the whole selection when it is part of it; otherwise the grabbed note becomes the selection first) follows the pointer through the same move machinery — shared snap, row snapping, edge auto-scroll. The ghost is a raised surface (~0.85 opacity, 1 px accent border, soft shadow). Release commits the copies at the dropped positions in ONE undo step (built and committed through the clipboard's `buildPastedNotes`/`commitPastedNotes`, so muted/channel/velocity carry over and clip-edge clipping is a paste's) and **selects the copies**; zero net movement commits nothing. Option is re-read on every drag event (and on a bare key change via `modifierKeysChanged`, and on every display frame of the drag, so a still pointer needs no event), so pressing or releasing it mid-drag flips copy and move in place without restarting the drag. **Esc** cancels a copy or a move drag: nothing is committed and there is no undo step. The cursor is the copy cursor while copying. The right edge is unaffected (Option there is a plain resize). On drop the ghost's raised look eases out over 140 ms (easeOutCubic); on Esc a copy ghost flies back to its origin and fades over 140 ms (easeInCubic), on the roll's existing VBlank updater — see `PianoRollCopyDrag.cpp` |
| **Quantise** chip (or the bare `Q` key) | **One-shot quantise**: snaps the SELECTED notes' starts to the chosen division (per-note `moveNote`, one mutation lambda — `TimelineDoc::quantiseNotes` has no note-subset overload); with **nothing selected it quantises every note in the clip** via `quantiseNotes` directly. Reads `divisionBeatsRaw()`, so it works even while snap is off — cleaning up free-hand notes is its whole point. Flashes on every press, and writes NO undo step when the clip is already quantised, since `recordTimelineChange` drops no-op mutations |
| **Quantise Length** chip (or `Alt+Q`) | **Quantise selected note LENGTHS to the grid** — the length twin of bare `Q`: same selection-vs-all branching (per-note `resizeNote` in one mutation lambda when something is selected, `TimelineDoc::quantiseNoteLengths` directly when nothing is), same `divisionBeatsRaw()` grid source, same `isQuantiseEnabled()` gate. Rounds each note's `lengthBeats` to the nearest positive multiple of the grid, **floored at one grid unit so a note can never become zero-length**. Flashes on every press |
| **Fit notes to key** chip (or `Option+Shift+Q`; the chip enum and action id keep the name Quantise Pitches) | **Fit notes to the clip's key** (its own key, or the song key it follows): `quantisePitchesToActiveScale()` snaps the selected notes' PITCHES — or every note in the clip when nothing is selected — via `MusicalScale::snapPitch`, leaving starts and the selection untouched. An ACTION chip, never lit, but painted dimmed (`isPitchQuantiseEnabled()`) when it would do nothing: no key for this clip (neither its own nor the song's), or an empty clip. A click with no key is silently inert; the KEY changes nothing and says "No key set" in the roll. **This chip is its ONLY entry point** besides the key |
| **Show Only Scale Notes** chip (or `Option+S`) | Toggles the pitch-ROW filter for the open clip (`toggleScaleFilter()`): out-of-scale rows collapse out of the grid, and ↑/↓ start stepping by scale degree. A toggle, so it paints lit; dimmed with no scale chosen, though the flag is still remembered — arm it first, pick the scale second. See [scale-assist](scale-assist.md#show-only-scale-notes-has-one-writer) |
| `J` key | **Toggles grid magnetism** — flips the shared `TimelineViewState::snapEnabled`, so it switches off and on everywhere (roll, clip lanes, ruler) while the chosen division survives underneath. The key is the SHARED `timelineSnapToggle`, not a piano-roll duplicate of it. A view-state toggle, never a document edit — no undo step. Fires `onSnapToggled` so the panel persists the choice and repaints the other grid painters. **Magnetism only — the grid stays drawn** |

The roll has no Snap chip of its own: the timeline toolbar's Snap button reads and writes this SAME
shared flag by reference (`PianoRollComponent.h`'s `viewState_` member is commented "shared: SNAP
ONLY"), not two synced copies, and the roll is always shown as a child of `TimelinePanelComponent`
with no standalone mode that would leave that toolbar behind. The timeline chip and the `J` key are
full coverage.

**Creating a note is the double-click.** A single click on empty grid is a plain deselect, and a
drag from empty grid is the marquee (plain replaces, Shift or Cmd adds); neither draws a note. JUCE dispatches `mouseDoubleClick` from `internalMouseUp` — i.e. AFTER the
second `mouseDown`/`mouseUp` pair — so the deselect, or the select-a-note, has already happened by
the time the create or delete runs; the double-click is the last word either way.

## Note right-click menu

A true right-button press on a note (Ctrl+click stays the velocity-scrub chord) opens a menu holding "Ask Synthy about
this"; Shift+F10 opens it beside the focused note. Picking the item selects the note unless it is in the selection
already (a multi-selection stays whole), opens the AI panel and shows the notes as a chip
([selection as context](../ai/chat-component.md#selection-as-context)). With no AI panel wired the menu is empty and none
opens. `buildNoteContextMenu` builds it; `pianoroll::showNoteMenu` shows it, and tests take the menu with
`pianoroll::noteMenuHookForTest` instead of a real popup.

## Play clip

The header has the same "Play clip" button as the [drum machine](drum-machine.md#play-clip), after the view switch and
before the chips, at the same x on a Drum Kit track. Both are one control (`Source/UI/Layout/ClipLoopPreview`): words,
shortcut (`drumMachinePlayClip`, ⇧Space on a Mac, from the grid and from every header control), lit state, and the
cross-fade between the song's playhead line and the loop's. Plain Space ends a running or waiting loop and leaves
nothing playing; with no loop it is the song's play key. The loop stops when
the song starts playing, the roll closes, opens another clip, switches to the drum machine or the project changes;
Play clip with the song playing stops the song and loops the clip (see [the drum machine's](drum-machine.md#play-clip)
rules, which are the same).

## Functions: the everyday note fixes

The **Functions** chip (Shift+F, `pianoRollMidiFunctions`; from any focus while the roll is on screen, see
[where a key acts](../control/shortcuts-key-scope.md)), right after Groove, opens a menu of the fixes anyone reaches
for after playing or importing a part: **Legato** (each note is stretched, or shortened, to the next note's start; notes
that start together count as one place and the last note stays), **Fixed length** (the grid step, 1/16 to a whole note),
**Transpose** (up or down 1 to 7 semitones or 12), **Scale velocity** (50 to 150%, kept inside 1 to 127), **Set
velocity** (32 to 127), **Delete overlapping notes** (of two notes of one pitch where the later starts before the
earlier ends, the later goes) and **Delete duplicate notes** (same pitch and start, the later goes). These act on the
selected notes, or every note when none is selected, like Quantise, and each pick is ONE undo step (`performMidiFunction`
in `PianoRollMidiFunctions.cpp`: `moveNote`, `resizeNote`, `setNoteVelocity` and `removeNote` in one
`recordTimelineChange`; linked clips share the result through the usual sync).

Below them are the fixes of [Fix clip](clips.md#fix-clip), on the whole clip whatever is selected: **Clean up short
notes**, **Fix octave jumps**, **Quantise amount...** (a panel at the chip: how far each note goes to the grid, 0 to
100%, drawn as dashed notes and [heard](#hearing-a-change-before-it-is-made); Apply is one undo step, Cancel and Esc change
nothing) and **Back to original take**. A
row that would help has a dot and the number of notes it would change, a row with nothing to do is dimmed, and the row
under the pointer or the arrow keys shows its result as dashed notes (`PianoRollFixes`).

The maths is pure, in `Timeline/MidiFunctions.h` (`plan()` answers what each target note becomes; the notes outside the
targets are never read as neighbours). Six verbs are also rebindable actions, unbound by default and in the command
palette (greyed out with no roll open): `pianoRollLegato`, `pianoRollFixedLength` (grid step),
`pianoRollDeleteOverlaps`, `pianoRollDeleteDuplicates`, `pianoRollVelocityUp` and `pianoRollVelocityDown` (110% and 90%);
transposing by one row keeps the arrow keys.

Motion: the notes' geometry is final at once and the drawn start, length and pitch trail it, easing over 160 ms
(`NoteGlide`, a `KeyedTween` pair, the same glide an undo or redo of any of these takes). A drag commit, a nudge and
every other live edit land plain, and Reduce Motion or Animations Off land every glide plain. A note the pick deletes is gone
at once, as with the Delete key (an undo or redo of it grows or shrinks it, below); a velocity change repaints at once (the velocity strip's own glide runs on undo only).

## Groove: swing, timing drift and another clip's feel

The **Groove** chip (Shift+Q, `pianoRollQuantiseGroove`; from any focus while the roll is on screen) opens one panel
directly under it (`Groove/GroovePanel.h`, a popover that grows out of the chip). Three tabs, one at a time: **Swing**
(off-beats land later), **Timing drift** (each note a little early or late) and **Clip feel** (the timing of another
clip; greyed, its tooltip saying why, when no other clip has notes). Below them: the grid the mode goes by ("1/8, follows
Snap"), or for Clip feel **From** (the source, "track: clip"; clips linked to the open one are left out) and a line
saying what copying it does; **Amount** (0 to 100% in steps of 5, each mode keeping its own); **Preview sound**; and
**Cancel** / **Apply**. The panel opens on the mode and amounts used last.

While it is open nothing in the document changes. A dashed outline shows where each moving note lands (the selected
notes, or every note when none is selected) and the change is [heard](#hearing-a-change-before-it-is-made). Outlines,
sound and Apply all use one list, `GrooveState::moves`, worked out once per change of the panel (`grooveMoves` in
`PianoRollGroove.cpp`), so they cannot disagree. Apply (or Return) snaps the notes to the grid and moves them, as ONE
undo step, and they glide to their places. Cancel, Esc, a click away, an undo, closing the clip and opening another
change nothing.

Keyboard: it opens with the focus on the tabs (Left and Right change the mode), Tab walks the controls in order and the
arrows change the amount. Motion: the outlines travel between amounts and fade in and out in 140 ms (`GrooveGhosts`; under
Reduce Motion they only fade), the rows of the modes cross-fade and the Amount slides to the mode's own value.

The maths is `Timeline/GrooveMath.h`, the same definitions the drum machine's playback uses: swing is the drum Swing
field's scale (0% straight, 100% = stored 0.75, so 60% puts an off-beat at 65% of its pair), pushing every odd step of
the grid later, so **swing needs the grid to be the off-beat's own division** (straight eighths want the 1/8 grid; on
1/16 they all sit on even steps and stay put). Timing drift moves a note by up to 8% of a grid step times the amount,
drawn from the roll's seedable `humanizeRandom_`: one draw per note when the panel opens, scaled by the Amount, so moving
the slider scales the same drift and opening the panel again draws a new one.

**Whatever the grid, notes are never merged or reordered** (`groovedStarts`): a note snaps to its nearest line only
while it is the nearest note to that line; a second, different start that would land there stays where it is, notes
sharing a start (a chord) move together, and a move that would carry a note onto or past its neighbour is cut short.

**Clip feel** copies timing only (no velocity). Its grid is read from the source clip, never from the Snap
setting (`feelGridOf`): the coarsest of 1/4, 1/8, 1/16, 1/32 (then 1/8T and 1/16T) on which its notes keep their own
line and sit close to it, unless a finer grid fits at least 15% of a step better. The feel is, per grid slot, the mean
distance of the source's notes from that line, repeating over a longer clip. Straight eighths take a shuffled clip's
feel the same way on every roll grid. The Amount scales the whole move, the snap included, so 0% moves nothing.

Unlike the drum machine's Swing and Humanise fields, which are applied at playback
and never written into notes, this writes the notes because the user asked for it here; it never touches `Clip::swing`
or `Clip::humanise`.

## Hearing a change before it is made

The Groove panel and the Quantise amount panel share one switch, **Preview sound** (`PreviewSoundRow`, the setting
`previewSoundInPanels`, saved, on at first; not the roll's "hear notes while editing"). While it is on, what the panel
offers is played from the moment it opens (`SoundPreview`, owned by `PianoRollFixes`):

- **Song stopped:** the clip loops while the panel is open. The loop stops with the panel, unless Play clip was already
  running it. **Song playing:** it keeps playing, with the change in it.
- **A dragged slider** is heard as it moves, a new change at most every 60 ms and the last one always.
- **Switched off,** the clip sounds as it is at once (and a loop the panel started stops); the outlines stay.
- **A track that is muted, soloed away, frozen or plays nothing** has a line under the switch that says so.

Only the published timeline has the change, never the document, a bounce, a stem, a render or a freeze
([Trying an edit out](../architecture/timeline.md#trying-an-edit-out)). It ends the moment the panel starts to close
(`PopoverContent::onPopoverLeaving`), before the fade; on Apply right after the notes are written, so there is no gap in
the sound; and with the clip: closing it, opening another, or a document replaced under it.

## Header chips

**Nine** drawn chips — not child `juce::Button`s; they are painted shapes hit-tested by position,
`HeaderButtonId` — left to right: **"Clips"** (back), **Quantise**, **Quantise Length**, **Quantise
Pitches**, **"Groove"**, **"Functions"**, **"Scale"**, **Show Only Scale Notes**, **"Velocity"**, **"Humanize"**. The three
quantise verbs (position, length, pitch) and **Groove** are grouped together in that order. Right after
"Humanize" sits the velocity value box, a real child control (see **Velocity strip**).

On a clip of a Drum Kit track the header also shows the **"Drum machine | Piano roll" switch** after "Clips" (a
`CardSegmentedSwitch`, not a chip), the same one the [drum machine](drum-machine.md) has, with "Piano roll" lit. It
takes the same x, width and height as there: the timeline panel hands the drum toolbar's rect to the roll
(`setViewSwitchSlot`). A header too narrow for the controls after it moves the switch left, towards "Clips". Return or
a click on "Drum machine" opens the same clip in the drum machine (focus on the switch stays on the switch); other clips show no switch.

Each is a `juce::Rectangle<int>` member carved in `resized()` and resolved through the single seam
`headerButtonBoundsFor(which)`, which `updateHeaderButtonHover()` and `paintHeader()`'s hover wash
BOTH read — compute them separately and the lit rect drifts from the clickable one.

Every chip does exactly ONE thing on a plain click; there are no modifier variants in the header at
all. The GAPS carry meaning: 4 px between groups, 2 px within one, so "the three quantise verbs"
reads as a cluster and "scale plus its row filter" as another.

**Scale**, **Show Only Scale Notes** and **Velocity** are toggles and paint lit while on; the
rest are actions and merely dim when they would be a no-op. **Quantise** and **Quantise Length**
additionally flash on every press, sharing the same `isQuantiseEnabled()` gate; **Quantise
Pitches** does not, because it is silently a no-op with no scale chosen, matching its own dim.

The flash is a **one-shot** `juce::Timer` (`kQuantiseFlashMs` = 120; `timerCallback()` stops the
timer on its first call) repainting only the chip's own rect — bounded, never a running animation,
per `Source/UI/CLAUDE.md`'s repaint invariant. Tooltips are served by `juce::TooltipClient` resolved
by position (`getTooltipFor(Point<int>)`), since the header's buttons are drawn shapes.

**Four chips carry drawn vector glyphs rather than letters**, because a bare "Q" for length- or
pitch-quantise says nothing about which quantise verb it is. All four are pure `juce::Path` /
`fillRect` drawing against the chip's rect, in a colour the caller derives from the fill it
actually painted, so they stay legible on resting, hover and lit fills in every theme. No font and
no `IconLibrary` entry is involved — the same "draw it, don't asset it" rule the back arrow
follows:

| Chip | Glyph | Why it reads |
|---|---|---|
| Quantise | Two small blocks landed flush on two faint **vertical** gridlines, vertically staggered | The axis IS the meaning: this verb moves notes horizontally in time, so the grid it snaps to is vertical. Staggering the pair reads as two notes rather than one bar |
| Quantise Length | ONE wider block whose **trailing (right)** edge snaps onto a single faint vertical gridline, with a short arrow pushing that edge onto the line | Deliberately not the Quantise glyph rotated or restyled: one block instead of two, and the marked edge is the block's END rather than its START, since this verb resizes a note rather than moving it |
| Fit notes to key | A **note head** on the lowest of three faint **horizontal** rows, with a down arrow pushing it there | The same "snapped onto the grid" idea rotated 90°, which is exactly the difference between the two verbs — so they are tellable apart without the tooltip |
| Show Only Scale Notes | A **funnel** | The one mark that reads as "filter" everywhere. Deliberately not an eye (the rows are *removed from the row mapping*, not merely hidden) and not a keyboard (indistinguishable from the keys column two pixels below) |

"Scale" keeps its word: it is the one label here naming a NOUN (a panel) rather than a verb, and a
glyph for "the scale picker" would be a guess. Every tooltip is rebuilt per query through
`synth::shortcutHintFor` (`quantiseTooltipText()` / `quantiseLengthTooltipText()` /
`quantisePitchTooltipText()` / `scaleTooltipText()` / `scaleFilterTooltipText()`), so a rebind shows
up the very next time it is asked for, with no cache and no listener.

## Velocity strip

A 64 px strip (`PianoRollVelocityLane::kDefaultHeight`) under the grid with **one stick per note**
at the note's start x, its height the velocity (1 at the bottom, 127 at the top), coloured like the
note (the host resolves it through the same `resolveNoteColourFor` the grid uses; selected sticks
take `noteSelected`). The gutter at its left (`leftGutterWidth()`, so it tracks the Scale Assist
panel) shows a 127 / 64 / 1 scale under the keys column, and the sticks' x comes from the roll's
own `beatToX`, so a stick sits exactly under its note's left edge at every zoom and with the panel
open. The value shows beside a stick while it is hovered or dragged, fading in and out rather than
popping (see **Readout fade** below).

An undo or redo that changes velocities eases the sticks, and the notes' colour in the grid with them, to the restored
values over 160 ms (`PianoRollVelocityLane::syncVelocities`; [undo glide](../layout/undo-glide.md)); an edit made with
the strip lands at once.

The strip is a stack of lanes: the one whose chip shows Velocity draws the sticks, the others draw MIDI controller
curves, and lanes are added and removed from the gutter: see [controller lanes](controller-lanes.md).

**Resizing.** Drag a lane's top edge (the shared `PanelResizeHandle`, a 5 px child of each lane
that shows the up/down resize cursor) to make that lane taller or shorter; the lanes below stay put and the ones above
move up. A lane is at least 44 px (`PianoRollVelocityLane::kMinHeight`, room for its chip and buttons) and the whole
strip at most half of the editor's canvas band (every lane scales by the same factor past it), re-clamped at
every layout so a shorter roll never keeps a strip that swallows the grid; the grid, keys column
and Scale Assist panel follow it live. The strip's height is remembered under `pianoRollVelocityLaneHeight` and each
lane's under `pianoRollControllerLanes` in the roll's properties file, written when the drag is released (a click that
does not move writes nothing). The clamp is the pure `velocitylane::clampLaneHeight`. The plot keeps 8 px of padding
above the 127 line so a full-velocity head sits below the handle.

**Cursor.** With the **Draw** tool active the strip shows the same pen cursor as the grid (a child
component does not inherit the roll's cursor, so `applyToolCursor()` sets it on the lane too);
under every other tool it keeps the arrow.

**Readout fade.** The value beside a stick fades in when a stick is first hovered (160 ms
`easeOutCubic`) and out when the pointer leaves it (110 ms `easeInCubic`), retargeting from the
current opacity, and slides about 4 px out of the stick head as it does. Moving from one stick
straight to another, or editing, just moves the label at the current opacity (a press makes it fully
opaque at once). Headless (not showing), it lands at opacity 1 / 0 immediately.

**The strip is a collaborator, not more roll.** `PianoRollVelocityLane`
(`Source/UI/PianoRoll/VelocityLane/`) owns painting, hit-testing, the readout and the per-gesture
drag state and preview values; it reads and writes only through its `Host` — a stick provider (id,
x, velocity, selected, colour), `gutterWidth`, `isDrawToolActive`, and `onPreview` / `onCommit` /
`onCancel`. `PianoRollVelocity.cpp` is the roll's side of that seam. The pure maths (y <-> velocity,
which stick a press grabs, the pen/ramp line values, humanize) is free functions in
`VelocityLaneMath.h`, unit-tested without a component.

| Gesture in the strip | Effect |
|---|---|
| Drag starting **on a stick** (within 5 px of its x; a chord's sticks share an x, so the head nearest the pointer's y wins) — unselected note | Sets that one note's velocity **absolutely** from the pointer's y, from the press onwards |
| The same on a **selected** note | Every selected note moves by the **same delta** (the pointer's travel in velocity units since the press, so nothing jumps on the press), each clamped to 1..127 on its own |
| Drag starting on **empty strip** | **Pen**: every stick the stroke crosses takes the stroke's value at that x. Each mouse segment is interpolated, so a fast stroke skips no stick; chord notes at one x all take the value. With a selection, only selected notes are touched |
| **Shift**+drag | **Ramp**: a straight line from the press point to the pointer across the sticks between (selection-restricted likewise); shrinking it back returns the notes it no longer spans to their own values |
| Any drag while the **Draw** tool is active | A pen stroke, even on a stick |
| **Escape** mid-drag | Cancels: nothing committed, no undo step. The strip takes focus on a press so Escape reaches it; the roll's own Escape branch cancels a strip drag first too, before it would clear the selection |

Precedence at the press, first match wins: Draw tool, Shift, a stick under the pointer, empty strip.

**A pen or ramp follows the view.** Held at the strip's left or right edge, a pen stroke or a ramp scrolls the roll
sideways on the roll's own edge timer (never up or down: the strip sits under the grid), faster nearer the edge. Each
tick shifts the gesture's anchor by the scroll and re-runs it at the still pointer, so a ramp stays anchored to the
note it began on and reaches the notes that scroll in, and a pen sets every note that passes under it. Release and
Escape stop it, and the gesture stays one undo step. A stick drag only changes a value and never scrolls.

**Preview and commit.** While dragging, the notes in the grid recolour live: the gesture's values
reach the roll as a per-note override map (`velocityPreview_`, NoteId -> velocity) that
`effectiveGeometryFor` applies, so `paintNote`'s `resolveNoteColourFor` and the sticks read the
same value. It is cleared on commit and on cancel. Release commits only the notes whose value
changed, exactly like the Ctrl-drag velocity scrub: one `recordTimelineChange` around every
`setNoteVelocity`, so a gesture is **one undo step** however many notes it touched, and a gesture
that ends where it started writes nothing. The Ctrl-drag scrub on notes is unchanged, and its
preview moves the sticks too, since they read `effectiveGeometryFor`.

**Toolbar.** The **Velocity** chip shows or hides the strip and paints lit while it is shown. The
Velocity chip, the Humanize chip and the value box sit inside ONE rounded frame (theme `border`
outline, 2 px inner padding), and a muted "Set" caption sits inside it right before the box, so the
group reads "Velocity  Humanize  Set [ 100 ]". The frame and caption are painted only; hit-testing
still uses the chips' own bounds. The **value box** (a `juce::TextEditor` right after the caption, titled "Velocity of selected notes"
for screen readers) shows the selected notes' common velocity — blank with nothing selected, an em
dash when they differ — kept current through `NoteSelectionModel::onChange`, which fires on every
real selection change from any path. Typing 1..127 and pressing Return sets the selected notes, or
every note in the clip when none is selected, as one undo step; anything else is rejected and the
box reverts (Escape and losing focus revert too). The **Humanize** chip opens a menu — Humanize
±5 / ±10 / ±20 — that adds a random offset in [-N, +N] to each target note (selection, else every
note), clamped to 1..127, one undo step. The random source is the roll's own `juce::Random`;
`setHumanizeRandomSeed` makes it deterministic for tests.

**Slide.** Showing and hiding the strip slides it like the Scale Assist panel: the same 200 ms
`easeInOutCubic` tween on one `AnimationDriver`, retargeting from the current progress on a mid-flight
toggle, landing at once when the roll is not on screen. `VelocityLaneSlide` holds the progress p; the
grid gives up `round(p * full)` px at the bottom (`canvasBottom()` follows every frame) while the
strip keeps its FULL height with its top at the grid's bottom, so it rises from the roll's bottom
edge with its content revealed, clipped by the parent rather than squashed. The strip stays visible
for the whole slide and is hidden only when a close finishes; a gesture in flight is cancelled when
a close starts. A restore from the properties file never animates.

**Visibility.** Shown by default. The chip and the rebindable `pianoRollToggleVelocityLane`
shortcut (a real Ctrl+V on macOS, Cmd+Shift+V elsewhere — see
[shortcuts](../control/shortcuts.md#piano-roll)) toggle it; hiding it mid-drag cancels the drag.
The state is remembered in the properties file under `"pianoRollVelocityLaneVisible"` (absent =
shown), restored by `setPropertiesFile`; with no properties file it is session-only.

## Note audition

**Hear notes while editing** (`Source/UI/Layout/HearNotes`, user setting `hearNotesWhileEditing`, on by default, one
setting for every project and every note editor) is a lit speaker toggle in the piano roll's header, the drum machine's
header and the step grid's tools row; it is also a Preferences switch and a Cmd+K entry. With it on, every edit that
adds or moves a note sounds it: here a double-click or Draw-tool add, a press or drag on a note, an arrow-key move, and
a paste or duplicate; an edit with no button held releases the note after 300 ms. With it off none of these sound. Only
note-ons are gated, never note-offs. The keys column always plays: pressing a key edits nothing.
`Tests/UI/NoteEditing/HearNotesTests.cpp` lists every editor's gestures; a new one adds a row there.

"Clicking a note plays it." `PianoRollComponent::onAuditionNote(int pitch, float velocity01, bool
on)` fires `true` on a mouse-down that hits a note (Select tool only — an Erase, Mute, Split or
Glue click is not a request to hear the note it is about to change), `false` on the release, and a
**noteOff/noteOn PAIR** whenever a Move drag carries the grabbed note onto a different pitch, so
dragging up a scale sounds like dragging up a scale. Only the grabbed note sounds, never the whole
multi-selection, and the retrigger is gated on the pitch actually changing — resolved through the
same `rowShiftedPitch` the drawn preview uses — so a horizontal drag inside one row costs nothing.

The roll deliberately knows nothing about the graph, the transport, or which modules a track plays
through: it emits a pitch, a normalised velocity and an on/off edge, which is what keeps the
surface headless-testable (every audition test is a callback count). The wiring is three hops, and
each one only adds what it alone knows.

**1. `TimelinePanelComponent`** resolves WHICH TRACK from the edited clip
(`TimelineDoc::getTrackForClip`) — the roll's callback carries no clip or track on purpose — and
calls `TrackHeaderHost::auditionTrackNote(trackId, pitch, velocity, on)`.

**The two edges are handled asymmetrically, and that asymmetry IS the correctness argument.** A
note-ON is disposable: no host, no doc, roll closed, or an unresolvable track all just mean
silence. A note-OFF is not — an audition note is exempt from every positional flush downstream, so
a dropped off hangs the note until the node is bypassed. So the track resolved for the ON is
**latched** (`auditionTrackLatch_`), and the matching OFF is routed to that latched track
**unconditionally**, never re-resolved. Between the two edges the edited clip can be deleted, the
roll can close, or a *different* clip can open — re-resolving would drop the off in the first two
cases and send it to the **wrong track** in the third. The latch holds at most one note (the roll
sounds one at a time and always emits its own off before a retrigger's on) and is cleared on the
off; an unmatched off — one whose ON was refused because the roll was closed — forwards nothing,
since a stray off could cut a timeline note of the same pitch short.

The same hazard is why `PianoRollComponent::closeRoll()` calls `stopAudition()` **before** clearing
`clipId_`, matching `openClip()`'s order: clearing first makes `isOpen()` false while the teardown
note-off is still in flight, and the panel drops it. Both halves are pinned by
`PianoRollAuditionIntegrationTest`, which drives the whole chain through a real
`TimelinePanelComponent` and a recording `TrackHeaderHost`. That distinction matters — the
roll-only audition tests wire `onAuditionNote` straight to a recorder, so they cannot see this half
of the contract at all.

**2. `MainComponent`** — the only object that owns the doc and the graph at once — resolves
`track->bindingUuid` → the live node via `findNodeByUuid`, downcasts to
`TimelineMidiSourceModule`, and pushes.

**3. `TimelineMidiSourceModule::pushAuditionNote()`** (Core) hands the event to the audio thread.

**That last hop is the whole point of the design.** A track's MIDI destinations are graph
connections whose SOURCE is its Track In node's MIDI output
(`MainComponent::setMidiDestinationConnected`), so a note emitted from that node reaches exactly
the modules the clip's notes reach — by construction, with no second copy of the destination list
to keep in sync. Injecting anywhere else, e.g. `AudioEngine`'s own `midiMessageCollector`, would
reach the global MIDI-in path instead, and the preview would play the wrong instrument or nothing.

The hand-off is a fixed-capacity `juce::AbstractFifo` of POD events plus a slot array —
`TransportService`'s command-FIFO idiom — drained once per block at the top of `processBlock`: no
lock, no allocation and no logging on the audio thread, and a full FIFO **drops** the event rather
than blocking. An auditioned note is parked in the module's existing held-note table with an
**infinite end beat**, which is what keeps `emitRange`'s end-beat release scan from ever touching
it and what distinguishes it from a timeline note. Two consequences worth stating:

- **A preview survives a stop, a locate and a loop wrap.** Those flushes go through
  `flushTimelineNotes()` (non-audition notes only): they say something about where the transport
  is, and audition is not on the transport's clock. It is not gated on track mute or solo either —
  a preview is a MONITOR path, like clicking a key on a MIDI Keyboard module.
- **Bypass is the one thing that does take it with it**, because a bypassed source emits nothing
  and a queued note-off would never be delivered. The first bypassed block releases whatever is
  held (`flushActiveNotes()`, which releases everything) and anything pushed while bypassed is
  discarded rather than replayed on resume.

On the UI side the contract is the one a stuck note would violate: **exactly one `false` follows
every `true`**, emitted from mouse-up, from a gesture cancelled by a tool switch, from `openClip` /
`closeRoll`, from `visibilityChanged` (a component hidden mid-drag never gets a mouse-up — the
sharpest case) and from the destructor. `stopAudition()` is a no-op when nothing is sounding, which
is what lets every one of those paths call it unconditionally.

## Multi-note resize

The resize gesture snapshots `resizeNotes_` at mouse-down exactly the way the Move and
velocity-scrub previews snapshot `dragNotes_`, and previews through one shared
`previewLengthDelta_`. `resizePreviewLengthFor(origin)` is the single function the live preview and
the mouse-up commit both go through, so what is written can never disagree with what was drawn; the
commit is ONE `recordTimelineChange` however many notes it touches.

**The resize has no clip-length clamp** — that is what makes dragging a note out past the clip's
end possible at all. On mouse-up, if any resized note now ends past `clip->lengthBeats`, the roll
raises `promptExtendClipToFitNotes(clipId, maxEnd)`: an **async** `juce::AlertWindow` (never a
modal loop — the mouse-up is still unwinding) guarded by a `Component::SafePointer`, offering
**Extend** / **Keep**. It is a `protected virtual`, the same test seam `requestRepaintStrip` is,
because a headless run has no message loop to answer a real alert with; the answer itself is
handled by `applyExtendPromptAnswer(clipId, length, extend)`, factored out of the alert's callback
so the real answer path is one line there and fully covered by tests.

**The overrunning CLIP ID is captured at prompt time and carried through the answer** — the answer
never reads the live `clipId_`, which is why `extendClipTo` takes the id as a parameter. A modal
window blocks user *input*, not the message thread: an AI action, an undo/redo or a timer can
`openClip()` a different clip while the alert is up, so re-deriving the target at answer time would
silently grow *whichever clip happened to be open*, a direct violation of the "the clip is not
grown behind the user's back" guarantee. A captured id that no longer resolves — the clip was
deleted while the alert was up — is a silent no-op, not a crash and not a resurrection. Pinned by
`PianoRollResizeTest.ExtendAnswerActsOnTheCapturedClipNotWhicheverIsOpenNow` and
`…ExtendAnswerForADeletedClipIsANoOp`.

- **Extend** → `extendClipTo(capturedClipId, maxEnd)` → `TimelineDoc::resizeClip` in its **own**
  undo step, deliberately not merged with the resize that provoked it: the user answered a second
  question, and undo should take them back one answer at a time.
- **Keep** → the notes stay overrunning, and that is safe rather than merely tolerated:
  `TimelineSnapshot::buildFrom` clamps every emitted event's end to the clip's end and drops any
  note whose start is at or past it, so the overrun is **inaudible**. Pinned by
  `PianoRollResizeTest.OverrunNotesAreTruncatedByTheSnapshotSoKeepingThemIsInaudible`.

## Edit tools

The panel's **Range** tool has no meaning inside one clip, so `setActiveTool` takes it as Select
(see [edit-tools](edit-tools.md#numbering)). `handleToolMouseDown(pos)` routes every other
non-Select tool exactly the way
`TimelineClipLaneArea::handleToolMouseDown` does for clips: Split, Glue, Erase and Mute act on a
single click and hit-test a note first — a click on empty grid with one of these four held does
nothing, no deselect, no marquee.

- `performSplit(id, pos)` cuts at the snapped, CLIP-relative beat under the pointer via
  `splitBeatFor`, which returns `nullopt` (no-op) unless the cut leaves at least
  `kMinNoteLengthBeats` on BOTH sides — a split that would leave a sliver on either side would
  silently mean "resize to nothing" instead of "split".
- `performGlue(id)` absorbs the next note of the **same pitch** via `glueCandidateFor` — the
  smallest `startBeat` at or after the clicked note's own end. Gaps ARE bridged (the glued note
  runs from the clicked note's start to the absorbed note's end), which is what makes gluing a
  staccato pair into one sustained note possible at all.
- `performErase(id)` deletes it.
- `performMuteToggle(id)` flips `MidiNote::muted` (`TimelineDoc::setNoteMuted`). A muted note is
  **desaturated and dimmed**, fill and border alike (`NoteColour.h`'s `kMutedNoteSaturation` = 0.3
  and `kMutedNoteAlpha` = 0.45, applied by `resolveNoteColour` on top of whichever fill won),
  straight from the doc's flag. It dims rather than changes hue — the same treatment
  `TrackColour.h` gives a muted track — so a muted note stays identifiable while reading as "off".
  A note inside a muted clip already contributes nothing to the run (`TimelineSnapshot` excludes
  the whole clip), so a note's own mute only matters inside an unmuted clip.

**Draw** anchors on the left line of the cell under a mousedown (the same rule as the double-click, one shared `computeNewNoteAnchor`), grows a length preview on drag
(`getDrawPreviewLengthForTest()`), and on release either creates the dragged-length note or — for a
press that never dragged — falls back to the SAME one-note-per-division gesture the Select tool's
double-click-on-empty-grid performs.

The Split tool's hover preview (the clip-relative cut beat under the pointer) repaints only through
its own seam, `requestRepaintPreviewStrip`, never the playhead's `requestRepaintStrip` — a hover
that repainted the playhead's strip would be a bug, not a rounding difference, which is why the two
are separate virtuals a test can count independently.

## Note clipboard

`PianoRollComponent` owns its OWN clipboard (`ClipboardNote`, distinct from
`TimelineClipLaneArea`'s clip clipboard) as a MEMBER — it deliberately outlives `openClip()`, so
"copy here, open another clip, paste there" works.

Each entry stores its offset **relative to the earliest selected note**, not an absolute or
clip-relative beat, which is what lets a copied block survive being pasted into a different clip at
a different position: the block keeps its internal shape and only its anchor moves. Every field a
note carries is captured, `muted` included — a muted note pastes back muted, the same way a split
or a duplicate carries the flag.

- `copySelectedNotes()` captures the selection; `canPasteNotes()` is true only with a non-empty
  clipboard AND an open clip, since a roll with nothing open has nowhere to put the block.
- `pasteNotesAtPlayhead()` anchors the block at the snapped, CLIP-relative playhead position when
  it lands inside `[0, clip length)`, else at `0.0` — a playhead parked outside the edited clip
  still pastes something visible rather than nothing. `MainComponent::perform` **primes** the
  playhead immediately before pasting (`setPlayheadBeat(transport.getPositionSnapshot().ppq)`): the
  roll only has a playhead position because the overlay PUSHES one via `setPlayheadBeat` while
  playing, so a stopped transport would otherwise paste at whatever beat playback last stopped
  pushing rather than under the position the user can actually see. `buildPastedNotes` applies the
  same clip-window policy every edit here does: a note landing at or after the clip's end is
  skipped, one that would overrun it is clamped, and one with less than `kMinNoteLengthBeats` of
  room left is skipped rather than shrunk below the editor's floor.
- `duplicateSelectedNotes()` copies the selection to immediately after its own span (`max end - min
  start`, same pitches), one undo step, selects the copies — and does **not** touch the clipboard,
  since duplicating is not copying and stomping a clipboard the user filled deliberately would be a
  surprise.
- `cutSelectedNotes()` is copy then delete, one undo step; the clipboard is filled first, so a cut
  is always paste-able.
- `selectAllNotes()` selects every note in the open clip.
- `repeatSelectedNotes(count)` places `count` copies of the selection block, each one span further
  along, **clipped at the clip's end**: placement stops at the first block that would fall entirely
  outside the clip rather than piling every remaining copy onto the last beat. One undo step; every
  created note ends up selected.

All six mirror `TimelineClipLaneArea`'s clip clipboard verbs one-for-one. The two clipboards are
entirely separate stores, so copying clips never makes Paste live on the roll or vice versa; see
[focus](focus.md#clipboard-verbs-route-by-surface) for the routing table that picks which one
Cmd+C/V/D/X act on.

## Arrow-key editing

`PianoRollComponent::keyPressed()` handles Left/Right/Up/Down directly — matched on key CODE, since
`juce::KeyPress::operator==(int)` also requires no modifiers, which would miss Shift+Up — and
returns `false` (falls through) when the selection is empty, so the keys keep whatever meaning they
have elsewhere with nothing selected.

`nudgeSelectedNotes(direction)` moves the WHOLE selection by one shared grid-division delta (the
current snap division, or `kMinNoteLengthBeats` with Snap off) — never per-note, which would
silently reshape a chord — clamped so the group's earliest start never goes below 0 and its latest
end never crosses the clip's length, the same "clamp the group together" rule the drag gestures
use.

`transposeSelectedNotes(semitones)` moves every selected note by one shared semitone delta, clamped
into `[0, 127]` as a group so a chord transposes as a chord and never collapses at the pitch
extremes: Up/Down is one semitone, **Shift**+Up/Down a full octave (12 semitones), the same
octave-jump convention every DAW uses. Both return `true` (consumed) even when the clamp left
nothing to move — the key WAS applicable, it just had nowhere left to go.

**↑/↓ step by ROW, which makes them scale-aware for free** — see
[scale-assist](scale-assist.md#stepping-by-scale-degree).

**Alt+Left/Right navigates BETWEEN notes** instead of moving them: `selectAdjacentNote(forward)`
walks `Clip::notes`' canonical (startBeat, pitch, id) order by index — no second ordering is
defined that could drift from the doc's comparator — anchoring forward on the selection's LAST
selected note and backward on its FIRST, and collapses to a single-note selection on the neighbour
just outside the block, so repeated presses sweep the clip. At either end the selection is kept and
the key still consumed, the same rule as a fully-clamped nudge; selection-only, so no undo step
ever; an off-screen target scrolls into view minimally via `setHorizontalView`, horizontal only —
Alt+Up/Down stays unhandled and reserved, and yanking the vertical view on a horizontal walk would
lose the user's place.

**Why Alt rather than Cmd or Shift.** Plain arrows already nudge, Shift+Up/Down is the octave, and
Cmd+arrows carry OS-level jump-to-boundary semantics.

**P loops the selected notes**: `loopSelectedNotes()` (the same shared `timelineLoopSelection` action
the clip lanes' P uses, a surface-local key rather than a command) computes `[min note start, max note
end]` over the selection, adds the open clip's `startBeat` so the span is in ABSOLUTE beats, and hands
it to `std::function<void(double startBeat, double endBeat)> onLoopRangeRequested`. The roll owns no
transport: `TimelinePanelComponent` forwards the callback into the clip lane area's, so
`MainComponent` stays the one owner of `transport.setLoop` and the arm-looping preference. With
nothing selected it returns `false` and the key falls through to the panel's P, which loops the whole
edited clip.

Tool-switching digit keys are deliberately **not** handled here at all
([edit-tools](edit-tools.md#rebinding)) — that binding belongs to the panel, so the roll and the
panel can never disagree about which tool is active.

## Edits stay inside the clip window

`TimelineDoc` itself only clamps a note's `startBeat >= 0` finite — "notes can only exist inside
the clip" is this editor's own policy, enforced before every write. Draw and resize clamp `[start,
start + length)` into `[0, clipLength)`; a multi-note move clamps its shared delta so the group's
earliest start never goes below 0 and its latest end never crosses `clipLength`, the same
clamp-the-group-together reasoning as `TimelineClipLaneArea::mouseDrag`'s Move branch, extended
with an upper bound because notes, unlike clips, live inside one. A note whose available room
shrinks to zero-length is rejected by `TimelineDoc::addNote`'s own validation.

## Edge auto-scroll

The roll runs the identical gated edge-follow contract `TimelineClipLaneArea` uses for the clip lanes
([clips](clips.md#edge-auto-scroll)) via the same `Source/UI/Timeline/EdgeAutoScroll.h` helper and
constants, extended to BOTH axes: `updateAutoScrollArming()` / `autoScrollTick()` check
`edgeScrollVelocity` against the grid rect's horizontal AND vertical edges
(`kEdgeAutoScrollMaxPxPerSec` horizontal, matching the clip lanes' value exactly so a drag that
crosses from one editor to the other feels identical; a separate `kEdgeAutoScrollMaxRowsPerSec` =
30 for the vertical axis, since pitch scroll moves by rows, not pixels, in fractions of a row per frame).

A drag mid-scroll re-derives its preview from the same beat-anchored maths the clip lanes use, plus
the equivalent row-anchored logic vertically. `openClip()`, `closeRoll()` and a cancelled drag all
stop the timer explicitly — a drag from the PREVIOUS clip, or from before a cancel, must never keep
scrolling the current one. Headless seams mirror the clip lanes': `tickAutoScrollForTest()` and
`isAutoScrollTimerRunningForTest()`.

## Wheel bindings

All five bindings are handled here and NOTHING bubbles to the panel: the roll's zoom and scroll are
its own, so the shared `TimelineViewState` must not move when the wheel lands inside the roll.

| Binding | Effect |
|---|---|
| Cmd+wheel | Horizontal zoom around the beat under the cursor (`rollView_.zoomAroundX`, anchor = `x - kKeysColumnWidth`), same `exp(dominantWheelDelta(wheel) * 2.0)` factor as the panel's own zoom so the two feel identical |
| Cmd+Shift+wheel | Vertical zoom — scales `pixelsPerSemitone_` within `[4, 40]`, keeping the pitch under the cursor put |
| Option + vertical wheel / two-finger scroll | The same vertical zoom as Cmd+Shift+wheel, the trackpad's one-hand way and the same key the timeline uses for track height. Decided by `synth::ui::isOptionVerticalZoom()` (`ScrollPolicy.h`), which the timeline panel calls too, so the two surfaces cannot drift. An Option + sideways scroll stays a horizontal scroll. (Option+drag on a note is copy; that is a drag, not a wheel, so there is no clash) |
| Shift+wheel, or a trackpad's `deltaX` | Horizontal scroll (`kScrollPixelsPerWheelUnit` px per unit, converted to beats at the roll's own zoom), inverted by the same `scrollInverted_` / **Natural scrolling** preference as the panel (see [view](view.md#natural-scrolling)) |
| Plain wheel | Vertical (pitch) scroll, `kPitchScrollSemitonesPerWheelUnit`, clamped to `[0, 127]`, likewise inverted by `scrollInverted_` — and the one axis that needs its own sign flip on top of `scrollAmount()`, since `firstVisiblePitch_` is the pitch at the TOP row and pitch grows upward while the screen convention is "+y moves the view down" (the Natural-scrolling section in [view](view.md#natural-scrolling) has the full reasoning) |

The zoom rows read `dominantWheelDelta` rather than `wheel.deltaY` directly, for the identical
reason the panel's own Cmd+Shift+wheel branch does
([view](view.md#wheel-and-trackpad-bindings)): macOS folds a Shift-held wheel gesture into
`deltaX`, so a branch chosen by its modifiers must never assume the OS parked the gesture on
`deltaY`.

Both scroll rows ease a notched mouse wheel (neither `isSmooth` nor `isInertial`) over ~120 ms through
`synth::ui::ScrollTweenRunner` (`Source/UI/Layout/ScrollTween.h`) instead of jumping; a notch mid-ease
retargets from the current position and keeps the remaining distance. Each applied step still
suspends follow and fires `onHorizontalViewChanged`. A trackpad's (`isSmooth` or `isInertial`) deltas on either axis are paced once per display frame
by the roll's `WheelScrollRouter` (the timeline's mechanism, [view](view.md#vertical-scroll)): one view move and one repaint per
frame, a fling into an end stops there without moving back, and a move that goes nowhere (clamped) repaints and notifies nobody.
Zoom settles the backlog first; a mouse press, `openClip`/`closeRoll` and any other view move end the ease and drop the backlog,
and a non-showing roll (tests) scrolls immediately. The roll is `setOpaque(true)` (its `paint()` starts with a full-bounds fill), so scrolling
repaints it without the parent repainting behind it.

Cmd+= / Cmd+- and Cmd+Shift+= / Cmd+Shift+- reach the same `zoomHorizontal` / `zoomVertical` entry
points (anchored at the grid's visible centre rather than the cursor) when the roll is the focused
surface — see [`shortcuts.md`](../control/shortcuts.md#zoom). Zoom is not persisted across opens:
`openClip` reframes to the clip every time.

## The ruler above the roll

**It shows the clip's REAL timeline position.** While the roll is open,
`TimelinePanelComponent::openPianoRoll` installs the roll's own view state into the ruler
(`TimelineRulerComponent::setMappingOverride(&roll.getRollViewState(), kKeysColumnWidth)` — the
offset is the keys gutter, which sits right of the ruler's `x == 0`). Labels, ticks, the loop brace
AND the ruler's drag-to-loop and drag-to-scrub gestures all map through the override, though the
snap division still comes from the shared state, so opening a clip parked at bar 6 shows "6" at the
gutter's edge rather than wherever the lanes were scrolled.

The roll fires `onHorizontalViewChanged` on every zoom or scroll so the panel can repaint the
ruler; closing restores the shared mapping. While the override is live the playhead overlay's
shared-mapping line would be a lie in the ruler strip too, so the overlay's local-client region
covers the ruler rows as well as the roll's (`TimelinePanelComponent::resized`) — the roll draws
the only playhead line.

## Tests

`Tests/UI/PianoRoll/` — `NoteSelectionModel` (`NoteSelectionModelTests.cpp`) and
`noteHitTestMarquee` (`NoteHitTestMarqueeTests.cpp`) unit coverage mirroring
`TimelineClipLaneSelectionTests.cpp`'s, and `PianoRollComponent` interaction tests driven by
hand-built `juce::MouseEvent`s against a bare `TimelineDoc` + `AppUndoManager` +
`PianoRollComponent`, no `TimelinePanelComponent` needed, with the shared fixture in
`PianoRollTestHelpers.h`.

The gesture table is pinned test by test in `PianoRollComponentTests.cpp` and
`PianoRollMouseTests.cpp` (single click deselects and creates nothing; double-click creates one
note per snap division, at two divisions; double-click deletes; click-select-then-drag moves, one
step). `PianoRollComponentTests.cpp` also carries the first-bar reachability, zoom-around-cursor's
fixed point and Shift-wheel's "the lanes behind the roll keep their own scroll", the
gridline-density seam (`getGridLineCountForTest`) and the local playhead, the last through a
subclass overriding `requestRepaintStrip`, exactly as `TimelinePlayheadTests.cpp` does for the
overlay. `PianoRollZoomTests.cpp` covers the wheel bindings themselves, the zoom API's
centre-keeping and its clamps, the anchored fixed point from a fractional start, wheel zoom
direction under either scroll preference, and snap-off keeping every gridline.
`PianoRollPaintingTests.cpp` covers key labels, row mapping under a scale context, out-of-scale
note colour, keys-column geometry and the panel's layout bands; the muted and selected note
treatments are in `NoteColourTests.cpp`.

The edit-tool, clipboard and arrow-key layers are covered in `PianoRollEditToolsTests.cpp`,
`PianoRollClipboardTests.cpp` and `PianoRollArrowKeyTests.cpp`: each tool's click-acts-immediately
behaviour, `splitBeatFor`'s both-sides-must-fit rule, `glueCandidateFor`'s gap-bridging, the mute
toggle's both-ways round trip and its per-toggle undo step, the Draw tool's drag-vs-click
fallback, the note clipboard's
cross-clip survival and its clip-window clamps on paste and repeat, and the arrow keys' shared-delta
clamp with an empty selection falling through. Audition lives in `PianoRollAuditionTests.cpp`, the
header chips in `PianoRollHeaderChipsTests.cpp`, and the key bindings in
`PianoRollShortcutsTests.cpp`. Functions is covered in `PianoRollMidiFunctionsTests.cpp` and `Tests/Timeline/MidiFunctionsTests.cpp`. Groove is covered in `PianoRollHeaderChipsTests.cpp`, its panel (drawn, heard, applied, every way out) in `PianoRollGrooveFeelTests.cpp`, and the maths in `TimelineSnapshotDrumTests.cpp`. The velocity strip is covered in `PianoRollVelocityLaneTests.cpp`
(layout band, stick alignment, every gesture driven through the strip's real mouse handlers, Escape,
live recolour, one undo step), `PianoRollVelocityToolbarTests.cpp` (value box, Humanize, chip,
shortcut, persistence), `PianoRollVelocitySlideTests.cpp` (slide maths, retarget, restore, the
captioned group frame) and `VelocityLaneMathTests.cpp`; the shared `PianoRollFixture` hides the
strip so every other suite keeps its grid-to-bottom geometry, and `VelocityLaneFixture`
(`PianoRollVelocityTestHelpers.h`) shows it.

**Note for wheel tests:** `juce::MouseWheelDetails` has no default member initialisers, so they must
construct it `{}`-initialised or a garbage `deltaX` decides the branch.

## Opening and closing

Opening the roll fades it in as the clip lanes fade out; closing fades the emptied roll out as the lanes fade back in
(`FadeVisibility`, see [animation](../layout/animation.md#fading-things-in-and-out)). The open state and the layout land
at once; only opacity runs, and a panel that is not on screen swaps immediately.
