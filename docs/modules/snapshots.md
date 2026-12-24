# Module snapshots

A module can store several of its settings ("snapshots") on a small map and blend between them with one ring. Moving
the ring, by hand, by a lane or by a cable, moves every blended knob at once. The map is the LFO's morph map again:
the same weights (`synth::morph::blendWeights`, `blendWeights3D`), the same caps, the same colour slots.

This page covers the engine: `Source/Modules/Snapshots/` and `ModuleBaseSnapshots.cpp`. No card control exists yet.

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

A name, a colour slot, a place on the map (x, y, z, each 0 to 1) and one normalised value per stored parameter.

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
that automation does not have (`AMovingOrJumpingRingSoundsLikeAutomationToTheSameValues`).

## The resting value

The live parameter moves with the ring, so on the message thread `getValue()` is not the setting. Three values exist:

| Read | With | For |
| --- | --- | --- |
| Resting | `synth::restingValueOf(param)` | saving, undo, comparing, the model's view, the base of a modulation ring |
| Shown | `synth::shownValueOf(param)` | what a control shows and what a relative edit starts from: the hand's value while it holds the knob, else resting |
| Live | `getValue()` | what is playing right now |

Resting is the blend at the unmodulated ring, computed from the stored snapshots and never read from the live
parameter. For every parameter that no snapshot drives, both functions return `getValue()`.

**A new message-thread reader that saves, compares or starts an edit uses `restingValueOf` or `shownValueOf`.**
`SnapshotRestingValueTest` captures 50 times under a playing LFO and requires one identical text.

## Edits

A parameter change on the message thread goes to the selected snapshot, or with none selected to the nearest one.
That covers knobs, MIDI, resets and an applied patch. The value is the one passed to the listener, never read back. A
restore, a load and an undo hold a `ModuleSnapshots::ScopedRestore`, under which a change is not an edit.

Selection is not saved.

`removeAllSnapshots` (`SnapshotRemoval.h`) takes the last snapshots away together with the cables into the Snap jacks
and the lanes on the Snap parameters. Call it inside one `AppUndoManager::recordCombinedChange`. The knobs keep the
resting values.

## Storage

The node key `"snapshots"`, next to `"cardView"`: see [patch-format](../ai/patch-format.md#per-node-snapshots) for the
shape and the trust rules. The undo restore for a kept node clears the snapshots when the key is absent. Copy, paste
and snippet files carry them.
