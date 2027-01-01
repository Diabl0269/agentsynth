# Module snapshots

A module can store several of its settings ("snapshots") on a small map and blend between them with one ring. Moving
the ring, by hand, by a lane or by a cable, moves every blended knob at once. The map is the LFO's morph map again:
the same weights (`synth::morph::blendWeights`, `blendWeights3D`), the same caps, the same colour slots.

The engine is `Source/Modules/Snapshots/` and `ModuleBaseSnapshots.cpp`; the card's button and panel are
`Source/UI/Graph/Snapshots/` ([on the card](#on-the-card), [on a macro's card](#on-a-macros-card)).

## Which modules

Every sound source, effect and modulation source, and the Hosted Plugin card, which stores
[its plugin's parameters](#a-hosted-plugins-parameters). Never: plumbing (attenuverters, macro jacks, device inputs,
Poly MIDI, MIDI CC), what plays or records a track, the mixer, the sequencers, the Macros bank, and the Voice Mixer,
whose one knob is a level. `SnapshotPortTest.EveryModuleTypeHasAStanding` lists every type with its reason, and fails
for a new type until it has a line.

To opt a module in:

1. Pass `synth::WithSnapshots{}` to the `ModuleBase` constructor. The bus grows by three input channels.
2. Add the type's channels to the literal table in `snapshotChannelsFor`: the first three free channels above the
   module's widest side. A saved cable names a channel by number, so the table is never derived and never changed.
3. Call `addSnapshotParameters()` as the last line of the module's constructor, so every older parameter keeps its index.
4. Call `prepareSnapshots(sampleRate)` as the first line of `prepareToPlay`.
5. Ask the shared helper first in the four port overrides: `snapInputLabel`, `snapJackCount`, `snapInputPort`,
   `withSnapTargets`. `SnapJacksShowOnlyWhileSnapshotsAreStored` fails if one forgets.
6. A module with voices of its own also gets [notes that move the ring](#notes-that-move-the-ring): name its Pitch,
   Gate and audio inputs in `snapshotVoicePortsFor`, pass `addsPitchInput` when it has no Pitch input, read each
   voice's knobs with `knob()`, and give every stored parameter a line in `SnapshotNotesTests.cpp`.
7. Check that `processBlock` clears or writes output channels only. A channel at or above the output count is the
   source's own buffer, not a copy, so writing there changes what every other module on that cable reads.
   `NoModuleWritesIntoAnInputOnlyChannel` fails for one that does.
8. Read the module's own drawing code: whatever it shows or starts an edit from takes [the resting or the shown
   value](#the-resting-value).

The input channels, pinned by `SnapshotPortTests`:

| Module | Snap X, Y, Z | Pitch, one per voice | Gate, one per voice |
| --- | --- | --- | --- |
| Noise | 10-12 | 13-20, added for snapshots | none |
| Oscillator | 31-33 | 0-7 | 20-27 |
| Wavetable | 33-35 | 0-7 | 23-30 |
| Filter | 39-41 | 19-26 | none |
| VCA | 25-27 | 28-35, added for snapshots | 8-15, its CV |
| ADSR | 16-18 | 19-26, added for snapshots | 0-7 |
| Distortion | 6-8 | | |
| Delay | 7-9 | | |
| Chorus, Phaser, Flanger | 9-11 | | |
| Reverb, Pitch Shifter | 10-12 | | |
| Compressor, Gate | 12-14 | | |
| Multiband Compressor | 14-16 | | |
| Limiter, Ring Modulator, Sample & Hold | 7-9 | | |
| Bitcrusher | 8-10 | | |
| Parametric EQ | 93-95 | | |
| Math | 5-7 | | |
| Comparator | 2-4 | | |
| Envelope Follower | 4-6 | | |
| LFO, Mallet | 11-13 | | |
| Pluck | 12-14 | | |
| Sampler | 24-26 | | |
| Drum Kit | 57-59 | | |
| Hosted Plugin | 64-66, above its 16 audio and 48 modulation inputs | | |

Pluck, Mallet, Sampler and Drum Kit sound several notes but have no Pitch and Gate per voice to tell them apart, so
all their notes follow the ring.

An added Pitch input is hidden and reserved like the Snap jacks while no snapshot is stored.

## What a snapshot holds

A name, a colour slot, a place on the map (x, y, z, each 0 to 1) and one normalised value per stored parameter. A
colour picked by hand is kept beside the slot and wins over it.

**The blend starts at two snapshots.** One alone neither drives the knobs nor takes their edits: a user saves, turns the
knobs and saves again, and the first save must keep what it was saved with. With one stored the Snap jacks exist, and
the ring does nothing.

- A float parameter blends in its normalised range. With the ring on a snapshot it plays as saved: the distance floor of
  the weights is 0.0001 here, not the 0.02 of the Filter's and the LFO's maps, which leaves a neighbour a tenth of the
  map away 2 %. A switch, a choice or a whole number takes the nearest snapshot's value.
- Never stored: `bypassed`, `muted`, `level`, `outputLevel`, `poly`, `dualIO`, `oversampling`, `importMode` and the
  Snap parameters.
  A blend may not switch the module off, jump its loudness, or change its latency or channel layout from the audio
  thread.
- Never stored on one type (`neverBlendsIn`): the Parametric EQ's band On switches, since a switch also claims or frees
  its band's slot; and the Drum Kit's group knobs (Kick Level, Hat Tune), since each writes every pad of its group, and
  the pads' own values are stored. An automated group knob takes its pads from the ring while it moves
  (`pollGroupLinks`), and the ring glides them back.
- The kept-out list names stored parameters that [stay on their own knob](#keeping-a-knob-out).

A module with no snapshots is exactly what it was: the Snap parameters are not exposed, their channels are hidden and
reserved, its saved JSON is byte-identical, and a block costs one relaxed load.

## Keeping a knob out

Right-click a knob, switch or menu and pick **Keep out of snapshots**: the blend leaves it alone in every snapshot, and
it stays where it rests. The item is ticked while the knob is out; picking it again gives the knob back with the values
it had. One pick is one undo step, and it is saved with the snapshots.

- It is in every menu that has the MIDI Learn items, because `appendNodeMidiLearnItems` adds it
  (`KeepOutMenuItem.cpp`). No control menu adds it itself.
- It shows only for a knob that a saved snapshot holds. Under a macro's map the same item keeps the knob out of that
  map: `ModuleSnapshots::keepOutFor` names the map that moves the knob, or would with a second snapshot.

## The ring

`snapX`, `snapY` and `snapZ` are ordinary parameters, so a lane, a MIDI control and a cable all reach them.
`snap3D` says whether the depth counts. The Snap jacks add to the parameters; each is read at the block's first
sample, like every per-block CV, so an unpatched jack adds nothing.

## Per block

`ModuleBase::processBlock` calls `playSnapshots` after the frozen check and before the output stage latches its CV, so
a module that sleeps on silence sees the new values too. `SnapshotBlend::process` adopts the newest table through a
`LockFreeHandoff`, works out the ring, and writes each value with `setValue`. Listeners do not run. Nothing is put back
after the block, and nothing allocates, locks or does I/O.

The first match owns a parameter for the block:

1. **A hand on the knob**, and the wait after it lets go (the same setting as for lanes). Then the value glides back in
   0.3 s. A key or wheel step that ends before the audio thread sees it still holds for at least 0.12 s.
2. **An automation lane.** `AutomationApplier` sets a stamp on every write (`AutomationBinding::ownedByLane`). A stamp
   and not a comparison, because a flat lane writes the value that is already there.
3. **The blend.** Cables on the module's own knobs add on top of it, as they do for a hand-set knob.

A driven module sounds bit for bit like one whose knobs a lane writes to the same values, so the ring adds no click
that automation does not have (`AMovingOrJumpingRingSoundsLikeAutomationToTheSameValues`; for Noise, `ANoisesLevelRampsUnderAJumpingRing`).

## Notes that move the ring

With Poly on, each voice can have a ring of its own, so two notes held together sound from two snapshots. The setting
is `MorphPerNote`, the same one the [Custom filter's shapes](custom-filter.md#per-note-cursors) use, and so are its
modes (Off, By hand, By pitch, Random), its Smoothness and the code that spots a note and glides
(`MorphVoiceCursors`). A note with a snapshot stays on it. A note with none follows the shared ring, cables included,
once it has glided onto it over the Smoothness time.
In mono, and with it Off, there is one ring and the module runs the code it always ran.

**Per block**, after the shared ring, `SnapshotVoices` moves the eight voices and blends a value per parameter and
voice into arrays sized once. The live parameter keeps getting the shared ring's value, so the card and every
message-thread reader see what they saw before. The owner of a parameter is the same for all voices: a hand, a lane or
Keep out takes it from every voice at once. After a hand or a lane lets go, each voice glides from the value they shared
to its own.

**A module reads a voice's knobs** with `ModuleBase::knob(param)` after `selectKnobVoice(v)`; it gives the live value
when nothing is per voice. `knobsArePerVoice()` says which path to take. A module with one shared knob smoother keeps a
second set, one per voice, for that path only (`moveOwnTones`, `moveOwnGains`, `moveOwnEnvelopes`, `playOwnKnobs`): the
set starts from the shared smoother as it stands, and a voice that was silent starts at its own value.

**Which parameters are per voice**:

| Module | Per voice | Follows the ring |
| --- | --- | --- |
| Noise | Type, Color | |
| Oscillator, Wavetable | every stored one | Oscillator's Legato (only the mono voice reads it); the Song key switch and its key (a block lands every voice on one key) |
| Filter | Cutoff, Resonance, Drive, Key Track | Filter Type and Resonance Mode (one engine for all voices); Mix and Pan (one output stage); Shift, Depth, Morph X to 6, 3D and the direction switches (the shapes have notes of their own) |
| VCA | Level | |
| ADSR | every stored one | Legato (only the mono voice reads it) |

With the Filter's Custom type the whole module follows the ring. A cable on a knob adds the same amount to every voice.
One cable is an exception to per voice: while something is patched into the Wavetable's Unison, every voice plays the
same number of unison voices.

**What starts a note.** A new pitch always does. The same pitch again needs something more: the Gate rising where
there is one (Oscillator, Wavetable, ADSR, and the VCA's CV), or the sound coming back after a silent block (Filter,
and a VCA whose CV never rose). So three cases go unseen:

- **Noise** has neither. A repeat of the same note on the same voice is one long note to it, and Random keeps its
  snapshot.
- **Filter** behind a source that never falls silent, such as an Oscillator straight into it, does not see a repeat.
- **VCA**: an envelope that starts again before it has fallen under 0.05 is the same note still.

Turning it off under held notes glides the voices back to the ring in 50 ms before the module leaves its per-voice
path.

**In the panel**: [the notes' section](#the-notes-section).

**For the panel**, on `ModuleSnapshots` from the message thread: `perNote()`, `setPerNote()`, `canPlayPerNote()` (the
module has voices and Poly is on) and `noteDots()` (each voice's place, snapshot, note number and whether it sounds,
read without a lock). The Custom filter's map gets the same dots from `FilterModule::getCustomNoteDots()`.

`SnapshotNotesTests.cpp` holds each voice against a module resting on that voice's snapshot, and a gliding voice against
one whose ring a lane takes the same way.

## A hosted plugin's parameters

A plugin's parameters belong to an instance that loads late, sleeps, may be missing, or comes back as another version.
So its snapshots name them by id (`HostedSnapshots`; `"legacy:<index>"` for one without an id, as lanes do) and bind to
whatever instance is there. The snapshots themselves never depend on it: with no plugin they load, save and undo as
stored. Everything above holds for the blend; this section is what differs.

**Only what differs is stored.** With two snapshots or more, each holds the parameters that are not the same in all of
them. The rest stay on the plugin's own knob, and the plugin's own state keeps them. One that starts to differ later is
added with the value it had to every other snapshot, and one that becomes the same everywhere is let go. A lone snapshot
saves only what differs from the plugin's present values. Some plugins report the state they were given only after their
load has returned, so what one reports in the 5 seconds after a restore counts as those values, not as a change. Undo is
another matter: a turn in the plugin's window is no step, so when a lone snapshot comes back the plugin may be elsewhere
than when it was stored. It is therefore stored with a key (`whole`) that names its complete values, and those are kept
for the session (`wholeSnapshots_`): undo and redo take them from there, and only a file just opened fills in from the
plugin's state beside it. Never stored: the plugin's bypass parameter and one the plugin does not let a host automate. A
switch, a choice or a parameter of 32 steps or fewer takes the nearest snapshot's value.

**At most 512 parameters** (`HostedSnapshots::kMaxDriven`): an Audio Unit takes a lock for every write, and a project
stores each one per snapshot. Those past it, the last in the plugin's own order, stay on the plugin's knob. They are
never dropped in silence: `leftOut()` names them and is saved, and the panel says how many there are.

**Writing.** `HostedSnapshotBlend` runs in `HostedPluginModule::processBlock` with the instance that block renders. The
table names the instance it was made for and is skipped for any other, so an index never reaches a plugin it was not
looked up in. A parameter with a cable is blended through its slot's resting value and the cable adds on top; any other
gets `setValue`. An unchanged value is not written again, so a resting ring costs the plugin nothing. An instance that
goes is unbound first (`unbind`): no listener, driver entry or table is left with a pointer into it.

**What counts as an edit.** A plugin reports every change through one callback, also the blend's own, perhaps rounded and
late. `HostedSnapshotsEdits.cpp` decides:

| Reported | Then |
| --- | --- |
| Inside a gesture (the card's knob, most plugin windows) | an edit, at once |
| No gesture, one parameter alone, and the blend had written nothing for 500 ms when it came | an edit |
| No gesture, while the blend moves | taken for an echo or a side effect: the blend goes on |
| Several at once, or a program change | the plugin's doing: what the snapshots move returns to the blend, the rest is the plugin's |

So a program change keeps the snapshots, and a plugin whose window sends no gestures can be edited only while the ring
rests. An edit made in the plugin's own window is no undo step, as before; undoing something else keeps it.

**The plugin's state chunk** is opaque and holds live values, so under a playing LFO every reading differs. What compares
(the undo history's "after") uses the last chunk again while nothing but the blend has moved the plugin
(`HostedPluginModule::encodedPluginState`, `PluginStateCapture`). What may be put back or leaves the app (a step's
"before", a save, a copy, sleep) is always read fresh. After any load the driven parameters are put at their resting
values, so it does not matter where in its sweep a chunk was taken. A change of state with no parameter (a wavetable picked in
the plugin's window) is not noticed by the undo history while the ring moves; the next save has it.

**For the card**, on `getSnapshots()->hosted()`: `differing()`, `drives(id)`, `restingValue(id)`, `shownValue(id)` and
`leftOut()`. `params()` and `values` are empty for a plugin; `ModuleSnapshot::plugin` holds its values by id. Kept-out
names are plugin parameter ids. A plugin has no voices here, so `canPlayPerNote()` is false. The
[card's part](#a-hosted-plugins-card) is below.

Tests: `Tests/Plugin/Snapshots/`.

## One map for a whole macro

A macro can have snapshots too: one map whose snapshots hold the knobs of every module inside it, nested macros'
modules included. The engine is `MacroSnapshots`, `MacroSnapshotNodes`, `ModuleSnapshotsShare.cpp` and
`HostedSnapshotsShare.cpp` here, and `MacroSnapshotLatch` in `Source/AudioEngine/`.

**Nothing writes into another module.** The macro publishes one table and one ring; each member blends its own share of
it in its own block step. For that a member has a second `ModuleSnapshots`, its *share* (`share()`), with its own
`SnapshotBlend`, made the first time a macro's map reaches it and kept for the module's life. A hand, a lane, a glide
and a restore treat the share as they treat a module's own snapshots.

### Which members take part

Every type that has module snapshots, and hosted plugins. A member of any other type stays on its own knobs, and
`modulesWithoutSnapshots(graph, macros, macroId)` names them so the panel can say so.

### Who moves a knob

A hand, then a lane, then one blend. Of the blends that could reach a knob, the first here does, and no other:

1. The module's own snapshots, when it has two or more. The macro then moves that module's Snap X, Y and Z and nothing
   else of it.
2. The nearest macro around it with two snapshots or more. A macro with one snapshot or none lets the next one out
   through.
3. An outer macro. Where an inner macro blends, the outer one moves the inner map's Snap X, Y and Z instead of the
   modules in it.

`ModuleSnapshots::macroReaches` is that rule. A knob that changes hands keeps the value it rested at: one that comes
back to a macro, or a module that joins one, gets its present value in every snapshot that has none for it.

The three values of [the resting value](#the-resting-value) hold for a macro as they are: resting is the macro's blend at
its unmodulated ring, `restingValueOf` and `shownValueOf` find it, and `drivenRestingValueOf` says whether any
snapshots drive a knob. A knob edit goes to the macro's selected snapshot, or its nearest.

### The hidden node

The macro's Snap X, Y, Z and 3D are parameters of a node of its own, type "Macro Snapshots", named by the macro's
`snapshotNode`. So a lane, a MIDI control and a cable reach the ring as they reach any parameter, and its uuid is
stable. Its `ModuleSnapshots` holds the list; a snapshot's `members` holds uuid, then parameter id, then value.

- **It is never shown.** No card, no place on the canvas, in the palette, in auto-arrange, in a module count or in a
  snippet's module count. A model is shown neither the node nor the attenuverters that only feed it, and an id it
  picks for a new module may be the hidden node's (`macroSnapshotWiring`). It has no audio and no output.
- **It is no member of its macro.** `Macro::members` does not list it.
- **It exists exactly while the macro has a snapshot.** `syncMacroSnapshots` keeps that true: it gives every node the
  modules its macro reaches now, and removes a node without a macro or without a snapshot. The undo records that hold
  the macros run it after the change and before the "after" reading, so a module added, removed or grouped is in the
  same undo step as what it did to the map.

| Action | The snapshots |
| --- | --- |
| Save, load, undo | in the node's own JSON, `"snapshots"`, like a module's |
| Copy, paste, duplicate, snippet | go along; `SnippetMacroSnapshots.cpp` gives every uuid in them its new one, so the copy moves its own modules. Copying modules without their macro leaves them behind |
| Fold, unfold | no difference |
| Ungroup, or a macro that loses its last member | gone; the modules keep the knobs they rested at |
| Delete the macro | gone with it |
| Module added | joins with its present knobs in every snapshot |
| Module removed | leaves with the knobs it rested at; its values are forgotten |
| Last snapshot deleted | use `removeMacroSnapshots`: cables and lanes on the ring go with the node |

### One ring for every member, in any order

Members render in any order and on several threads. So the ring is read once, before the graph renders:
`MacroSnapshotLatch::play` runs in `renderPass` right after the automation, outer macro first, and writes each map's
`MacroRing`. Members only read it. The modulation it adds is what the hidden node saw at its jacks in the previous
block, so a cable on a macro's ring is one block late, by the same amount with any number of threads; a lane, a hand
and MIDI are not late. The first block after `prepareToPlay` has no modulation yet.

`linkMacroSnapshots` ties maps to members on the message thread, from the nodes alone, whenever the timeline is
published and on the graph's own change broadcast: a paste or a regrouping on the canvas publishes no timeline, so
`syncMacroSnapshots` sends that broadcast when it changed anything. The latch goes over through an `EpochExchange`,
as the timeline does, and each member's table through its own `LockFreeHandoff`.

### A hosted plugin as a member

Two `HostedSnapshots` then share the one instance, the card's own and the share's. One moves the plugin at a time, and
each takes the resting values of the other for the plugin's own. The macro's snapshots keep the same economy: only what
differs, 512 parameters a plugin, `MacroSnapshots::leftOut()` for the rest. Loading another plugin into the card makes the
macro forget the old one's values.

A macro's lone snapshot is stored like a module's: less what each plugin's own state says, with a `whole` key per member.
The complete values stay with the member's share (`wholeSnapshots_`), so they outlive the hidden node, which an undo step
takes away and makes again. Until a plugin has settled after a restore the snapshot is left as it was read
(`MacroSnapshots::fillPlugin`, `HostedSnapshots::awaitLone`). It is completed before the first change of the plugin that
is not part of the restore, before snapshots start to move the plugin, or when the 5 seconds are over; the share's timer
runs until then.

### Limits

- Notes do not move a macro's ring (`canPlayPerNote()` is false on its map).
- A model's patch or a shared one may not carry a macro's snapshots: the node type is refused, and so is the key.

### For the panel

`macroSnapshotsNode(graph, macros, macroId)` finds the node, null while the macro has no snapshots, and
`snapshotsOf(node->getProcessor())` is an ordinary `ModuleSnapshots`: list, selection, `keptOut`, ring and 3D work as on
a module. `params()` is empty; a kept-out id is `MacroSnapshots::keptOutId(uuid, paramId)`. Inside one
`recordGraphTimelineAndMacroChange`:

- first snapshot: `addMacroSnapshotsNode`, then `capture` and `setList`;
- last one deleted, or all: `removeMacroSnapshots`.

`drivingMacro()` on a member's snapshots says which map moves it now.

Tests: `Tests/Modules/Snapshots/MacroSnapshot*Tests.cpp` and `Tests/Plugin/Snapshots/HostedMacro*Tests.cpp`.

## The resting value

The live parameter moves with the ring, so on the message thread `getValue()` is not the setting. Three values exist:

| Read | With | For |
| --- | --- | --- |
| Resting | `synth::restingValueOf(param)` | saving, undo, comparing, the model's view, the base of a modulation ring |
| Shown | `synth::shownValueOf(param)` | what a control shows and what a relative edit starts from: the hand's value while it holds the knob, else resting |
| Live | `getValue()` | what is playing right now |

Resting is the blend at the unmodulated ring, computed from the stored snapshots and never read from the live
parameter. For every parameter that no snapshot drives, both functions return `getValue()`. A mapped controller's takeover, lights
and screen read the shown value too.

**A new message-thread reader that saves, compares or starts an edit uses `restingValueOf` or `shownValueOf`.**
`SnapshotRestingValueTest` captures 50 times under a playing LFO and requires one identical text.

A drawing that is dragged (a band on the EQ's curve, a pad's controls) holds the parameters it moves with a gesture for
as long as the pointer is down, so the blend leaves them under it, and starts each move from the shown value.
`restingValueOf` and its siblings live in `RestingValue.h`, apart from `ModuleSnapshots.h`, which few files need.

## Edits

A parameter change on the message thread goes to the selected snapshot, or with none selected to the nearest one.
That covers knobs, MIDI, resets and an applied patch. The value is the one passed to the listener, never read back. A
restore, a load and an undo hold a `ModuleSnapshots::ScopedRestore`, under which a change is not an edit.

A selection belongs to its snapshot, not to its place in the list, so deleting an earlier one leaves it alone.
Selection is not saved.

`removeAllSnapshots` (`SnapshotRemoval.h`) takes the last snapshots away together with the cables into the Snap jacks
and an added Pitch input and the lanes on the Snap parameters. Call it inside one `AppUndoManager::recordCombinedChange`. The knobs keep the
resting values.

## Storage

The node key `"snapshots"`, next to `"cardView"`: see [patch-format](../ai/patch-format.md#per-node-snapshots) for the
shape and the trust rules. The notes' settings live in it as `"perNote"`, absent while they are Off with nothing set
up. The By hand key map stores places in the list, moved along when the list changes; a deleted snapshot's notes become
unassigned. The undo restore for a kept node clears the snapshots when the key is absent. Copy, paste
and snippet files carry them.

## On the card

A card whose module holds snapshots has a Snapshots button at the left of its header chips; its three dots are hollow
with nothing saved and filled otherwise. It opens a floating panel beside the card. The parts:

| Part | Owns |
| --- | --- |
| `SnapshotsCard` | the button, the panel's life and place, what the card asks (cable ends, rings, keys) |
| `SnapshotsPanel` | Add snapshot, the map, the ring's knobs, their marks and dots |
| `SnapshotPanels` | one per canvas: which panel is open, what it covers, the dot on a button, a drop on it |
| `SnapshotKnobDisplay` | what the card's knobs show |
| `SnapshotListAdapter` | the list, and the notes' setting, as the shared morph map, `ShapeMapController` and `PerNoteBar` edit them |
| `SnapshotsPanelNotes.cpp` | the notes' section: the bar, when it shows, why it is greyed |

**The panel** is a child of the canvas, not a popover: it stays open while the card's knobs are turned, takes cables and
moves with its card. The Snap controls live there only, never in the card's More row. The button, Esc and Cmd+W close it. One is open at a time. A module that goes takes its panel with
it; a card rebuilt for the same node (an undo, a load of the same project) shows it again. It lets go of its parameter
attachments in `SnapshotsCard::detach`, before the card's processor can be freed.

**Adding** always saves the knobs as they are now, and the ring goes to the new dot, so the sound never changes. The
second dot lands across from the first; later ones land under the ring, or in a free spot while the ring sits on a dot.

**Motion.** The panel grows out of the button's centre and shrinks back into it with the pickers' motion
(`popup_motion::growStyle`); one that is turned round on its way goes on from where it is. A dot added to a blend takes
the ring there in one 160 ms glide, and Snap X and Snap Y turn with it. A removed module's panel closes the same way, as
a picture (`LeavingSnapshotsPanel`). Reduce Motion only fades the panel.

**Keyboard.** The button is a Tab stop of the card; Return opens the panel with the keys on the dot the knobs edit (on
Add while the map is empty): focus selects a dot, so any other would take the next knob turn from the sound. Tab goes
round Add, the dots, the ring, the sliders, the knobs, 3D, the notes' section (mode, Smoothness, octave down, keys,
octave up) and Close; a full map turns Add off, which takes it out of the walk. A control that goes while it holds the
keys (a knob under one snapshot, the last dot) hands them to the map, or to Add (`SnapshotsPanel::rescueKeys`). Esc
gives them back to the button.

**Which snapshot a knob edits** is written beside Add snapshot. Clicking a dot selects it for editing and leaves the
ring where it is. With none selected the nearest dot lights while a knob is turned.

**What the knobs show.** The blend writes live values without telling anyone, so `SnapshotKnobDisplay` is the one writer
of a driven control. A switch, a menu, a row of segments and the length knob of a synced time (with its feel picker)
take the nearest snapshot's choice; a turn of the length knob stays in the feel it shows. It leaves a held knob alone, keeps a released one for the engine's own wait and then eases it back
in the engine's 0.3 s, follows a playing lane, and glides every knob in 160 ms when the ring is moved by hand. Under a
cable on the ring the knobs rest and each one's modulation ring shows how far the sound is from rest
(`SnapshotsCard::ringInfos`: live minus shown). No depth band is drawn: how far a knob can travel depends on the whole
map.

### A hosted plugin's card

The same button, panel and knobs; `SnapshotKnobDisplay` drives a plugin's knob, switch or menu through
`HostedParameterAttachment`, which stops writing while the snapshots drive the parameter and shows only what a hand set
in the plugin's window. What differs:

- **With no plugin loaded** (missing, asleep, still loading) the button is off and its tooltip says why. A panel that is
  open then stays open, since the snapshots are the project's: its Add is off with the same reason, and the
  button still closes it. Closed without a plugin, it gives the keys to the card, as a button that is off takes none.
- **Knobs come and go with the instance.** The card's display drops them before they are deleted
  (`SnapshotsCard::controlsGoing`), and new ones show the blend at once.
- **Rings.** A plugin's parameters have no channel of their own, so a ring made by the moving snapshots alone gets a
  channel from `kHostedRingChannelBase` up, and a knob with a cable keeps its one ring on that cable's channel.
- **What does not move.** With parameters past the limit of 512, a line under the ring's knobs says how many settings do
  not move with the ring. It comes and goes with the panel's height, like the notes' keys.
- **The notes' section** is always greyed: "This module plays all notes together."

### The notes' section

Under the knobs, with the ring (two snapshots or more): **Notes move the ring**, Smoothness, and with By hand the keys.
It is the Filter window's own `PerNoteBar` in its stacked look (`PerNoteBar::Look`), so the two cannot drift.

- **The panel's height** follows it frame by frame (`SnapshotsPanel::bodyHeight`): the key row fades while the panel's
  bottom edge moves, and nothing above it does. Near the bottom of the view the panel moves up only as far as it must.
- **Greyed**, with the reason where the hint stands: "Turn Poly on so each note can have its own snapshot." with Poly off,
  "This module plays all notes together." without voices, and the Filter's Custom type, which has its own setting. What
  is stored stays, and shows.
- **The Pitch cable** comes with the mode, in its undo step ([Per-note Pitch
  cable](../layout/cables.md#per-note-pitch-cable)). By hand and By pitch need it; Random only on a Noise, which hears
  of a note no other way. With no source to take it from the hint says to wire one. Removing the snapshots takes the
  cables on an added Pitch input with them.
- **The map** shows each held note as a [named dot](../layout/visualizers.md#notes-on-the-map). A module
  with nothing in its Gate cannot tell when a key is let go: a pitch stays up, and an Oscillator before a Filter never
  stops. There a dot ends with its key, not with the release after it, read at the Pitch cable's source or, with no
  cable (Random), at the voice chain's (`heldVoicesAt`). The Filter's own map does the same.

**Cables** on Snap X, Y and Z end on the panel's knob while it shows and on the button's corner otherwise
([where a cable parks](../layout/cables.md#on-the-snapshots-button)).

### On a macro's card

A folded macro has the same button at the left of its header chips and the same panel, over
[the macro's map](#one-map-for-a-whole-macro). `SnapshotsCard` knows its card only through `SnapshotsHost`: the module
card's half is `SnapshotsCardModuleHost.cpp`, the macro's is `MacroSnapshotsHost`. An open macro's border has neither
bypass nor mute, so it has no Snapshots button either; the ring plays on, and the panel closes with the fold. What
differs from a module's card:

- **There is no node before the first save.** Until then the panel shows an empty map of its own; Add makes the node and
  the snapshot in one undo step (`SnapshotPanels::addToMacro`), and deleting the last one takes both away. An undo or
  redo of either swaps the map under the open panel in place (`SnapshotsCard::rebind`).
- **The panel holds the node it shows** (`SnapshotsHost::Map::keepAlive`), so a node that an undo or a load takes out of
  the graph lives until the panel has let go of its parameters.
- **Which knobs show the ring:** the face's (`MacroFaceBodyHost::snapshotControls`), and each member's own card while the
  macro is open. An edit of either goes to the macro's snapshot that the panel names.
- **What does not move** is one line: the modules that have no snapshots, a plugin's settings past the limit, or both.
  Its tooltip names the modules. Modules with nothing but bypass and mute are not counted.
- **Cables** end [on the knob or the button](../layout/cables.md#on-the-snapshots-button), as on a module's card.
- **Its name.** The hidden node takes the macro's name (`nameMacroSnapshotNodes`), so a lane or a modulation list reads
  "Growl, Snap X".
- **No notes section:** notes do not move a macro's ring.

Tests: `Tests/UI/Graph/Snapshots/`.
