# Controller lanes

A MIDI clip can carry controller curves (mod wheel, expression, any CC 0 to 119) drawn under its notes and played
back with them.

## Drawing them

Under the piano roll's note grid sits a stack of lanes, top to bottom, each with a chip in its left gutter naming what it
shows: `Vel` (the velocity sticks), `Mod`, `Exp`, or `C74` and the like for another controller (the tooltip names it in
full). Click a chip (or Return with it focused) for the list: Velocity, Mod wheel (CC 1), Expression (CC 11), every
controller the clip already has a curve for, Other controller for any number, then Add lane and Remove this lane.
`pianoRollNextLane` (Ctrl+Shift+V on macOS, Ctrl+Alt+Shift+V elsewhere) steps the lane the keys are in (the focused one,
else the last one used, else the top) through the same list and opens the strip.

**One lane per thing shown.** Velocity, and each controller, shows in one lane at most. Picking something another lane
shows swaps the two lanes (the menu item says so: "Velocity (swap with lane 2)"); the cycle key skips it.

**Adding and removing.** The `+` at the bottom-left of the last lane's gutter (Return or Space with it focused, or Add
lane in any chip's list) adds a lane under the others, as Cubase's Create Controller Lane does: Velocity if no lane shows
it, else Mod wheel, Expression, the clip's own controllers, then the lowest number nobody shows. The `x` at the
bottom-left of each lane's gutter (Delete with its chip focused, or Remove this lane) removes that lane; on the only lane
it hides the strip, which the header's Velocity chip shows again. A new lane rises in from the strip's bottom edge and
the grid gives up the room as it comes; a removed lane's picture sinks away in the slot it left while the lanes below
rise to close it (`PianoRollVelocityLane::kLaneSlideMs`, a shorter slide under Reduce Motion, none with Animations Off).
Focus moves to the new lane's chip, or the next lane's chip after a remove.

**Keys.** Tab walks each lane in turn: its chip, its `x` (and the `+` on the last lane), then its plot (the curve, or the
velocity strip itself).

**Remembered.** What each lane shows and its height are kept in the app's settings (`pianoRollControllerLanes`, e.g.
`v:64;1:48`), not in the project: the lanes belong to the roll, not to a clip. With nothing remembered the strip is one
Velocity lane. The model (one lane per thing, the swap, what a new lane shows, the text form) is `ControllerLaneSet`
(`Source/UI/PianoRoll/ControllerLane/`), shared so the drum grid's lane can follow the same pattern.

The curve is the timeline's own automation lane editor, so drawing, the Draw, Line and Erase tools, selection, typing
a value, segment shapes and the keyboard work exactly as in [point editing](../control/point-editing.md). Each lane runs
over its own private one-lane scratch document (`PianoRollControllerLane`, `Source/UI/PianoRoll/ControllerLane/`), so two
lanes never share points; each committed gesture is written to the clip as one undo step. Edit keys typed with the curve focused act on its points, never on the
notes. A lane with no points shows a flat line at the controller's resting value; dragging it sets one point at the
clip's start.

## The data

`Clip::ccLanes` holds one `CcLane` per controller, points in clip-relative beats with the same curve and tension as an
automation breakpoint. `TimelineDoc::setClipControllerLane` is the one write. A project saves a clip's `controllers`
only when it has some, so older projects load and save unchanged.

Every clip operation carries the curves with the notes: split, join, duplicate (linked clips share them), copy and
paste, trim and range cut (the cut leaves a point holding the value there on both sides), and the edge sizing rules
(`Source/Timeline/ControllerLanes.h`). MIDI file export writes them as CC events. They are never part of anything sent
to the AI.

## Playing them

`TimelineSnapshot` flattens each track's curves into one run per controller in absolute beats: a clip's curve holds its
first value from the clip's start and its last one until the next clip's curve; muted clips are left out. Track In
(`TimelineControllerSender`) sends the value on MIDI channel 1, sampled every 32 samples and exactly on each point,
ahead of the notes on the same sample, and only when it changes. It is a function of the play position, so a locate or a
loop wrap sends the value at the new position. Stopping, muting the track, bypass, or deleting the curve sends the
controller back to rest (0, except volume 100, pan and balance 64, expression 127).

The piano roll's clip preview (Play clip) does not send curves.

## Hearing them

A curve is only audible where something listens to MIDI controllers: a hosted plugin does, and in the built-in modules
the [MIDI CC module](../modules/modules.md#midi-cc-module) turns one controller into a CV for any modulation input. MIDI
Learn binds hardware controllers only; a clip's curves do not drive learned mappings.
