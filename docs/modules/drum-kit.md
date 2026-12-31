# Drum Kit pads

The Drum Kit plays **pads**. A pad is one note that plays one sound. The drum voices are listed in
[`modules.md`](modules.md#drum-kit-module), and recorded kits are covered in
[`sampler-instruments.md`](sampler-instruments.md#drum-kit). Code: `Source/Modules/DrumKit/` (`DrumKitPads.h` for the
table, `DrumKitModulePads.cpp` for the message thread, `DrumKitModulePadAudio.cpp` for the audio thread) and
`Source/UI/Graph/ModuleComponent/DrumKitPads/` for the card.

## The model

- **Always 32 slots.** `padCount` (4 to 32 in steps of 4, default 8) only sets how many pads the card shows. Every pad
  answers its note whatever the count. Lowering the count hides pads and never deletes their settings.
- **A pad** has a kind (`kit`, `builtIn`, `file`, `instrument`), a sound (the General MIDI note of the built-in drum it
  plays, or none), the note it answers (the key that triggers it, editable on the card), a name, and for a file pad the file.
  - Pads 1 to 20 start on the 20 notes the kit always played, each playing its own drum.
  - Pads 21 to 32 start on free notes with no sound, so an old project's silent notes stay silent. When the count first
    shows one of them, it gets a built-in sound (China plays the crash, Tambourine and Splash play crash 2, and so on).
- **Kinds.**
  - A `kit` pad plays the loaded kit's region for its sound, and the built-in drum when the kit has none.
  - A `builtIn` pad plays the synth drum.
  - A `file` pad plays its audio file from `Start` (0 to 1 of the file). `Decay` is how long it holds, then a 50 ms
    fade.
  - An `instrument` pad plays a module on the canvas: see [Instrument pads](#instrument-pads).
  - Picking a kit on the card makes every pad a `kit` pad and turns every Recorded switch on, in the load's undo step.
- **Per-pad knobs.** Each pad has its own `pad<N>Level` (0..1), `pad<N>Tune` (-12..+12 semitones), `pad<N>Decay`
  (0.02..4 s, centred on 0.4 s) and `pad<N>Start` (0..1). These are ordinary automatable parameters. They are hidden
  from the AI's schema, catalog, automation targets and patch diffs.
- **Group parameters** (`kickLevel`, `hatTune`, `closedDecay`, ...) keep their ids. Setting one writes every pad that
  plays a drum of that group. The hats split: `closedDecay` reaches the closed and pedal hats, `openDecay` the open hat.
  The write happens on the message thread from a parameter listener. Automation sets values on the audio thread with
  no listener call, so a per-block poll writes the pads there. On a restore, group parameters come before the pad
  parameters, so saved pad values win.
- **Two pads on one drum both sound.** Each pad has its own voice. A closed or pedal hat chokes every open-hat pad
  (synth, file or recording).
- **State.**
  - `"padCount"` and `"pads"` (one object per slot: `kind`, `sound`, `note`, `name`, `shown`, `instrument`, `pitch`),
    plus `"tuneScale"` (`followSong`, and the own key's `root`, `mask`, `name`; only when set) and `"padFiles"` (32 paths, registered in `ModuleFileRefs` so a project collects them).
  - All of it is written only when the table differs from the defaults, so an untouched kit saves what it saved before.
  - Everything is clamped on read, and a file pad without a file reads as a built-in pad.
  - File pads decode on `DeferredAssetLoads` while a project opens.
- **Status bar count.** A recorded hit counts as a voice until its sound ends (`displayVoiceCount` reads the recorded pool's active voices): a drum one-shot's tail is the sound and Note-Off is ignored, so there is no held key to follow. This differs on purpose from the Sampler, Pluck and Mallet, which count keys held ([`sampler-instruments.md`](sampler-instruments.md)).
- **Threads.** The table and the decoded samples reach the audio thread as one immutable `PadSnapshot` under a
  try-lock (as with `InstrumentPlayer`). Replaced snapshots and samples wait in message-thread lists until the audio
  thread lets go of them.

## Migration

A project saved before pads opens as 8 pads carrying its group values, and renders the same samples as the old kit.
`DrumKitMigrationTests` proves this:

- It saves a kit with every group off its default through `ProjectBundle`.
- It strips the pad parameters and state, so the file looks like an old save.
- It reopens the file and compares a 22-hit beat against `LegacyDrumKitRender.h`, a copy of the old engine (max
  difference under 1e-4). A second beat, on a fresh load, plays the other note of each shared voice.
- The old kit is handed the 7-bit velocity a note-on carries, as the module reads it.
- Another test shows the comparison catches a kit that ignored the saved values.

One intended difference: two notes that shared an old voice (35/36, 38/40, 42/44, 49/57, 51/59) now overlap instead
of restarting each other, and the second one starts from a fresh voice instead of the filter state the first left.

## Kits in a Sampler

A kit loaded into a Sampler (Edit map) says it is best played from the Drum Kit module and names its pads ([sampler-instruments](sampler-instruments.md#the-map-window)). Note 36 (C1, the kick) is heard with the kick's Recorded switch on (the recording) and off (the synth kick), and in a Sampler with the kit loaded (`DrumKitRecorded.NoteC1IsAudibleWithKickRecordedOnAndOff`, `ASamplerWithTheKitLoadedPlaysNoteC1`).

## The card

The card is 280 px wide. From the top:

1. The clip knobs, **Density** and **Variation**, over the line "For all clips that play this kit". They act on every
   [drum clip](../timeline/drum-machine.md#density-chance-and-variation) whose track plays this kit: Density 50% and
   Variation 0% leave the clips as written. Each takes a cable, needs none, and can be undone, saved, automated and
   learned like any knob (`clipDensity`, `clipVariation`). With no track playing the kit they are dimmed, still turn, and
   the line reads "No track plays this kit yet"; the change fades. Notes played live and a cabled sequencer are never
   thinned. The AI does not see them. Source: `DrumKitClipKnobs`.
2. The kit picker.
3. The master Level. It takes a mod cable (an LFO or envelope dropped on the knob moves the whole kit's level live),
   on input channel 0, which has no gutter jack (see [Mod cables](#mod-cables)).
4. The **Pads** stepper:
   - "-" and "+", or Up/Down, Left/Right, + and -, step it by four.
   - Typing a number and Return sets it, rounded up to a multiple of four.
5. The pad grid.
6. A caption line.
7. The picked pad's controls.

The group tabs and the Recorded switches are gone from the card (layout revision 3). Every Drum Kit parameter except
`level` is `isEditedElsewhere` (the clip knobs are bound by `DrumKitClipKnobs`, the pads' by `DrumPadControls`).

- **Grid.**
  - Four pads a row, pad 1 top left. Pads are 44 px tall up to 16 pads, 38 px above.
  - Each pad shows its [colour](#a-pads-colour) as a dot and a kind mark in the accent: a
    wave for a file, piano keys for an instrument (both 12 px wide, at the same place).
  - The pad's name sits under them, cut with an ellipsis.
  - The picked pad has an accent ring that slides 120 ms to a new pick. A sound dropped on a pad does not slide it: the
    drop target's outline (same rectangle and 2 px stroke as the ring) becomes the ring in place.
- **Mouse and keys.**
  - A click plays the pad (it [lights](#hit-light)) and picks it.
  - Shift+click and the arrow keys pick it without a sound. The caption then says "Closed hat picked (no sound)" for
    about two seconds.
  - Home/End go to the first and last pad. Space and Return play the picked pad.
  - Cmd, Ctrl and Alt keys pass on to the app's shortcuts.
- **Caption.**
  - "3 hidden pads keep their sounds" while pads beyond the count hold a setting of their own: a changed note, name,
    sound or file, or a knob off its default.
  - While a sound is dragged from the Sounds view: "Drop on a pad to play this sound there", or "Drop to make Snare
    play this sound" over a pad.
  - Otherwise a one-line hint: "Click to play, right-click for a sound".
- **Controls.**
  - The picked pad's dot, name and **Trigger key**: a note field (`CardStepper`, id `drumPadNote`) with the MIDI note that
    triggers the pad, as a drum map's input note, e.g. "D1 (38)". It is the key a keyboard, a clip or a controller
    sends to strike the pad, never the pitch the drum makes (Tune does that). Up/Down/Left/Right step it, a double-click
    or Return types a note ("C1", "c#2" or "38"; text that is no note changes nothing), Cmd-click resets it to the pad's
    default. Two pads on one note both sound. Code: `DrumPadControls::refreshNote`,
    `DrumKitPadsSection::setPadNoteUndoably`, `synth::drums::parseNote`.
  - The **Sound** row: what the pad plays ("Snare, built-in", "kick.wav, audio file", "Pluck 1, instrument") on a
    button that opens the Sound menu, plus Open for an instrument pad. See [A pad's sound](#a-pads-sound).
  - Then Level, Tune and Decay, plus Start for a file pad or Sound's pitch for an instrument pad. The panel's height is
    the same for every pad.
  - Decay dims while the pad plays a recording or an instrument.
  - The last row is the **Tune scale** (`FollowKeyField`, id `drumPadTuneScale`): the key Tune lands on, "No scale · own" by
    default (every semitone), an own key ("D Dorian · own") or "Song key · D Dorian". It is one key for every pad. Tune
    reads as the interval above the key's root (0 is the root), so a drag, a typed value, the wheel and the arrow keys
    land only on the key's notes (a tie goes down); with no key, or a song key of "No key", Tune is free. A pick is one
    undo step and is saved under `"tuneScale"` (only when set, so an untouched kit saves nothing). It changes the knob's
    steps, not the sound: automation, group knobs and the AI still write any value. Code: `tunescale::wire`
    (`TuneScaleSnap.h`, the helper any Tune or Pitch knob adopts) over `snapTuneToKey` / `stepTuneInKey` in
    `SequencerScaleSnap.h`, the engine the piano roll and the sequencers share.
  - The knobs re-bind to the pad's own parameters, so a drag is one undo step like any card knob.
  - Switching pads never fades the panel. The name, note and Sound row change at once, and each of the four knobs
    glides its drawn value (the arc and the value box) from the old pad's value to the new pad's over 160 ms
    `easeOutCubic`; the parameter itself is final at once. A second pick or an undo mid-glide goes on from the value
    drawn. No in-between or old value is ever written to a parameter: a press, wheel turn or value key on a knob
    mid-glide first lands it on the parameter's value, so the gesture works from the real value. Level, Tune and Decay slide sideways when the new
    pad's kind changes the column widths (a file pad has a fourth column); Start, Sound's pitch and Open fade in and out
    in place (160 ms in, 110 ms out). The picked pad's mod ring fades in as the old pad's fades out and follows the
    glide. Under Reduce Motion the values land at once and the knobs fade in over 80 ms from a floor of 20%; with
    Animations Off, or off screen, everything is instant. Undo and redo of a knob change glide the same way
    (`UndoGlideSurfaces`: "Drum Kit pad knob"); automation and MIDI controllers move the knob frame for frame. Code:
    `DrumPadControlsGlide.cpp`, tests `DrumKitPadGlideTests.cpp`.
- **Show on card.** Each pad can be hidden: see [Hiding a pad](#hiding-a-pad).
- **Undo.** A count change is one undo step, and the card resizes to match. So is every Sound choice, a reset, a
  pitch change and a drop.
- **Accessibility.**
  - The clip knobs are the first two Tab stops, before the kit picker: "Density, clips on this kit" and "Variation,
    clips on this kit".
  - The stepper reads "Pads, 16 of 32 maximum".
  - The grid is one Tab stop after the stepper: group "Drum pads". Each pad is a child button named "Snare pad,
    built-in sound, 2 of 8", which a screen reader can press.
  - A pick announces "Snare picked".
  - The panel is the group "Snare controls", and its knobs read "Level: Snare".
  - Escape on a knob returns focus to the grid.
  - Trigger key is a stepper like Pads, named "Trigger key for Snare"; the Tune scale field is named "Tune scale, own key" or
    "Tune scale, following song key". Both are Tab stops with the shared focus ring (Tab goes Trigger key, Sound, the knobs,
    Show on card, then Tune scale).
  - The Sound button reads "Sound for Snare, Pluck 1, instrument"; Return or Space opens its menu. Open reads "Open
    Pluck 1 on the canvas". Sound's pitch is a stepper like Pads.
  - Shift+F10 (or the context-menu key) on the grid opens the picked pad's menu.
- **Test mode.** The grid (`drumPads`) reports `padCount`, `pickedPad`, `lastPlayedPad` (1-based, 0 for none),
  `pickedName`, `pickedKind`, `pickedSound`, `visiblePads` (the shown ones), `soundOutline` (a sound drag is over the card) and `dropTargetPad`.
  `padHits` ("1:4,3:1": pad and how often it has been struck) and `litPads` follow the [hit light](#hit-light); the
  drum machine's `drumRowLights` reports `rowHits` and `litRows` by note.
  The Sound row is `drumPadSound`, Open is `drumPadOpenInstrument`, Sound's pitch is `drumPadPitch`, Trigger key is `drumPadNote` and the Tune scale is `drumPadTuneScale`.
  The instrument ring is `padTargetMark` on the canvas. Scenarios: `Tools/ui-verify/scenarios/drum-kit-pads.yaml`, `Tools/ui-verify/scenarios/drum-kit-pad-sound.yaml`, `drum-kit-pad-shown.yaml`, `drum-kit-pad-note.yaml`, `drum-kit-follow-key.yaml`. The grid also reports `padNotes` ("2:F#1*": pad, note, * where the key moved it); the switch is `drumFollowSongKey`, the tick `drumPadFollowKey`, the Root field `drumPadRoot`.

The **Drum machine** button under the pads is always live. With a track playing the kit it opens the
[drum machine](../timeline/drum-machine.md) on the clip under the playhead; with none it adds a
[Drum Sequencer](drum-sequencer.md#the-kit) cabled to the kit's Midi In as one undo step and moves to it, and pressed
again it only moves there. Its tooltip says which of the three a press does now.

## Following the song key

The **Follow song key** switch (parameter `followSongKey`) makes each tonal pad play the note of the song key nearest
its own, halfway going down, with the same `MusicalScale::snapPitch` the sequencers and Fit to key use.

- **What moves.** An instrument pad (its Sound's pitch plus Tune), the built-in drums with a clear fundamental (kick,
  toms, snare body) and a file pad that has a **Root** note. Rim, clap, hats, cymbals, cowbell and recorded kit sounds
  stay put. A file pad's Root is filled from a note in the file's name ("vox A#3") when the file is chosen.
- **Per hit, nothing is written.** The shift is added when the pad is struck; the stored pitch and Tune never change, so
  switching off brings every note back. An instrument pad's note-off uses the pitch its strike sent, so a key change
  while it rings still ends it. With no song key every pad plays its own note.
- **Defaults.** On for a kit that is added (by hand or by AI); off for any saved kit without the value (a project,
  preset, snippet or undo state from before), so old work renders the same.
- **Per pad.** **Follow key** (the card or the pad menu) opts a pad out; saved only when off.
- **On the card.** The switch row above the pads names the key ("No key", or "Off" with the switch off) and glows once
  when the key changes. A following tile shows the note it sounds, in the accent when the key moved it. The picked pad
  reads "F3 → E3", or why it stays put ("No pitch", "Recorded", "Set root"). The Tune scale row dims while the song key
  decides the picked pad's note. The caption names two instrument pads the key put on one note.

## Hit light

A pad that is struck lights in its dot colour, and so does its row name in the drum machine. Every way of striking a
pad counts: a clip, a keyboard or controller, a click, and pads that play a built-in drum, a file, a recording or an
instrument module.

- **Brightness** follows velocity (a soft hit still shows). The light is full at once and fades over 200 ms. It follows
  the hit, not the sound: a long cymbal does not stay lit, and nothing is lit after Stop.
- **Settings.** Reduce Motion: held 60 ms, faded over 80 ms. Animations Off: flat for 150 ms, no fade (the light is
  information, so it is not switched off).
- **A click** lights at once; the sound's own hit a moment later keeps the brighter level, so there is no second blink.
- **Readability.** The fill goes only as far toward the pad's colour as keeps the name readable; a rim in the pad's
  colour carries the rest, and a band of the pad's surface keeps the picked ring apart from the light.
- **Hidden pads** light the caption softly while it speaks of them ("4 hidden pads keep their sounds", "2 hidden").
- **The drum machine** lights the row name of every shown pad on the struck note. The Sampler has no pads and no light.
- **Counters.** The audio thread publishes one lock-free word per pad, hit count and velocity together
  (`DrumPadHits.h`), written where every strike passes (`DrumKitModule::triggerPad`). A muted or bypassed kit counts
  nothing.
- **UI.** `HitLights` (`UI/Layout/HitLight.h`) reads those words once per display frame while its component is on
  screen, takes what it finds first as already seen (opening a project lights nothing) and repaints only the pad or row
  whose light changed. Tests: `DrumKitPadHitTests.cpp`, `DrumKitPadLightTests.cpp`; scenarios `drum-hit-light*.yaml`.

The grid stands 6 px out of its pads on every side (`DrumPadGrid::kRingRoom`), so its keyboard focus ring goes round
the pads instead of over them.

## Mod cables

The kit takes a cable on its master Level (read live, every block) and on each group knob (`kickLevel`, `kickTune`,
`kickDecay`, `snareLevel` ... `cowbellDecay`, `closedDecay` and `openDecay` included) and on the two clip knobs: 25 targets, declared once in
`DrumKitModule::kModTargets` (see [one list per module](modulation.md#one-list-per-module)). The group knobs have no
widget on the card, so their cables are made from the port panel and the AI.

A group knob's cable is read on the sample a pad of its group is struck, and applied on top of that pad's own value
for that hit only. It is never written into the pads or the group knob: the saved project is the same with or without
a cable, and a hit already ringing keeps what it was struck with. A card audition reads the cable at the start of
its block. A cable dropped on a pad knob (Level, Tune, Decay or Start of the picked pad) binds to THAT pad's parameter, not to
whichever pad is picked: pick Snare and drop an LFO on its Level knob and Snare follows the LFO; pick Kick and the knob
shows no ring (the cable keeps moving Snare); pick Snare again and the ring is back. The cable is added on the strike
sample to the pad's own value, like a group cable, and never written into the pad. A pad knob is named "Pad N Level", "Pad N Tune", "Pad N Decay" or "Pad N Start" (capitalised, like every control name; the id, `pad1Level`, is what the project and the AI use), and a mod menu lists its cable as "Drum Kit · Pad 1 Level". A kit takes at most 32 pad cables
(`kMaxPadModSlots`, on the channels after the list from `kPadModSlotBase`); the 33rd drop is refused with a status
message. The slots are claimed on demand through `synth::ModSlotHost` (shared with hosted plugins), freed when the last
cable of a slot is removed, and saved under `modSlots` only when at least one is bound, so an untouched kit saves and
renders as before. The AI never sees pad cables: they are not in its schema, catalog, patch context or diff.
While its pad is picked, a pad cable ends on the knob with a mod dot beside it, a real control like any knob's dot: a
press-drag on it changes that cable's amount as one undo step, a plain click opens its panel, Tab reaches it after its
knob. The knobs have no fixed parameter, so their gestures read the pad they show now from the card's MIDI Learn
registry. A cable whose pad is not picked has no knob to land on: it ends on the right edge of that pad's tile in the pad grid, level with its middle
(a pad hidden from the card: at the card's left edge level with the top of the pad panel), with a landing dot that picks
the cable up, each parked cable at its own place ([cables](../layout/cables.md#knob-landing)), and picking a pad
glides the ends between the knob and that place, starting when the panel's knobs move to the new pad (a plain move
under Reduce Motion, at once under Animations Off).
Scenario: `Tools/ui-verify/scenarios/drum-kit-pad-cable.yaml`.

## A pad's colour

A pad's colour belongs to the pad, never to its sound. Until the person picks one it is the colour of the drum its slot
holds in a new kit (`synth::ui::defaultPadColour`), so swapping the Snare's sound, loading a kit or Reset to kit sound
leaves it. The card's dot, the picked pad's swatch and the drum machine's row all read one function,
`synth::ui::padColour`.

- **Change it** with the swatch beside the picked pad's name, **Change colour...** in the pad menu or the drum machine's
  row menu, or the recolour key (Alt+C) with focus on the pads, the pad's controls or a row
  ([Recolour Focused Item](../control/recolour-focused-item.md)). The shared colour picker previews live; closing it is
  one undo step, and closing on the colour it opened with records nothing. A row edit colours every shown pad on the
  row's note; a row with two such pads shows the first one's colour.
- **Use the default colour** (both menus) goes back.
- Only a picked colour is saved (`"colour"` on the pad). A project saved before pads had colours therefore opens with
  each pad in its slot's colour, including a pad whose sound had been swapped.
- An undo or redo eases the dot, the swatch and the row to the restored colour.

## A pad's sound

The Sound row's button opens the **Sound menu** (`DrumPadSoundMenu`). Right-click on a pad, or Shift+F10 on the grid,
opens the **pad menu**: Play, Replace from file..., Reset to kit sound, [Change colour... and Use the default
colour](#a-pads-colour), Hide pad (H; Show pad when the pad is hidden),
Show all pads (enabled while a pad is hidden; "Hide the 3 again" while the Show all chip is lit), then the same groups
inline. The current choice
has a tick.

- **Audio file**: Choose a file..., and Recent files (pad files chosen this session plus the files this kit's pads
  play, newest first, at most eight).
- **Built-in drum sounds**: Kick, Snare and Clap, and a "Hats, toms and cymbals" submenu with the other 17.
- **Instruments on your canvas**: every instrument module except a Drum Kit, a Sequencer or a Poly Sequencer
  (`DrumKitModule::canPlayFromPad`).
- **Use the kit's sound**: a submenu, named after the loaded kit, of the sounds it has a recording for.
- **Reset to kit sound** (Sound menu, after a line): the pad's default for the kit's Recorded setting. The pad keeps
  its note, name position and shown state.

Each choice is one undo step. Choosing a built-in drum on a file pad replaces the file without asking; Undo brings it
back.

### Pad marks and sound text

The mark at a pad tile's top right (a wave for an audio-file pad, piano keys for an instrument pad; a built-in or kit pad has
none) and the Sound row's text animate when the bound pad's kind or sound changes, by menu, Return on the Sound row,
drop, Undo or Redo (the same edit, so the keyboard animates like the mouse).

- **Motion.** A mark that appears fades in over 160 ms; one that goes fades out over 110 ms; changing between two marks
  cross-fades (the old one is gone at 110 ms, the new one is full at 160 ms). The wave also grows from its centre
  outward on the way in and shrinks into the centre on the way out (`waveReveal`, the wave's own opacity as the width of a
  clip band centred on the mark, so Undo then Redo shrinks then grows); Reduce Motion is the plain fade only. The keys
  mark only fades. The Sound row's text cross-fades on the
  same clock (`markfade::alphaAt`, `Source/UI/Layout/MarkFade.h`). Reduce Motion is an 80 ms fade; Animations Off, off
  screen and the first layout paint the final state at once.
- **Per pad.** `DrumPadGrid` keeps one opacity per pad and mark (`markAlpha`). A change during a fade starts from the
  opacity the mark has now, a refresh that changes no mark leaves the fade alone, and every fade ends fully drawn.
- **Not a change.** Picking another pad changes the Sound row's text at once; only an edit of the bound pad fades it.
- **Test mode.** The grid reports `markFading`, `pickedMarkPercent`, `pickedWavePercent`, `pickedWaveRevealPercent` and `ringLeft`; the pad panel reports
  `soundTextFading` and `soundTextPercent` (and `moving` covers the text fade). Scenario:
  `Tools/ui-verify/scenarios/drum-kit-pad-mark-motion.yaml`, `drum-kit-drop-ring-wave.yaml` (drop on another pad, undo, redo).

### Instrument pads

An instrument pad sends a note to its module instead of playing a sound of its own. Choosing "Note only" was
deliberate: the graph does not change, and the module plays wherever its cables already go.

- **The note.** Pitch is the pad's Sound's pitch (default C3, 60) plus Tune rounded to semitones; velocity is Level
  times the hit's velocity. Decay does not apply. The note-off is sent when the hit's note ends, or 0.25 s after a
  click on the card (`kAuditionHoldSeconds`). A second hit releases the first note before it starts.
- **Delivery.** Each module has a `NoteInbox` (`Source/Modules/NoteInbox.h`): a lock-free FIFO that
  `ModuleBase::processBlock` drains into the block's MIDI before the module runs, at most 32 events a block. A full
  inbox drops note-ons but never note-offs. The note lands in the module's current or next block.
- **The link.** A pad stores only its module's `uuid`. `publishSamplerMidiWiring` (run after every graph change, a
  project load and an AI patch) resolves it to the module's inbox and republishes the pads, and counts a Sampler a pad
  plays as MIDI-fed. A pad whose module is gone is silent, and its row reads "Pluck 1, removed, silent".
- **A track's whole chain hears the note.** A track feeds one MIDI source to its instrument and to the modules that
  shape it (the ADSR that opens the VCA, a Poly MIDI, a filter). When the pad's module has such a source, the pad's
  note and note-off go to the module and to every other module that source feeds, through one `NoteFan`
  (`Source/Modules/NoteInbox.h`, up to 8 inboxes), so the pad sounds as the track does. A Drum Kit is never in the fan.
  A module with no MIDI source gets its own inbox alone. The fan is built by `publishSamplerMidiWiring` on the message
  thread, and a relink that finds the same modules keeps the same fan, so a held note is not cut.
- **What sounds.** The Sound menu lists every MIDI instrument except a Drum Kit and the sequencers. Struck from a pad
  (held MIDI hit or a card click) each one sounds on its own outputs: Oscillator and Wavetable at the pad's pitch plus
  Tune (the mono Oscillator is a free-running source, so the note sets its pitch; behind a VCA and ADSR it needs the fan above), Pluck, Mallet, and a Sampler that has
  a sample loaded. Poly MIDI turns the note into pitch and gate voltages for other modules and has no audio of its own.
  `DrumKitInstrumentPadsRender` renders every listed module this way, so a module added to the menu is checked at once.
- **Words.** An instrument pad's tooltip reads "Plays <module> on your canvas, no cable needed: ..." and its spoken
  name "<pad> pad, instrument, plays <module> on your canvas, 3 of 8"; once the module is gone both say it was removed
  and the pad is silent.
- **Open** selects the module's card and centres the canvas on it (or on its collapsed macro).
- **The link shows on the canvas.** While the pointer is on an instrument pad, or the pad was reached with the arrow
  keys (until the pointer really moves onto a pad, a click, or Tab away; JUCE's repeat report under a resting pointer does not count), the card of the module it plays gets a glowing accent ring: a 2 px line round the card's edge, on its own corners, with a 4 px
  wash at 0.25 alpha spreading outward, the same painter (`paintAccentGlow`, `UI/Graph/AccentGlow.h`) as the folded macro's cable-drop
  hint (`PadTargetMark`, on the canvas beside the card, so it
  follows zoom and pan; it takes no clicks and is not in the accessibility tree, since the pad's name already says what
  it plays). A module in a folded macro rings that macro's card. The ring fades in (160 ms) and out (110 ms) with
  `FadeVisibility`, 80 ms under Reduce Motion, at once with Animations Off; it never slides: pointing from one
  instrument pad to another whose module is elsewhere fades one ring out while the other fades in. Pointing does not
  select the card or move the canvas; only Open does. Why a ring and no cable by default: Reason and VCV Rack draw a gate cable
  because they are racks of jacks; Ableton's Drum Rack, Bitwig's Drum Machine and Maschine show what a pad plays by its
  name or a chooser. The pad keeps the note link (no cable, so the track's whole chain still hears it) and the ring
  shows where it goes. Tests: `DrumKitPadsCardTests` (pointer, keys, folded macro, fades); scenario
  `drum-kit-pad-rings-its-instrument.yaml`.
- **A cable instead of only the ring (optional).** The preference "Drum Kit: draw a cable from a pad to its
  instrument" (Preferences, Graph behaviour; also by name in Cmd+K; setting `drumPadTargetCable`, off by default)
  adds a cable from the pad's right edge to the card's left edge whenever the ring shows; the glow stays. It is a
  picture, not a patch connection: nothing is added to the graph, the project or undo, and it takes no clicks. It
  wears the colour a MIDI cable from the kit would, draws out and pulls back with the motion of every other cable
  (`CableRetractAnimator`, so Animations and Reduce Motion rule it), follows a moved card, and ends on the folded
  macro's card when the module is folded away. Turning the preference off while pointing pulls it back. A canvas
  scrolled so that the pad or the card is out of view shows the part of the cable in view. Code:
  `DrumKitPads/PadTargetCable.{h,cpp}`; tests: `DrumKitPadsCardTests`; scenario `drum-kit-pad-target-cable.yaml`.
- Bypass, stop and all-notes-off release every held instrument note.

### Dropping a sound on a pad

A sound dragged from the Sounds view onto the pad grid goes to the pad under the pointer only, as one undo step,
and the pad becomes a file pad. While the drag is over the grid every pad has a faint accent outline, the pad under
the pointer a full one, and the caption says what the drop will do. A drop elsewhere on the card falls through to the
canvas (a new Sampler). One audio file dragged in from Finder lands on a pad the same way. After the drop the pad
is named after the file and the caption says "Snare now plays kick.wav" for a moment. A sound never opens an
insert gap on the canvas, so the card stays put while the pointer travels to the pads
([layout](../layout/layout.md#making-room-for-a-module-dropped-between-others)).

The picked pad's Level, Tune, Decay and Start knobs are MIDI-learnable: right-click one and pick
"MIDI Learn 'Pad 2 Level'...". The learn is for the pad that was picked, so after learning Snare's Level and picking
Kick, the controller still moves Snare's level and Kick's knob stays put. Each pick re-binds the four knobs'
right-click and mapped badge to the picked pad (`ModuleComponent::rebindMidiLearnable`, fed by
`DrumPadControls::onKnobBound`). The learn is saved with the project like any other.

## Hiding a pad

- Each pad has a **Show on card** switch under the picked pad's knobs ("Show on card: Cymbal"; tooltip "Show Cymbal
  on the card ... even when Show all is off"), and **H** flips it for the picked pad while the grid has focus
  (Cmd/Ctrl/Alt+H pass on to the app). The box is ticked only for a pad the person chose to show
  (`DrumKitModule::padKept`: shown and not brought back by Show all), so a pad Show all revealed reads unticked.
  Ticking it (box, H or the pad menu's "Show pad") calls `keepPadShown`, one undo step that clears only that pad's
  `revealed` flag: Show all's second press then hides the other brought-back pads and leaves this one.
- A hidden pad leaves the card grid and the pads after it move up. The pad shrinks over 110 ms and the others slide
  over 160 ms; Reduce Motion is an 80 ms fade and Animations Off is instant. The card height follows the rows.
- A hidden pad stays picked if it was, so the switch can bring it back. Arrow keys, Home and End skip hidden pads.
  A pad's name for a screen reader counts the shown pads ("Cowbell pad, kit sound, 7 of 7").
- The caption line under the grid reads "N hidden" (or "N shown again"); the **Show all** chip sits on the Pads row,
  between the "Pads" title and the count stepper, at a fixed place (the same x whichever state it is in, so a press
  never moves it). It is the shared toggle pill (the lane chips' and the card footer's look), 20 px tall, Tab-reachable
  with the pill's focus ring (Tab goes label, chip, stepper), Return presses it (Space stays the transport's), named
  "Show all hidden pads" with a tooltip that says what a press does now. It fades in and out with the count; a pick
  hint or a drop hint takes the caption line for its time and leaves the chip alone. The Pads row starts a
  `cardbody::kBlockGap` under the Level box, so the stepper never touches its value box.
- **Show all is a toggle.** The first press switches on every pad, also those beyond the count, and remembers exactly
  the pads it brought back (`Pad::revealed`). The chip is then lit and the caption reads "N shown again"; the second
  press hides exactly those pads again and forgets them. The label stays "Show all" in both states, so the chip never
  changes width under the pointer. Hiding again never asks the "has hits" question: it restores the person's own
  earlier choice.
- **When the remembered set is dropped.** Any Shown change made by hand (the switch, H, the pad menu's Hide or Show
  pad, the drum machine's row menu) forgets it, so the chip reads plainly as Show all again and its second press never
  hides a pad the person has just decided about. Undo and a project load bring it back with the pads; a count change
  and Reset to kit sound keep it. A press of Show all that has nothing to show leaves it alone.
- **Hiding never mutes.** A hidden pad keeps its sound and note, so its hits still play. Hiding only decides what the
  card, and the [drum machine](../timeline/drum-machine.md#a-drum-kits-pads-as-rows), draw.
- A hidden pad's hits are not drawn in the timeline clip's note preview either, and the other rows close up.
- Hiding a pad whose drum has hits in a clip of a track playing the kit asks first: "Cowbell has 1 hit; hide it
  anyway?", with a "Don't ask again" box (user setting `drumKitAskBeforeHidingPad`). Showing never asks.
- The pad menu (right-click, Shift+F10) has the same actions: Hide pad or Show pad, and Show all pads (or "Hide the N
  again" while the chip is lit). The drum machine's Show all button and its row menu's Hide pad and Show pad reach the
  same undo steps (`DrumPadShown.h`: `setPadsShownUndoably`, `toggleShowAllPadsUndoably`), with the same words
  (`showAllText`).
- Each switch, and each Show all press, is one undo step. `shown` is saved per pad and `revealed` only on a remembered
  pad; a kit with every pad shown and nothing remembered writes nothing new, so older projects load as before.
