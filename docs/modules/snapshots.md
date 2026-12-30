# Module snapshots

A module can store several of its settings ("snapshots") on a small map and blend between them with one ring. Moving
the ring, by hand, by a lane or by a cable, moves every blended knob at once. The map is the LFO's morph map again:
the same weights (`synth::morph::blendWeights`, `blendWeights3D`), the same caps, the same colour slots.

The engine is `Source/Modules/Snapshots/` and `ModuleBaseSnapshots.cpp`; the card's button and panel are
`Source/UI/Graph/Snapshots/` ([on the card](#on-the-card)).

## Which modules

Noise, Distortion, Delay, Chorus, Phaser and Flanger. `SnapshotPortTest.EveryModuleTypeHasAStanding` lists every
other type as "later" or "never" with a reason, and fails for a new type until it has a line.

To opt a module in:

1. Pass `synth::WithSnapshots{}` to the `ModuleBase` constructor. The bus grows by three input channels.
2. Add the type's channels to the literal table in `snapshotChannelsFor`: the first three free channels above the
   module's widest side. A saved cable names a channel by number, so the table is never derived and never changed.
3. Call `addSnapshotParameters()` as the last line of the module's constructor, so every older parameter keeps its index.
4. Call `prepareSnapshots(sampleRate)` as the first line of `prepareToPlay`.
5. Ask the shared helper first in the four port overrides: `snapInputLabel`, `snapJackCount`, `snapInputPort`,
   `withSnapTargets`. `SnapJacksShowOnlyWhileSnapshotsAreStored` fails if one forgets.

## What a snapshot holds

A name, a colour slot, a place on the map (x, y, z, each 0 to 1) and one normalised value per stored parameter. A
colour picked by hand is kept beside the slot and wins over it.

**The blend starts at two snapshots.** One alone neither drives the knobs nor takes their edits: a user saves, turns the
knobs and saves again, and the first save must keep what it was saved with. With one stored the Snap jacks exist, and
the ring does nothing.

- A float parameter blends in its normalised range. The weights have a distance floor, so with the ring exactly on a
  snapshot the others still count a little: about 0.006 % a map-width away, 2 % a tenth of the map away. A switch, a choice or a whole number takes the nearest snapshot's
  value.
- Never stored: `bypassed`, `muted`, `level`, `outputLevel`, `poly`, `dualIO`, `oversampling` and the Snap parameters.
  A blend may not switch the module off, jump its loudness, or change its latency or channel layout from the audio
  thread.
- The kept-out list names stored parameters that stay on their own knob.

A module with no snapshots is exactly what it was: the Snap parameters are not exposed, their channels are hidden and
reserved, its saved JSON is byte-identical, and a block costs one relaxed load.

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

## Edits

A parameter change on the message thread goes to the selected snapshot, or with none selected to the nearest one.
That covers knobs, MIDI, resets and an applied patch. The value is the one passed to the listener, never read back. A
restore, a load and an undo hold a `ModuleSnapshots::ScopedRestore`, under which a change is not an edit.

A selection belongs to its snapshot, not to its place in the list, so deleting an earlier one leaves it alone.
Selection is not saved.

`removeAllSnapshots` (`SnapshotRemoval.h`) takes the last snapshots away together with the cables into the Snap jacks
and the lanes on the Snap parameters. Call it inside one `AppUndoManager::recordCombinedChange`. The knobs keep the
resting values.

## Storage

The node key `"snapshots"`, next to `"cardView"`: see [patch-format](../ai/patch-format.md#per-node-snapshots) for the
shape and the trust rules. The undo restore for a kept node clears the snapshots when the key is absent. Copy, paste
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
| `SnapshotListAdapter` | the list as the shared morph map and `ShapeMapController` edit it |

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

**Keyboard.** The button is a Tab stop of the card; Return opens the panel with the keys on the dot the knobs edit
(on Add while the map is empty): focus selects a dot, so any other would take the next knob turn from the sound. Tab goes round Add, the dots, the ring, the sliders, the knobs, 3D and Close; a full map turns
Add off, which takes it out of the walk. A control that goes while it holds the keys (a knob under one snapshot, the
last dot) hands them to the map, or to Add (`SnapshotsPanel::rescueKeys`). Esc gives them back to the button.

**Which snapshot a knob edits** is written beside Add snapshot. Clicking a dot selects it for editing and leaves the
ring where it is. With none selected the nearest dot lights while a knob is turned.

**What the knobs show.** The blend writes live values without telling anyone, so `SnapshotKnobDisplay` is the one writer
of a driven control. A switch, a menu, a row of segments and the length knob of a synced time (with its feel picker)
take the nearest snapshot's choice; a turn of the length knob stays in the feel it shows. It leaves a held knob alone, keeps a released one for the engine's own wait and then eases it back
in the engine's 0.3 s, follows a playing lane, and glides every knob in 160 ms when the ring is moved by hand. Under a
cable on the ring the knobs rest and each one's modulation ring shows how far the sound is from rest
(`SnapshotsCard::ringInfos`: live minus shown). No depth band is drawn: how far a knob can travel depends on the whole
map.

**Cables** on Snap X, Y and Z end on the panel's knob while it shows and on the button's corner otherwise
([where a cable parks](../layout/cables.md#on-the-snapshots-button)).

Folded macros, plugin cards and the other built-ins have no button.
