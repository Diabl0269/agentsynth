# The tempo lane

Where the song's tempo changes live: a lane pinned under the ruler that never scrolls away with the tracks, with every
tempo drawn as a point and every ramp as a sloped line. Time signature changes stay flags on the ruler. The tempo map
itself (jumps, ramps, saving) is in [`transport.md`](transport.md#tempo-and-time-signature-changes).

## Opening and folding

- **The Tempo button** is a small icon-only button at the right end of the Add row in the header column: Add comes first
  and takes the rest of the row, as tempo changes are used far less. Both are `ToolbarButton`s in the Inline layout, so
  they share height and corner radius in every theme, 4 px apart so the chips never touch. Its tooltip and screen-reader
  name are "Tempo", and it is lit while the lane is open. Right from Add reaches it (Left goes back; Up and Down from it
  go where they go from Add). A click, Return or Space on it, or the rebindable "Show / Hide Tempo Lane" action (no
  default key; command palette) opens or folds the lane.
- **The lane grows from under the button's row.** Its top edge is the ruler's bottom edge, the bottom of the button's
  row, on every frame; only its bottom edge moves, and the tracks below slide with it. The motion is the lane blocks'
  own (160 ms `easeOutCubic`, retargeted from where it stands), its content is cut at the moving edge, never squashed,
  and Reduce Motion, Animations Off or an off-screen timeline land it at once. Folding is the same motion back into the
  row.
- **Kept between sessions** as the user setting `timelineTempoLaneOpen` (default folded: one press away).
- **Hidden while a clip editor covers the lanes** (piano roll, drum machine, audio clip editor), like the Sections
  strip: the editor maps the ruler through its own zoom.

## Height

- **Drag the bottom edge** to make the lane taller or shorter (40 to 240 px, 56 by default); the drag follows the
  pointer. **Double-click the edge** for the default.
- **Keys:** with the keyboard in the lane (Tab to its curve), the track height keys (Option+= taller, Option+- shorter,
  Option+0 default, rebindable) step it by ×1.25. A key step or a reset eases to the new height on the fold's own motion.
- **A view setting**, kept between sessions as `timelineTempoLaneHeight`, with no undo step. A short timeline lays the
  lane out lower, so its edge and one track row stay in reach, and keeps the chosen height for when there is room.
- A folded lane opens to the chosen height.

## Editing points

The curve is the timeline's own `AutomationLaneEditor` over a private one-lane scratch document, as the piano roll's
controller lanes are ([`controller-lanes.md`](controller-lanes.md)), so every key and mouse gesture of
[point editing](../control/point-editing.md) works: double-click adds a point, drag or Alt+arrows move it, Delete
removes it, the segment menu (right-click a line, or the menu key) sets its curve.

- **A point is a tempo at its place, and follows Snap.** The curve reads the panel's own view (its bar lines sit on the
  ruler's to the pixel, and a new Snap value, the Snap button and its key (J) count from the next gesture on), so points add, drag
  and step by Alt+arrows on the grid like every other automation lane's, and freely with Snap off. The song keeps a
  point's place to a tick ([`transport.md`](transport.md#tempo-and-time-signature-changes)); only time signature changes
  stay on bar lines.
- **The first point is bar 1's tempo and never moves in time** (`AutomationLaneEditor::setFirstPointFixed`): dragged or
  stepped, alone or in a group, it changes only its value. An edit that does take it off beat 0 (a stretch) puts it back.
  Deleting it hands bar 1 to the next point's tempo.
- **A full song says so.** An edit that needs more than the 64 changes a song can hold is refused with a toast ("The song
  has no room for more changes") and the lane shows the song's points again; a Pencil, line or shape stroke writes one
  tempo per point, so it gets there soonest.
- **A sloped segment is a ramp, a step is a jump.** The curve of the segment into a point says how the tempo arrives:
  Linear ramps into it, Hold jumps there. A bent (Bezier) segment plays as a straight ramp and a Jump segment as a
  jump; the lane then reloads what the song plays.
- **One gesture is one undo step**, recorded at once (`MainComponent::recordTransportStep`, not the transport's
  debounced poll), so Cmd+Z undoes exactly that edit and the next one is its own step. Undo, the ruler's popover and a
  project load reach the lane through the panel's tempo-revision poll. The panel polls only while the timeline shows,
  so its first poll can come after a load: that poll draws the lane and the flags' dashed ramp stems too, at once and without
  motion.
- **Meter changes are kept.** Removing a tempo point at a bar that also changes the time signature clears only its
  tempo. A point whose bar a time signature has made too short is drawn where it plays, just before the bar's end, and
  keeps its own place in the song until that point itself is moved.
- **The range** is 40 to 200 bpm, widened in steps of 20 only for a tempo outside it (with 20 bpm of room;
  `tempoLaneRange`), shown at the top and bottom of the lane's header. A fixed scale is what lets every edit, undo and
  redo glide the points (the editor's own restore glide, its restore source being the app's undo) instead of
  rescaling the curve under them.
- **Reloads keep what the eye already has.** After the curve's own edit the editor takes the reloaded points as its
  drawn state, so the undo after it glides from them; a point dropped between two ticks stays where it was dropped and
  keeps its selection; the last point keeps the curve it is drawn with (no segment
  follows it), so an undo that takes away a ramp added from the ruler is a removal the editor glides, not a re-shape
  that lands at once. The ruler's flag for a ramp has a dashed stem ([`ruler.md`](ruler.md#the-flag-row)).

## Code

`Source/UI/Timeline/TempoLane/`: `TempoLane` (the component, its button and the fold motion), `TempoLanePoints`
(points from the song and back, the range). The panel lays it out between the ruler and the clip rows
(`TimelinePanelLayout.cpp`), wires it in its constructor (`TimelinePanelComponent.cpp`) and tells it each time
the view moves; the app records its edits in `MainComponentSetupTimeline.cpp`. Tests: `Tests/UI/Timeline/TempoLane/`
(points, Snap, one undo step per edit, the button and the lane staying joined on every frame of the fold, in all four
themes).
