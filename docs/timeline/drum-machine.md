# Drum machine

`Source/UI/DrumMachine/DrumMachineComponent.h` (`synth::ui::DrumMachineComponent`) is the step-grid editor for a
clip on a Drum Kit track. Double-clicking such a clip opens it where the piano roll would open; any other track
opens the roll. It edits the same notes the roll shows, so a clip can be viewed either way.

## What it shows

- A header strip: a "◀ Clips" back button and the clip name (the same left end as the piano roll, `UI/Layout/ClipEditorHeader.h`; in a header too narrow for every group the chip keeps only its triangle, and the piano roll of the same clip takes that chip too, so a view switch moves neither it nor the name), a "Drum machine | Piano roll" switch (a view change, so its arrows are not its own: Left/Right step along the header like on any other stop, and only Return opens the piano roll, with focus staying on the switch; the piano roll of a drum clip shows the same switch in the same place, with "Piano roll" lit), "Play clip", "Show all drums", the
  Grid box (a [note-length menu](../layout/note-length-menu.md#the-drum-machine-grid): 1/8 to 1/64, straight, triplet or dotted; in a header short of room it turns compact, with smaller text and no chevron, and then loses the word "Grid" before it, so no field is dropped for it), the Swing field, the Humanise field, [Variation and Move](#density-chance-and-variation) and the Ideas button.
  A header too narrow for the switch's words shows two small pictures instead (a drum grid, piano roll notes): the segments keep their names for screen readers, the tooltip leads with the hovered one, and both views take the same form at the same left edge, from the editor's width and the kit alone. A view change slides the lit part across. A header still too narrow keeps a More (dots) button at its end, whose menu holds every control that is off the header (Grid, Swing, Humanise, Variation, Move, Ideas, and the picked drum's Density and Chance when the row under the grid has no room; in the piano roll the chips, velocity controls and a "Set velocity" list), each greyed or ticked as on the header; it is a Tab stop and Return opens it.
  Each caption ("Grid", "Swing", "Humanise") is sized from its text at the current type size and ends 6 px
  (`kCaptionGap`) before the control it names; touching counts as a collision (`DrumMachineHeaderTest`).
- One row per drum: a coloured dot, the name (a button: click it to pick the row the lanes under the grid edit, drawn
  in the accent colour while picked, Kick at first), and Mute (M) and Solo (S) toggles. The default rows are Kick, Snare,
  Clap, Closed hat, Open hat, Tom, Cymbal, Cowbell; "Show all drums" adds the rest of the General MIDI drum map.
  A pitch that holds a note always has a row, and a pitch outside the table is named "Note N".
- Cells are rounded squares with every other beat group (the cells of beats 2 and 4 in 4/4) shaded with text-primary at 3%, as the step sequencer shades its groups. A hit fills the cell to its velocity; an accent adds
  a white tick across the top of the hit: the hit's full width from its top edge, clipped to the same rounded shape as the fill (and as the fill under the changed outline), so no lane colour shows above or beside it. While the transport plays the playing column is tinted and a hit flashes as it plays (not with [Flash drums and steps as they play](../modules/drum-kit.md#hit-light) off). A hit that carries per-hit settings shows [marks](#grid-marks).

## A Drum Kit's pads as rows

When the clip's track plays a Drum Kit, the kit's pads decide the rows, not the General MIDI table:

- One row per **shown** pad within the pad count, in pad order, named and coloured by the pad (the pad's own
  [colour](../modules/drum-kit.md#a-pads-colour), so a sound swap keeps it; the lanes under the grid and their "for
  Kick" caption follow the same row). A pad the person hid
  with its Shown switch (see [Drum Kit pads](../modules/drum-kit.md#hiding-a-pad)) has no row, though its hits stay in the
  clip and still play. A note on a pad that is hidden and has no shown twin is not drawn either; a note no pad owns still
  gets a "Note N" row.
- The "Show all drums" button becomes the kit's **Show all** toggle, the same toggle pill and words as the card's
  chip: enabled while a pad is hidden, titled with the count ("Show all, 6 of 8 drums · 2 hidden"). A press switches
  every pad on as one undo step and lights it ("Show all, 8 of 8 drums · 2 shown again"); pressed again it hides
  exactly the pads it brought back, as one more undo step. A Shown change by hand anywhere forgets that set (see
  [Hiding a pad](../modules/drum-kit.md#hiding-a-pad)). Without a kit it stays the General MIDI table's toggle, lit
  while the extra rows show; its width follows its text.
- The row menu (below) gains, after a line, **Change colour...** (also Alt+C on the focused name or row) and **Use the
  default colour**, then **Hide pad**, which hides every shown pad on the row's note (the row goes,
  its hits stay and still play; a drum with hits asks the card's "hide it anyway?" first), and a **Show pad** submenu
  that lists the hidden pads by name. Each is one undo step, through the same helpers as the card.
- The rows follow the kit while the editor is open (the timeline's 15 Hz tick re-reads them), so hiding a pad on the
  card removes its row at once, and undo brings it back.
- If the row the lanes under the grid edit (the "for Cowbell" row) is the one that was hidden, the pick moves to the first
  row left.

- The **timeline clip** follows the same rows: its note preview spreads the shown pads evenly down the clip, a hidden
  pad's hits are not drawn, and the rows below close up. A clip shows only its name (no caption line), so the count of
  hidden drums is not repeated there.

A clip on a track with no Drum Kit keeps the General MIDI rows above.

While a pad is struck, its row name lights in the row colour, the Drum Kit card's
[hit light](../modules/drum-kit.md#hit-light).

## Opening it

Besides double-clicking a clip, a "Drum machine" button opens it from the Drum Kit card on the canvas and from the
header of every Drum Kit track (only those; other tracks show no button). The button opens the clip under the
playhead on the track. While a track plays the kit, the canvas button offers two rows: open the drum machine (the
timeline tab on the first such track; preselected, so Return takes it) or add a
[Drum Sequencer](../modules/drum-sequencer.md#the-kit), cabled to the kit (go to it, once one is). While no track plays
the kit there is one way only, so the press goes straight to the Drum Sequencer. The tooltip says what a press does.

### The empty grid

With no clip under the playhead the button adds nothing. It opens an empty grid on the bar the playhead is in, with
"No clip yet" in place of the clip name and a dashed line round the rows. Where a clip already covers part of the bar,
the grid takes the free stretch of it: from that clip's end, or up to the next clip's start.

The first hit, stroke, paste, starter, fill or take makes the clip "Beat N" (the first free N) with those hits, as ONE
undo step, and selects it. Undo returns to the empty grid, still open; redo brings the clip back into it. Closing the
empty grid leaves no trace: no clip, no undo step, the project not marked as changed. A clip whose hits were all removed
stays a clip.

On the empty grid, Mute, Solo, Grid and a drum's own length and swing work: they are kept with the grid and written
into the clip when it is made. Swing, Humanise, Density, Chance, Variation, Move, Play clip and the Piano roll half of the view switch need a clip; they
are greyed with the tooltip "Add a hit first", and Play clip's shortcut announces the same. The grid follows clips and
time signatures added around it, and closes when no room is left in the bar, when its track is removed or frozen, and
when another project is loaded.

The screen reader value adds "No clip yet, add a hit to make one". In test mode `drumMachineState` reports `draft`,
`draftStart` and `draftLength`. Source: `DrumMachineDraft` (the bounds and the making of the clip); guard: the
`DrumMachineEmptyGridTest` cases in `Tests/UI/DrumMachine/DrumMachinePreviewTests.cpp`; scenario
`drum-empty-grid.yaml`.

## Play clip

"Play clip" loops the open clip even with the song stopped, and reads "Stop clip" in the accent colour while it
loops. The grid's playhead follows the loop and hits flash as it reaches them. Shift+Space toggles it (plain Space, from every control of the grid, ends a running loop and is otherwise the song's play key; the rebindable
`drumMachinePlayClip` action, Drum Machine category). Edits are heard on the next pass of the loop.

The [piano roll](piano-roll.md#play-clip) has the same control (`Source/UI/Layout/ClipLoopPreview`); a new clip editor
uses it too: it derives from `ClipLoopHooks`, and `TimelinePanelComponent::wireClipPreview` wires it. The playhead line
cross-fades between the song's position and the loop's when the loop starts and stops.

It stops on its own when the transport plays, the grid closes or switches to the piano roll, the clip is deleted, or
the project changes. A change to the clip's start or length restarts the loop on the new range.

Play clip and the song take turns, so a press is never silent. With the song playing, Play clip (Shift+Space or the
button) stops the song, and the loop starts on the panel's transport poll that reads the song stopped (the button lights
then, not before; a second press before it takes the switch back). The stop and the start go through the transport's
own order, so the module never takes the loop request in a block that still plays the song. Starting the song with the Play button by mouse ends the loop:
the panel's poll (`TimelinePanelComponent::updateFromTransport`, `ClipLoopPreview::transportChanged`) unlights the button
at once, for both editors. A press first drops a loop the module ended on its own (its loop beat reads NaN: a device
restart, the track went), so it starts the loop again instead of stopping silence. In test mode both editors' probes
(`pianoRollZoomState`, `drumMachineState`) report `clipLoop` (the button is lit), `clipLoopRunning` (the module runs the
loop) and `clipLoopWaiting` (waiting for the song to stop). Guard: `ClipPreviewTransportGuard`
(`Tests/UI/Layout/ClipPreviewTransportGuardTests.cpp`); scenario `clip-preview-keys-vs-transport.yaml`.
Space (the Play / Stop and Stop commands, and a controller's Play/Stop) ends a loop that runs or waits to start and
starts nothing (`TimelinePanelComponent::stopClipLoopIfRunning`), so one press always leaves nothing playing; the
sound browser preview and drum pad auditions are not clip loops and keep their own behaviour.

`TimelineMidiSourceModule` (the track's Track In) plays the loop: the message thread publishes a start or stop
request through atomics (a version counter, odd while being written) and the audio thread reads it at the top of a
block. It reuses the module's note-hygiene (every note-on gets its note-off, also at the wrap, a stop, a mute and a
lost track). The loop only runs while the transport is stopped, and the module ends it the moment the transport
plays. The panel reads the loop's beat back through `TrackHeaderHost::clipPreviewBeat` at the playhead's display-rate frames,
which keep running while a loop plays (a NaN beat means the module ended it).
## Cell mapping

A row is one General MIDI pitch. A cell is one step, and `Clip::stepBeats(beatsPerBar)` is the only place its length
comes from. The grid and the ideas read it; playback does not (see [the grid is a view](#the-grid-is-a-view)):

- **A note length** (`Clip::drumStep`, a kind and 8, 16, 32 or 64): what a pick in the Grid box stores, saved by name
  (`"drumStep": "1/16T"`). 1/16T puts six cells in a beat, 1/8D makes cells of one and a half eighths. The length is the
  same in every time signature.
- **A division of the bar** (`Clip::stepsPerBar`, used while `drumStep` is not set): clips from before the grid was a
  note length, new clips, and starters. A step is `beatsPerBar / stepsPerBar` beats (`beatsPerBarFor(transport)`). The
  box shows the note it equals (16 in 4/4 is 1/16); one that equals none (16 cells in a 7/8 bar) reads "16/bar" and
  selects nothing.

The two replace each other. Where the cells start is one list, `synth::DrumCellGrid`
(`Source/Timeline/DrumCellGrid.h`), built from the clip's place, a step and the song's meter map. The grid on screen
(`DrumMachineComponent::cellGrid`), the ideas and playback (`TimelineSnapshot::buildFrom`) all ask it; nothing else
multiplies a step number by a step length.

- **One bar length in the clip**: cells are counted from the clip's start and run on over bar lines, so dotted cells do
  not restart at a bar, as on the timeline's own dotted grid.
- **The bar length changes inside the clip**: cells start again at every bar line of the clip, on the lines the
  timeline's grid draws there (`TimelineViewState::onBarGrid`). The last cell of a bar is cut at the bar line (1/8D in
  4/4 ends on a cell of 1/16), and a hit placed in it is as long as the cell. A clip that starts inside a bar can begin
  with a short cell. A change on the clip's first or last beat, or a tempo change, does not count.

The last cell is cut where the clip ends. A signature edit moves the cells of an open clip the way a grid change does
([motion](#motion)); the hits keep their beats. The change refreshes the grid at once
(`TimelinePanelComponent::timeSignatureChanged`), not on the next poll: the cells come from the live tempo map, so a
paint in between would draw the old hits on the new cells. Guard: `DrumCellGridTests` compares the cells with the
timeline's lines.

### The grid is a view

Changing the grid changes only the cells you see, never the sound. Every setting measured in steps keeps the grid it was
written on as an `OwnStep` (a note length or a division of the bar, so a bar-divided one still follows the time
signature):

| Setting | Its step |
|---|---|
| Repeat and flam | `MidiNote::repeatStep` |
| Nudge | `MidiNote::nudgeStep` |
| The clip's swing, humanise | `Clip::swingStep`, `Clip::humaniseStep` |
| A drum's length, swing | `DrumRow::lengthStep`, `DrumRow::swingStep` |

- A setting away from its default always carries a step; a default one carries none. The `TimelineDoc` setters stamp the
  clip's grid at that moment, also when the number is the same on another grid (a new length in time), and touch no
  other setting's step. `addNote` stamps a note that arrives with none (an idea, an edit by the AI).
- `setClipStepsPerBar` and `setClipDrumStep` write the grid alone.
- Everything that copies a hit or a clip copies the steps with it; a paste passes them to the setters (`OwnStep step`).
- Saved as `repeatStep`, `nudgeStep`, `swingStep`, `humaniseStep`, `lengthStep`: a name (`"1/16T"`) or the steps per bar
  (`"32"`), written only when it is not the clip's grid. A file without one, so every older file, means the grid it was
  saved with.
- On screen a setting stays at its time: the marks and a drum's end are drawn where they play on the grid shown, so an
  end can lie between two steps ("6.5"). The lanes show the value as it was set, in percent of its own step.
- In test mode `drumMachineState` reports `playsAt` (the beat each swung or nudged hit plays at), `repeatsAt`
  (every strike of each repeated hit) and `rowEnds` (each drum's own end in beats). Guard: `DrumOwnStepTest` (`Tests/Timeline/TimelineDoc/DrumOwnStepTests.cpp`); scenario
  `drum-grid-keeps-sound.yaml`.

A note belongs to the cell containing its clip-relative start beat (floor), whatever its length. Changing the grid
keeps every note where it is in time and only changes which cell it falls in. The notes are untouched, so going back to 1/32 restores the original look.

### Blocks

A cell that ends up holding more than one note (1/32 to 1/16 puts two in each) draws one block per hit: it starts where
the hit starts in the cell, runs to the next hit (the last one to the cell's end) and is as tall as the hit is loud, never
under 3 px. One pixel of the cell shows between two blocks while both have 3 px of room; narrower blocks touch, and
their heights still tell them apart. Of hits with the same start only the loudest shows. A single hit at the cell's start
fills the cell; one that starts later is drawn from its start. A repeated hit is one block cut from the top at each later
strike and joined at the foot. Where a row's colour has less than 3:1 contrast with the cell (some rows on the light
theme), the blocks of such a cell get a darker one-pixel edge.

The Loudness lane's bar for the cell splits the same way. The layout is one set of plain functions for both
(`Source/UI/DrumMachine/DrumHitBlocks.h`); the grid's own part is `DrumMachineBlocks.cpp`.

Every loudness edit of the cell (a drag, Cmd+Up and Cmd+Down, the Loudness lane, an accent) sets the loudest hit and
moves the others by the same amount, and all stop when the first reaches 1 or 127 (`drumgrid::shiftLoudness`), in the
preview as in the notes. Hovering says "2 hits here, loudness 100 and 60" and a screen reader hears "Kick, step 5, 2 hits, loudness
100 and 60". Guard: `DrumMachineStackedHitsTest`; scenario `drum-stacked-hits.yaml`.

### Bar lines

A bar line inside the clip reads as more than the gap between two hits, wherever it falls (`DrumMachineGeometry.cpp`;
the lines come from the song's meter map and the clip's place, whether or not the cells start again at them):

- A 1 px line in the colour of the timeline's bar lines runs down the rows and the lanes, over a hit or an empty cell
  that crosses it, and over a copy's preview.
- 2 px stay clear on each side of it: between two cells, and between two hits of one cell that it parts, in the grid and
  in the Loudness lane (`kBarLinePx`, `kBarMarginPx` in `DrumHitBlocks.h`).

It is drawing only: cells, notes and clicks stay where they are, and a narrow cell or block keeps a minimum width.
Guard: `DrumMachineBarLineTest` in `DrumMachineBarCellsTests.cpp`; scenario `drum-bar-line-split.yaml`.

| Gesture | Result |
|---|---|
| Click an empty cell | Adds one note at the cell start, one step long, velocity 100; plays it once |
| Click a hit | Removes every note of that pitch starting in the cell |
| Shift-click an empty cell | Adds a hit at velocity 127 |
| Shift-click a hit | Toggles accent: the loudest hit of the cell goes to 127, or back to 100, and the others move with it. Twice gives the same hits back when the loudest was at 100; a very quiet hit beside an accented one can stop at 1 before the accent is gone |
| Press an empty cell and drag | Paints: every empty cell the pointer passes gets a hit (Shift: accents), on any row |
| Press a hit and drag sideways | Erases: every hit the pointer passes is removed, on any row |
| Press a hit and drag up or down | Sets velocity 1 to 127 (every hit of the cell moves by the same amount), previewed live in the cell and in its Loudness bar, committed once on release (Escape drops it) |
| Cmd+Right / Cmd+Left | The keyboard stroke: the focus moves a step and carries the cell with it (a hit paints a hit of the same loudness onto the next cell, an empty cell erases the next cell's hit) |
| Cmd-drag | Draws a box and selects every step in it, the empty ones too; Cmd+Shift-drag adds them to the selection ([the rule](../layout/selection.md#one-rule-for-every-editor)) |
| Cmd-click a hit | Adds that hit to the selection, or takes it out (the note stays) |
| Shift+arrows | Extends a box selection from the focused step |
| Option-drag (Alt-drag off the Mac) | Copies the dragged hit, or the whole selection when the press is inside it |

[Selecting and copying](#selecting-and-copying) has the rules. Shift on a click stays the accent.

**Strokes.** The first cell of a press decides for the whole stroke, as in FL Studio and Ableton's drum grids: started on
an empty cell it only adds, started on a hit it only removes, so crossing a hit during a paint leaves it alone. On a hit
the first 3 px decide: more sideways than up or down is an erase, otherwise it is a loudness drag. The pointer is
sampled every half cell between two mouse events, so a fast drag skips no cell. Nothing is written while the button is
down: added hits show in their row, growing in with a faint accent outline, and removed ones shrink out. Release writes
the whole stroke as ONE undo step and the hits keep the size they had (the previewed motions carry on into the written cells: no second grow-in, no flash back for erased ones); Escape drops it. Each new hit sounds once, at most one every 40 ms (with [Hear notes while editing](piano-roll.md#note-audition) on). Under Reduce
Motion they fade in instead of growing. A stroke is announced ("Added 8 hits", "Removed 3 hits"); the keyboard form is one undo
step per key press. The shortcuts are the rebindable actions `drumMachineCarryRight` and `drumMachineCarryLeft`.

**A drag follows the view.** A paint or erase stroke, a drum's end edge and a ramp across a lane under the grid, held
in the left or right 24 px edge zone, scroll the grid sideways, faster nearer the edge; a stroke held at the top or
bottom of the grid also scrolls the rows (`DrumMachineEdgeScroll.cpp`, the shared `EdgeScrollTimer`). Each tick
re-derives the drag from the still pointer, so the stroke and the ramp reach the cells and hits that scroll in and the
end edge stays under the pointer; release, Escape and the pointer moving back in stop it, and the drag stays one undo
step. The stroke's point is kept on the last pixel inside the grid (never on its rounded-out edge), so a pointer held exactly at or past the right edge still paints every cell that scrolls in, to the clip's end. A loudness drag on one hit only changes a value and never scrolls. Escape in a lane ends its ramp without
closing the drum machine.

An accent is a velocity of 120 or more. Every edit is one undo step through the `TimelineDoc` mutators.

## Mute and solo

Per-drum Mute and Solo are stored on the clip (`mutedPitches`, `soloPitches`) and applied in
`TimelineSnapshot::buildFrom`: a note is skipped when its pitch is muted, or when any pitch is soloed and its
pitch is not. They never write `MidiNote::muted`, which stays the piano roll's per-note mute.

## Swing

The Swing field in the header is a `CardStepper` number field (the horizontal "Look B" bar with a range fill, `<` `>`
arrows and the percent centred; [module-card.md](../layout/module-card.md#faders-switches-and-steppers)). It reads 0%
(straight, stored `Clip::swing` 0.5) to 100% (the full shuffle, stored 0.75), so the stored value is
`0.5 + percent / 400` and the field shows `(swing - 0.5) * 400` (a clip stored at 0.66 reads 64%). It is one Tab stop:
Up/Down or Left/Right step 1%, a click on an arrow steps, holding it repeats (0.4 s pause, then faster), dragging the
number steps about every 3 px (Shift: fine), a double-click (or Enter, or a digit key) types the percent in place (Enter
commits, Escape cancels) and Cmd-click resets to 0%. Each gesture (a click, a hold, a drag, a key press, a typed value, a
reset) is one undo step, committed when it ends. A linked group shares it (`syncLinkedClips`); split, duplicate and
copy/paste carry it. It is saved only when it is not 0.5. The tooltip names the gestures and the spoken value is the
percent.

Swing is applied in `TimelineSnapshot::buildFrom` and never written into the notes. The steps of the grid the swing was
set on are counted from 0; a note whose clip-relative start is on an ODD step (within 1e-6 of a step) starts later by
`(swing - 0.5) * 2 * step`, so at 0.75 the off-beat of a pair sits at 75% of the pair (a triplet feel). Notes off the
grid are untouched, the note keeps its length (its end follows, clamped to the clip end as before), and a shift that
would push the start past the clip end is dropped. The clip's run is always stable-sorted again, since a swung or nudged
note can pass an off-grid one. A step is `Clip::swingStep` ([the grid is a view](#the-grid-is-a-view)) with the bar length of the
transport's requested time signature, which the engine passes to `buildFrom` with the meter map on every publish. A
time-signature change, the song's first or one along it, republishes through
`TransportService::onTimeSignatureChanged`. Where [cells start again at bar lines](#cell-mapping) the count of steps
does too, and a cell its bar cuts short is swung by its own length, so its hit stays inside it.

The grid keeps its cells on the grid. A hit that plays off its cell start shows a small tick inside its cell, at how far
into the step it plays ([marks](#grid-marks)). The playhead column is real time, and a swung hit flashes when it plays,
not when the playhead enters its column.

## Humanise

The Humanise field beside Swing (the same arrows number field, `CardStepper`) reads 0% to 100% and sets `Clip::humanise`
(0 to 1, `p / 100`) through `TimelineDoc::setClipHumanise`: small, deterministic random changes to each hit's loudness
and timing, applied only in `TimelineSnapshot::buildFrom`, never written into the notes. Its steps only move the shown
number; a click, hold, drag, key press, typed value or Cmd-click reset commits once when the gesture ends, as ONE undo
step (and nothing, no undo step, when the value is unchanged). It is a Tab stop named "Humanise" (Up and Down step it)
with the tooltip "Humanise: small random changes to each hit's loudness and timing (0% is exact)" plus the stepper keys.

## Density, chance and variation

The [Drum Sequencer](../modules/drum-sequencer.md)'s controls, on a drum clip:

- **Density** and **Chance** belong to the picked drum (`DrumRow::density`, `DrumRow::chance`) and sit in the row under
  the grid after "for <drum>". Density 50% plays the drum as drawn; below it the weakest hits drop out first, above it
  hits are added on the empty steps. Chance is how often each of the drum's hits plays.
- **Variation** belongs to the clip (`Clip::variation`) and sits in the header after Humanise. At 0% every pass is the
  same; above it each pass drops and adds other hits.
- **Move**, after Variation, turns the whole beat one step left or right (`shiftPattern`). A hit leaving one end comes
  back at the other, and a drum with a length of its own turns inside that length. One press is one undo step.

They are the header's own number fields, one undo step per gesture, and the drawn notes never change: only what plays
does. A clip saved without them plays exactly as drawn (Density 50%, Chance 100%, Variation 0%). Without a hit in the
clip Move is greyed with "Add a hit first"; on [the empty grid](#the-empty-grid) all of them are.

**The kit adds its own.** The [Drum Kit card](../modules/drum-kit.md#the-card)'s Density and Variation knobs, and cables
on them, act on every clip that plays the kit. A drum's density is clip density + (knob - 50%) + cable and its variation
clip variation + knob + cable; only the sum is held to 0..100%.

**How it plays.** `TimelineSnapshot` carries every hit that could sound (`TimelineSnapshot::DrumHit`, built by
`DrumCandidates.cpp`) and Track In chooses at play time (`DrumHitChooser`, on the shared rule `DrumDensity.h`), so a
moving knob is heard without a new snapshot. The candidates are added only while the kit can ask for them, or the clip
has an amount of its own. The kit's values reach Track In through atomics (`DrumClipControls`, linked by
`DrumKitClipLinks`), one block late, the same live and in a bounce. A roll or flam drops or stays whole. Live notes,
auditions and notes from a cabled sequencer are never thinned.

**What the grid shows.** While a pass differs from the drawn beat, a drawn hit it skips is faint and a hit it adds shows
under a dashed border (`DrumPassMarks`, as on the Drum Sequencer card), both cross-fading. They are only heard: a click
on one writes a hit as on any empty step.

In test mode `drumMachineState` reports `density`, `chance`, `variation`, `addedHits` and `skippedHits`. Source:
`DrumMachineClipExtras.cpp`; tests: `DrumMachineClipExtrasTests.cpp`, `TimelineMidiSourceDrumClipTests.cpp`,
`DrumKitClipLinkTests.cpp`; scenario `drum-clip-extras.yaml`.

## Per-hit settings and per-drum length in playback

A hit's chance, repeat, flam, nudge and condition, the clip's humanise and a drum's own length and swing are applied in
`TimelineSnapshot::buildFrom` and by Track In. The expansion itself is `clipNoteEvents`
(`Source/Timeline/ClipNoteEvents.h`), which the [Drum Sequencer](../modules/drum-sequencer.md#the-same-notes-as-a-clip)
plays its patterns through as well. The settings are never written into the notes, so the
piano roll shows the notes as the user left them. All of it is deterministic: the same document gives the same events.

For every note that survives mute and solo, with `step` the own step of the setting in question
([the grid is a view](#the-grid-is-a-view)):

- **Per-drum length** (`Clip::drumRows`, `lengthSteps` L). When `L * step` is shorter than the clip, only notes whose
  cell (`floor(start / step)`) is below L play, and they repeat every `L * step` across the clip (repetition
  r = 0, 1, ...; an occurrence at or past the clip end is dropped). A note of that pitch stored at a cell of L or more
  stays in the clip but does not play. A length of 0, or one at least as long as the clip, changes nothing. Example:
  Closed hat (42) at length 12 in a one-bar 16-step clip plays steps 1..4 again at 13..16, and a note stored at step 14
  stays silent (step 14 plays the copy of step 2).
  Where [cells start again at bar lines](#cell-mapping) the length still counts cells: a repeat is L cells on, and a hit
  whose place in its cell a shorter cell does not have is left out of that repeat.
- **Swing**: the drum's own swing when set, else the clip's, by the usual odd-step rule on the occurrence's start.
- **Start** (clip-relative) = occurrence start + swing delay + `nudge * step` + humanise timing. A start below 0 plays
  at 0; a start at or past the clip end is dropped.
- **Humanise** h (0..1): a hash of the note id and repetition gives timing within +-0.08 * h * step and loudness within
  +-round(24 * h), loudness clamped 1..127.
- **Repeat** n: n hits at `start + j * step / n`, each as long as the note or `step / n`, whichever is shorter.
- **Flam**: one grace hit 0.15 steps before the first hit, at 60% of its loudness (at least 1) and at most 0.15 steps
  long; skipped when it would start before the clip.
- Each event's end is clamped to the clip end, and the clip's run is stable-sorted by start.
- **Chance and condition** travel on the event (`rollSeed`, `chance`, `condHit`, `condOf`, `cycle`, `cyclesPerPass`)
  and are decided per pass by `TimelineSnapshot::notePlays(event, pass)`: with `c = cycle + pass * cyclesPerPass`, a
  condition (`condOf > 1`) plays only when `c % condOf == condHit - 1`; a chance below 100 then plays when
  `hash(rollSeed, pass) % 100 < chance`. `cycle` is the repetition r for a drum with its own length, else the bar the
  note sits in; `cyclesPerPass` is how many such cycles one pass over the clip spans. Linked clips continue each other's
  cycle: the k-th clip of a link group on the track (by position) adds `k * cyclesPerPass`. A repeat and its flam share
  one seed, so they play or skip together. The roll is deterministic: the same hit, linked copy and pass always roll the same way,
  so a song played from the start (and a bounce) sounds the same every time, and the hits vary from bar to bar, copy to
  copy and loop pass to loop pass.

Track In counts the pass: in the clip preview, the clip wraps completed since the preview started (reset on start and
restart); during playback, the transport loop wraps since play started or the playhead was located. A hit that
`notePlays` rejects emits no note-on and owes no note-off.

## Lanes under the grid

A row of lane chips (`LaneChipRow`, [lane-chips](../layout/lane-chips.md)) sits under the grid with a "for <row>" note
beside it. There are five lanes, in chip order: Loudness, Chance, Repeat, Nudge and Condition. Any set can be on at
once; each is its own lane, 48 px tall, stacked under the grid in chip order (whatever order they were turned on) and
above the chips row.

Turning a chip on grows its lane under the grid over 160 ms (`easeOutCubic`, 80 ms under Reduce Motion, at once with
Animations Off or off screen) and turning it off folds it back; lanes moving together share one motion, and a chip
pressed mid-motion carries on from where each lane is. Trackpad scrolling (rows, lanes and sideways) is paced once per
display frame like the timeline ([animation](../layout/animation.md#motion-rules), "Scroll glide"). The lanes edit the
row picked by its name (Kick at first); the "for <row>" note says which.

**A short panel** (`DrumLaneScroller`). The lanes squeeze, down to 36 px each, to leave the rows three rows of room
(72 px). When they still do not fit, the lanes' area stops growing and scrolls; the chips row stays put. It always
holds at least one whole lane while that leaves one drum row: at the bottom panel's default (and smallest) height that
is one lane and about a row and a half, and the panel has to be taller for more. The rows and the header are never
covered.

- A scroll bar at the right edge of the lanes' name gutter, clear of every step, shows while there is more to see.
- A plain wheel over the lanes scrolls them while they overflow (otherwise it scrolls the drum rows, as over the grid).
  Cmd+wheel zooms and Shift+wheel or a sideways swipe scrolls the beats, over the lanes too.
- Opening a lane scrolls it into view on the same frames as it grows. Giving a lane the keyboard scrolls to it, eased
  over 160 ms (80 ms under Reduce Motion, at once with Animations Off). A mouse press on a part-hidden lane does not,
  so the lane never moves under the pointer.

All five are one class, `DrumHitLane` (`Source/UI/DrumMachine/DrumHitLane.h`), driven by a `DrumLaneSpec`
(`DrumLaneSpec.h`: name, value range, key steps, bipolar or not, the options of a discrete lane, and how a value reads).
A lane draws one bar per hit of the picked row, as tall as the hit's value, with the value on hover; a bar is at least a
pixel tall so a value of 0 still has something to see and focus. A lane's value for a cell is the cell's first note's, and an
edit writes it to every note of the cell; Loudness shows each hit and moves them together ([blocks](#blocks)).

| Lane | Range | Keys (Up / Down, Shift) | Reads as |
|---|---|---|---|
| Loudness | 1 to 127 | 5, Shift 25 | "Kick, step 5, loudness 100" |
| Chance | 0 to 100% | 5, Shift 25 | "Kick, step 5, chance 50%" |
| Repeat | Off, Flam, 2 to 8 | one option | "Kick, step 5, repeat 3" |
| Nudge | -50% to +50% of a step, drawn up or down from a centre line | 5, Shift 25 | "Kick, step 5, nudge -10%" |
| Condition | Always, 1/2, 2/2, 1/3 to 3/3, 1/4 to 4/4, 1/8 to 8/8 | one option, Shift four | "Kick, step 5, condition 2/4" |

Repeat: Off is repeat 1 without a flam, Flam is repeat 1 with one, and 2 to 8 set that repeat without a flam. A stored
value that is not an option still shows its own text ("3 + flam", "3/5"), keeps it until it is edited, and the next key
press moves to the option above or below it.

Press and drag across a lane to set each hit under the pointer to the pointer's height (a discrete lane steps through its
options); a drag is a straight ramp between its pointer samples, previewed in the lane and written once on release as ONE
undo step, with exactly the values it previewed.

**A hit and its bar are one value** (`DrumMachineLink.cpp`). A drag across any lane shows on the grid before release
(the fill's height for Loudness, the [marks](#grid-marks) for the others, also on the repeats past a drum's end), and a
loudness drag on a hit moves its Loudness bar and shows the number, as do Cmd+Up and Cmd+Down after each press. Only
the picked row has bars, so a drag on another row's hit moves no bar and does not change the pick. A live drag never
eases, and Escape restores both. Hovering a hit says "Loudness 80. Drag up or down to change it" with the two keys; a
cell holding several says "2 hits here, loudness 100 and 60". The
previews are display only: the notes, and every path that writes them, read the stored cells.

Each lane is one Tab stop titled "<Lane> lane" with a tooltip: Left and
Right move between the row's hits, Up and Down change the value, each press one undo step. Undo and redo glide a hit's
height in the grid (the fill, and the accent tick fading in or out with it) and its bars in the lanes
([undo glide](../layout/undo-glide.md)); a live drag does not. The grid's cell text also
reads a hit's non-default settings ("Kick, step 5, hit, loudness 100, chance 50%, condition 2/4").

The per-hit values are applied by the snapshot and Track In, never written into the notes' timing.

## Grid marks

A hit's cell shows what its settings do, small and in theme colours (`DrumCellMarks`, painted by
`DrumMachineComponent::paintCellMarks`), drawn with the hit so they grow in and shrink out with it; a dense grid
(cells under 3 px) draws none.

| Setting | Mark |
|---|---|
| Chance below 100% | the fill is drawn dimmer and a small "%" sits at the cell's lower left |
| Repeat above 1 | the hit's [block](#blocks) is cut into that many strikes, joined at the foot (on a coarser grid, across the part of the cell they play in) |
| Flam | a short grace tick at the cell's left |
| Condition other than always | the text ("2/4") at the lower right when the cell is wide enough, else a dot |
| Nudge, or swing on an odd step of its own grid | one tick where the hit plays (swing and nudge add up); an early hit's tick sits at the cell's left edge; each hit of a cell that holds several has its own |

## Per-drum length and swing

Each drum can have its own length in steps (`Clip::drumRows`, set with `TimelineDoc::setClipRowLength`) and its own
swing (`setClipRowSwing`); a drum without them follows the clip. Playback (the snapshot repeats a shorter drum every
`length` steps and swings it by its own amount) is in `TimelineSnapshot`; the grid only edits and shows it.

**Display.** A drum with a length draws an orange edge (the theme's warning colour) after its last step with the step
count beside it. Cells past the edge are ghosts: cell `c` shows what plays there, the hit of cell `c mod length` at 30%
alpha with that hit's marks (a ghost under a row swing reads the row's swing). Notes stored past the edge do not play,
so they are hidden behind the ghosts, and the lanes skip them; lengthening the drum brings them back. An end between two
steps (a length set on another grid) keeps its time and reads "6.5": the cell it cuts is a normal cell, the ghosts start
after it and show the hit playing when each one starts, and the first drag or key moves the end to a whole step. A length at or
past the clip's step count is no length. A ghost is not a hit: **a click, Return, Shift+Return, Delete or a loudness key
on a ghost does nothing** (the cell only takes the focus), and the screen reader says "Closed hat, step 13, repeats
step 1, hit, loudness 100".

**Gestures.** Every row has a handle at its end (its own edge, else the clip's end) that shows on hover with a
left-right resize cursor and the tooltip "Drag to change how long this drum's pattern is" plus the two step keys.
Dragging snaps to steps (at least 1) and previews live: the ghosts follow and nothing is written. Releasing commits ONE
undo step with exactly the previewed length; dragging to or past the clip's end clears the length (a clip longer than
256 steps stops at 256, the model's cap); Escape drops the drag. Right-clicking a row's name (or Shift+F10, the shared
`openContextMenu` action, on a focused name or on the grid's focused row) opens a menu: Length (Clip length, then 1 step
to the clip's step count, the current one ticked; the clip's own count is the same as Clip length), Swing (Clip swing,
then 0% to 100% in tens, the same mapping as the Swing field) and Reset (clears both, one undo step); on a Drum Kit
clip, Change colour..., Use the default colour, Hide pad and Show pad follow after a line (see [A Drum Kit's pads as rows](#a-drum-kits-pads-as-rows)). Each
choice is one undo step and is announced. A right-click on a name opens the menu without selecting the row.

**Keys.** Four rebindable actions in the Drum Machine category act on the row of the focused name, M or S button, else
the grid's focused row (on M and S only the Alt+Shift pair: plain Alt+Left/Right there step along the Tab walk): `drumMachineRowShorter` (Alt+Left) and `drumMachineRowLonger` (Alt+Right) move the end by a step,
`drumMachineRowShorterBar` (Alt+Shift+Left) and `drumMachineRowLongerBar` (Alt+Shift+Right) by a bar of the clip's
grid. Each press is one undo step and is announced; shortening stops at 1 step, lengthening to the clip's end clears the
length, and a press that changes nothing makes no undo step. The grid claims these chords before the timeline's clip-move
chords (also Alt+arrows).

**Names.** A row's name button reads "Closed hat row, length, 12 steps, swing 40%" with what is set.

**Motion.** Ghost cells fade in over 110 ms when a drum is shortened (also while dragging), and the edge slides to its
new place over 160 ms when the change is not a drag. Under Reduce Motion the ghosts take an 80 ms fade and the edge
jumps; with Animations off or off screen both land at once. Menus use the shared popup reveal.

## Ideas

The Ideas button opens a popover grown out of it (`DrumIdeasPanel`, a `CallOutBox` with the shared reveal) holding
starters, fills and one of two sides picked by a switch ("Change this pattern" or "Randomize a new pattern"), each with
a slider, three takes and "Use this". The panel is one size (452 by 414) on both sides and in every state. The pattern
logic is plain functions over notes (`DrumIdeas.cpp`, the counts in `DrumIdeasCounts.cpp`), deterministic for a seed
(real use seeds from the time); what a side remembers is `DrumIdeasState`. Every starter, fill and "Use this" is ONE
undo step; nothing else touches the clip. New hits grow in from left to right, 8 ms per column (none under
Reduce Motion).

**Changed-cell outline.** Any pattern change that is not your own click, stroke or velocity drag on the grid outlines the
cells it changed for 0.8 s in the theme's `changeOutline` colour (a line in the canvas colour just inside parts it from a hit's lane colour, leaving the accent tick clear): undo, redo, ideas, AI edits and presets included. The outline's outer edge is exactly the cell's rounded rectangle, and the hit's fill pulls in under it while it shows, so the lane colour never peeks past it; every border on a cell (resting, stroke preview, this outline) is stroked through `drumcell::strokeBorder` (`DrumCellBorder.h`), one inset rule. The keyboard focus ring on the focused cell (and on a velocity lane's focused bar) goes through the same header, `drumcell::strokeFocusRing`: the theme's ring thickness, concentric with the cell (outer radius = the cell's radius + the ring's reach, square on a dense grid), its inner edge overlapping the cell's edge by half a pixel so no seam or background shows between an empty cell and its ring (a hit stands in from it, see [Motion](#motion)); `ThemeSweepChangeOutline` reads the ring and the tick from painted pixels in every theme at render scales 1 to 3. The grid compares the notes it
last showed with the notes it shows now (`outlinePatternChange`, run by every `refreshFromDoc`), so Cmd+Z of a picked
idea outlines exactly the cells the pick did. After a grid change only cells of the new grid are marked. Reduce
Motion keeps the fade; Animations Off, or a grid not on screen, lands without it.

- **Starters by style**: the chip you press stays lit (a 20% accent wash, an accent border, semibold text, eased by the
  shared button ease, which follows Reduce Motion); pressing it again refills and keeps it lit, and nothing clears it.
  The lit chip is a toggle for the screen reader ("House starter, selected"). The genre is stored on the clip
  (`Clip::drumStyle`, an index of the starter styles, -1 for none; saved as `drumStyle` only when set, copied with the
  clip by duplicate, split, linked clips, copy and paste, and compared by section sync) and shown nowhere on the clip
  or the timeline: it only lights the chip when the popover opens (and after Cmd+Z or Cmd+Shift+Z, through
  `AppUndoAware`) and leans the takes. It is written inside the starter's own undo step, so one undo brings back the
  notes and the genre together. Fills and takes leave it alone. House, Techno, Hip hop, Trap, Drum and bass, Breakbeat, Rock, Funk, Disco, Reggaeton,
  Afrobeat, Lo-fi. A style's one-bar pattern (16 sixteenths on the default rows, Trap with hat rolls on 32nds) is
  repeated across the clip and replaces its notes (from each bar line, when the bar length changes inside the clip: a
  shorter bar drops the end of the pattern). A grid that cannot hold a sixteenth (Trap: a 32nd) of the bar on its
  cells, so also a triplet or dotted one, becomes 16 (32) steps per bar in the same undo step. The tempo is not changed.
- **Fills**: "Snare roll" and "Tom fill" buttons and an "Every 4th bar" toggle (`drumideas::addFill`). A fill replaces
  every note except kicks (35, 36) in the last beat (snare roll: four rising sixteenths on the snare, loudness 60 to 120,
  the last two with repeat 2) or the last two beats (tom fill: eight sixteenths down the toms 50, 48, 47, 45, two each)
  of the clip's last bar; with the toggle on, of bars 4, 8, 12 and so on (the last bar when the clip is under 4 bars).
  A bar the clip cuts short keeps only the hits that start inside the clip. A grid that cannot hold
  sixteenth notes becomes 1/16 in the same undo step (1/32T holds them and stays). One undo step, the changed-cell outline, and an announcement
  ("Snare roll added", then ", grid set to 1/16" when it changed).
- **Two sides**: the switch opens on the side picked last (for the app session). An empty clip opens on Randomize with
  "Change this pattern" greyed (a press, the keys and a screen reader all skip it) and the hint says there is nothing to
  change yet; an undo that empties the clip on the Change side goes to Randomize. Switching cross-fades the slider row,
  stops a playing take and moves nothing.
- **Hits sliders**: one per side, Few to Many, 40 by default. "Hits that change about N" is the new plus gone hits of a
  take, averaged over 32 fixed seeds at every 5%, at least 1 and never lower than the step before; it is counted a take
  at a time (4 ms per tick), the old number staying until the new one is ready (the first time, one take's count stands in until then). "Hits that play about N" is the sum of
  the chances `randomize` draws from, plus the kept kick and snare.
- **Takes**: "Make 3 takes" (then "Make 3 more takes", new seeds) shows three mini grids. Moving the slider remakes
  them from the same seeds: a drag dims them and remakes on release, keys and the wheel remake at once. Pressing a mini
  grid (or Space on it) plays one pass of that take at the project tempo through the single-note audition path, a line
  moving across it, outside the transport. "Use this" replaces this clip's pattern (the grid, swing, humanise and
  per-drum length and swing stay, the clip stays open and a looping "Play clip" keeps going) and then reads
  "In your clip". Under each take: "3 new, 1 gone" or "same hits, new loudness" (Change), "17 hits" (Randomize),
  counted by drum and step against the pattern the takes were made from.
- **When takes stay**: on every change of the document, each side keeps its takes while the clip (grid and length
  included) is still the pattern they were made from, or one of them (that one is "In your clip"), so Use, undo and redo
  keep them; any other change clears them. Making more after using one starts from the clip as it is then.
- **Change this pattern**: the rules move, add and remove ghost hits on the snare and hats, push the kick, swap a closed
  hat for an open one and humanise some velocities; the slider scales how many, per bar of the clip. A kick on a bar's
  first beat and the snare backbeats stay unless the slider is at 95 or above. With a lit style,
  `drumideas::vary(..., style)` then pulls each take toward that style's starter: per bar up to 1 + round(amount * 5)
  of its hits are added and up to half that many hits it does not have, in the drums the style plays, are dropped
  (seeded, so repeatable). A hit the pattern already had is never "added", so a take cannot get back what it just took
  out, and only hits that land on a step of the clip's own grid are added. A one-bar clip with no style gives the same
  take per seed as before the counts scaled with the clip's length.
- **Randomize a new pattern**: the slider is the density; "Keep kick and snare" (greyed on an empty clip) leaves the
  existing kick (35, 36) and snare (38, 40) notes exactly as they are and generates only the other drums.
- **What landed**: after a starter, fill or take the title row says so ("Filled with House", "Take 2 is in your clip")
  with an Undo button, shown while that edit is the newest undo step.

Up and Down step between the popover's controls (the switch and sliders keep Left and Right), Space hears or uses a
take without starting the transport, Cmd+Z undoes, and Escape closes it, returning focus to the Ideas button. Each
result is announced ("Filled with House").

## Selecting and copying

The selection is a set of steps, each one a drum and a column, drawn as one outlined box (per step when the set is not a
rectangle). It belongs to the view, not the project: no undo step, and it is gone after another clip or grid step is
shown, after an undo or redo, after a plain click or arrow key, and on Esc (which first cancels a drag, then clears the
selection, then closes the grid). Removing a drum's row drops its steps from it.

| Keys | Result |
|---|---|
| Cmd+A | Selects every step |
| Cmd+C / Cmd+X | Copies / cuts the selection, else the focused step |
| Cmd+V | Pastes at the focused step, moved as many drums up or down as the focus has moved since copying |
| Cmd+D | Copies the selection right after itself (the box's whole width, empty steps included) and selects the copy, so pressing again carries on |
| Delete | Removes the selection's hits, else the focused step's |

**Where a paste lands.** The clipboard remembers the drum the focus stood on. A paste moves every hit by the rows between
that drum and the focused one, so moving only sideways keeps the hits on their own drums, and a box copied downward
keeps its place. A hit pushed above the first drum or below the last is left out, and the announcement (also in the
status bar) says how many, or that nothing was pasted. The move is none when the copied drum has no row any more.
Another clip opens with the focus on the copied drum, when it has a row there. Paste and Cmd+D leave the focus on its
row, so pressing again never drifts. Guard: `DrumMachinePasteFocusTests.cpp`; scenario `drum-paste-follows-focus.yaml`.

Option-drag, paste and Cmd+D place copies the same way (`DrumMachineClipboard.cpp`):

- The sources are read before anything is replaced, so a copy may overlap them.
- A hit lands in place of what its step held, never on top of it; an empty copied step leaves its target alone.
- Nothing is written past a drum's end or the clip's end.
- Every setting of every hit travels (loudness, chance, repeat, flam, nudge, mute, condition, and the step each was set
  on), even when the Grid was changed between copy and paste.
- In a clip whose [cells start again at a bar line](#cell-mapping), the block's left edge lands on a cell's start and its
  hits keep their distance in beats, so a copied bar lands on the same beats of another bar.
- One undo step. A drag that ends where it began writes none.

Whether a drag copies is decided by Option at the press. A preview of the hits follows the pointer with an
"Option-drag: copy" note, and a box drag or copy drag held at an edge scrolls the grid like a stroke does. The clipboard
keys do nothing while a header control has the keys. Guards: `DrumMachineSelectionTest`, `DrumMachineCopyTest`,
scenario `drum-copy-selection.yaml`.

Motion: copies grow in like any new hit (110 ms) and shrink on undo; the selection box fades in and out; a dropped
drag's preview brightens into the hits instead of growing again, and Esc fades it away. Reduce Motion turns these into
fades.

## Keyboard and accessibility

The grid is one Tab stop titled "Drum machine grid". Arrow keys, Home and End move a focus cell (drawn with the
focus ring), and a cell out of view flies in over 160 ms (at once under Reduce Motion and Animations Off; [motion rules](../layout/animation.md#motion-rules), "View jumps animate"); Return toggles a hit, Shift+Space plays or stops the clip (plain Space plays or stops the song), Shift+Return toggles accent, Cmd+Up and Cmd+Down change loudness
by 10, Cmd+Left and Cmd+Right carry the hit, Shift+arrows extend the [selection](#selecting-and-copying), Delete removes the hit (Cmd+Z puts it back and moves the focus cell onto it; a redo leaves the focus where it is), Escape clears the selection, else closes. Return, Shift+Space (Play clip), Shift+Return, Shift+arrows, Cmd+arrows and Alt(+Shift)+Left/Right (a drum's
[length](#per-drum-length-and-swing)) are rebindable (Drum Machine category in Settings). The focused cell is read out as, for example, "Kick, step 5, hit, loudness 100, accent",
"Kick, step 5, 2 hits, loudness 100 and 60" or "Kick, step 5, empty". Opening the editor focuses the grid. Tab from the grid walks the header: Clips, View switch, Play
clip, Show all drums (skipped while it is greyed), Grid, Swing, Humanise, Variation, the two Move arrows (Return moves the beat and the focus stays) and Ideas, each with a name and a
tooltip; then each drum's name, M and S, top to bottom; then the open lanes; then the lane chips (Left/Right pick a
chip, Return shows or hides its lane) and the picked drum's Density and Chance, then back to the grid. The next Tab leaves for the next region, and Shift+Tab
walks backwards ([Clip editor Tab walk](focus.md#clip-editor-tab-walk)), so Shift+Tab from the grid lands on Chance.
On a name, M or S, Up and Down go to the same control of the drum above or below, and a row out of view scrolls in.
On a lane, Left/Right move between hits (the grid scrolls to the hit) and Up/Down change the value; Alt+Left/Right
leave it for the neighbouring stop. A lane with no hits wears the focus ring round its bars.

## Motion

Hits grow in over 110 ms and shrink out when removed; rows arriving or leaving animate too. Undo and redo take the
same path, because the grid follows every document change: the hits an idea added shrink out and the ones it
replaced grow back. When the step changes, or a time signature moves the cells, every note keeps its block: it slides from its old place to its
new one in 160 ms with its bar in the lanes, so only the gaps close and open, while the new empty cells fade in over the
old ones; undo plays it back, and Reduce Motion fades the blocks in at their new places. Only cells whose notes are all
new grow in, and only cells whose notes are all gone shrink out at their old places (`leavingHits_`), as when an idea
also changed the grid and Cmd+Z puts it back. Move slides the hits one step, undo slides them back, and a hit that goes
round fades out at one end and in at the other. Everything is
time-bounded, lands in its final state at once when off screen or with Animations off, and becomes a plain 80 ms
fade under Reduce Motion.

**The focused hit stands clear of its ring.** The ring stays where it is and the hit under it (its fill, stacked parts,
accent tick and marks; in a velocity lane the bar) steps in 2.5 px (`drumcell::focusInset`), so the empty cell shows
between them whatever colour the row is. A cell or bar with a side under 8 px keeps its fill and the gap goes outside it
instead, under a ring that stands that much further out. The ring moves at once; the step in and out follows over 80 ms
(`drumcell::FocusStepIn`), at once off screen, under Reduce Motion and with Animations off.

## How it is hosted

`TimelinePanelComponent` holds the grid in a `DrumMachineHost` beside `pianoRoll_`, at the same rect with the same
cross-fade. `clipEditorOpen()` is the one test for "an editor covers the clip lanes" (the piano roll, the drum machine or the audio clip
editor, `docs/timeline/clips.md`); the ruler mapping, the toolbar carve, the playhead's local client and the track-list motion
gate all go through it. The piano roll shows a "Drum
machine" chip on Drum Kit tracks that switches back, and `TrackHeaderHost::isDrumKitTrack` is how the panel asks
whether a track's instrument is a Drum Kit.
