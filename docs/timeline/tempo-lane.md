# The tempo lane

Where the song's tempo changes live: a lane pinned under the ruler that never scrolls away with the tracks, with every
tempo drawn as a point and every ramp as a sloped line. Time signature changes stay flags on the ruler. The tempo map
itself (jumps, ramps, saving) is in [`transport.md`](transport.md#tempo-and-time-signature-changes).

## Opening and folding

- **The Tempo button** sits on the Add row of the header column, at the left of Add, with the same chip size, height
  and corner radius as Add (both are `ToolbarButton`s in the Inline layout, so they line up exactly in every theme), 4 px apart so the chips never touch. It
  is lit while the lane is open. Left from Add reaches it (Right goes back; Up and Down from it go where they go from
  Add). A click, Return or Space on it, or the rebindable "Show / Hide Tempo Lane" action (no
  default key; command palette) opens or folds the lane.
- **The lane grows from under the button's row.** Its top edge is the ruler's bottom edge, the bottom of the button's
  row, on every frame; only its bottom edge moves, and the tracks below slide with it. The motion is the lane blocks'
  own (160 ms `easeOutCubic`, retargeted from where it stands), its content is cut at the moving edge, never squashed,
  and Reduce Motion, Animations Off or an off-screen timeline land it at once. Folding is the same motion back into the
  row.
- **Kept between sessions** as the user setting `timelineTempoLaneOpen` (default folded: one press away).
- **Hidden while a clip editor covers the lanes** (piano roll, drum machine, audio clip editor), like the Sections
  strip: the editor maps the ruler through its own zoom.

## Editing points

The curve is the timeline's own `AutomationLaneEditor` over a private one-lane scratch document, as the piano roll's
controller lanes are ([`controller-lanes.md`](controller-lanes.md)), so every key and mouse gesture of
[point editing](../control/point-editing.md) works: double-click adds a point, drag or Alt+arrows move it, Delete
removes it, the segment menu (right-click a line, or the menu key) sets its curve.

- **A point is a tempo at a bar.** The lane's view is the panel's (its bar lines sit on the ruler's to the pixel) with
  snap fixed to whole bars, so a point always lands on a bar line, where a tempo change lives. The first point is
  bar 1's tempo.
- **A sloped segment is a ramp, a step is a jump.** The curve of the segment into a point says how the tempo arrives:
  Linear ramps into it, Hold jumps at its bar. A bent (Bezier) segment plays as a straight ramp and a Jump segment as a
  jump; the lane then reloads what the song plays.
- **One gesture is one undo step**, recorded at once (`MainComponent::recordTransportStep`, not the transport's
  debounced poll), so Cmd+Z undoes exactly that edit and the next one is its own step. Undo, the ruler's popover and a
  project load reach the lane through the panel's tempo-revision poll. The panel polls only while the timeline shows,
  so its first poll can come after a load: that poll draws the lane and the flags' ramp slopes too, at once and without
  motion.
- **Meter changes are kept.** Removing a tempo point at a bar that also changes the time signature clears only its
  tempo.
- **The range** is 40 to 200 bpm, widened in steps of 20 only for a tempo outside it (with 20 bpm of room;
  `tempoLaneRange`), shown at the top and bottom of the lane's header. A fixed scale is what lets every edit, undo and
  redo glide the points (the editor's own restore glide, its restore source being the app's undo) instead of
  rescaling the curve under them.
- **Reloads keep what the eye already has.** After the curve's own edit the editor takes the reloaded points as its
  drawn state, so the undo after it glides from them; the last point keeps the curve it is drawn with (no segment
  follows it), so an undo that takes away a ramp added from the ruler is a removal the editor glides, not a re-shape
  that lands at once. The ruler's flag for a ramp carries a slope glyph ([`transport.md`](transport.md)).

## Code

`Source/UI/Timeline/TempoLane/`: `TempoLane` (the component, its button and the fold motion), `TempoLanePoints`
(points from the song and back, the range). The panel lays it out between the ruler and the clip rows
(`TimelinePanelLayout.cpp`), wires it in its constructor (`TimelinePanelComponent.cpp`) and tells it each time
the view moves; the app records its edits in `MainComponentSetupTimeline.cpp`. Tests: `Tests/UI/Timeline/TempoLane/`
(points, one undo step per edit, the button and the lane staying joined on every frame of the fold, in all four
themes).
