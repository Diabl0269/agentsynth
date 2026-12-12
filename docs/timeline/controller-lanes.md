# Controller lanes

A MIDI clip can carry controller curves (mod wheel, expression, any CC 0 to 119) drawn under its notes and played
back with them.

## Drawing them

The strip under the piano roll's note grid has a chip in its left gutter naming what it shows: `Vel` (the velocity
sticks), `Mod`, `Exp`, or `C74` and the like for another controller (the tooltip names it in full). Click it (or Return with it focused) for the list: Velocity, Mod wheel
(CC 1), Expression (CC 11), every controller the clip already has a curve for, and Other controller for any number.
`pianoRollNextLane` (Ctrl+Shift+V on macOS, Ctrl+Alt+Shift+V elsewhere) steps through the same list and opens the strip.
The choice belongs to the roll, not to the clip.

The curve is the timeline's own automation lane editor, so drawing, the Draw, Line and Erase tools, selection, typing
a value, segment shapes and the keyboard work exactly as in [point editing](../control/point-editing.md). It runs over
a private one-lane scratch document (`PianoRollControllerLane`, `Source/UI/PianoRoll/ControllerLane/`); each committed
gesture is written to the clip as one undo step. Edit keys typed with the curve focused act on its points, never on the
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
