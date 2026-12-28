# Shapes you draw or type, and their formulas

A shape can be drawn with a pen or typed as a line of maths, `sin(3*pi*x)*x`, and each is always shown as the other. It
can be the shape a timeline lane stamps, a curve of the LFO's Custom wave, or the Wavetable's table. One evaluator, one
way back from a drawing to maths, and one box, "Draw or type", serve them all.

## The language

`synth::shapes::ShapeFormula` (`Source/Modules/Shapes/ShapeFormula.h`) is a small parser of its own: numbers, `+ - * / ^`,
brackets, `sin cos tan abs sqrt exp log min max floor sign`, `pi`, `x`, and `w` for a wavetable. There is nothing else to
name, so a formula cannot call, read or run anything. The text is at most 50,000 characters (`kMaxLength`), room
for a formula a program wrote, and 24 levels deep (`kMaxDepth`). A flat sum is one level however many terms it has.

- `x` runs from -1 to 1 across the shape. `w` runs from 0 to 1 across the table's frames.
- `parse()` returns the formula or a `problem` in plain words ("A bracket is still open"), never both.
- Line breaks and tabs count as spaces. A message about a long word quotes only its start.
- `evaluate()` gives 0 where the maths has no finite answer and clamps the rest to -1..1.
- It never runs on the audio thread: a formula is drawn into points or a table before the audio thread sees it.

`waveFromFormula()` turns a formula into an `LfoCustomWave` of straight segments, with as few points as keep to the curve.
`withFewPoints()` then makes it the points a person would have drawn it with, corners and smooth ones, for the picture.

### Long formulas

`ShapeFormulaGrid` works a formula out at many points at once, to exactly the values `evaluate()` gives. It splits the
formula into the parts that use only `x`, only `w`, or both, so a part without `w` is worked out once and not once per
frame. `work()` says beforehand how much there is to do, in sines.

- **On the message thread**: reading a formula, its picture and an LFO or lane curve. At 36,000 characters each takes a few
  milliseconds, a curve up to 30.
- **On a worker**: a Wavetable's table, when `work()` says it takes longer than about 10 ms: see
  [wavetable](../modules/wavetable.md#a-formula-as-the-table).

## From a drawing to a formula

`formulaFromWave()` (`Source/Modules/Shapes/FormulaFromWave.h`) writes any curve as a formula of `x`. **Every curve has an
answer**: it takes the shortest of three ways of writing it, and the last of them holds for any curve.

| Way | Written as | Taken when |
|---|---|---|
| Corners | `c*abs(x-p)` for each corner, `c*sign(x-p)` for each jump | the stretches are straight |
| Waves | a few sines, cosines, corners and jumps added up | it stays within 2 % of the full height (`kMostMiss`) |
| Stretches | each stretch as its own rise, `c*min(max((x-p)/d,0),1)`, bent where the curve is | always possible |

The result carries how far off it is at most, and the box says it: "Matches your drawing" or "Within 2 % of your drawing".

`DrawnFormula` keeps a drawing and its text in step. **The side edited last leads**: a typed formula plays as typed (a
Wavetable's exactly as before, from the text), a drawing plays as drawn and only its text is worked out. A typed
formula is pictured with the few points one would draw it with, smooth where the formula is and corners only where it has
them; in the LFO's shape window those points are also what plays, within 1 % of the height.

**Corners and smooth points.** A curve point is a corner or smooth (`LfoCustomWave::Point::smooth`). Through a smooth
point the curve keeps one slope on both sides and never passes the levels it joins (`SmoothCurve.h`). The free pen decides
by itself: what was drawn sharp becomes a corner, the rest smooth. The first and last points are always corners.

## The box

`FormulaPanel` (`Source/UI/ModuleViews/ShapeEditor/Formula/`) opens through `FormulaPopover` and grows out of the button
that opened it. The small box has the tools, the picture, the formula, one line that says how near it is or what is wrong,
and **Examples**, **Save...** and **Use**. The arrows at the top right grow it into the big editor and back.

- **Tools.** Select, Free, Line, Sine, Triangle, Saw, Square and Steps, on the shape window's keys 1 to 8
  ([shortcuts](../control/shortcuts-shape-editor.md)). The picture is a `CurveEditorComponent`, so every key and drag of
  [point editing](../control/point-editing.md) works. Return on the picture with a pen draws that shape between the
  selected points.
- **Points.** Square ones are corners, round ones smooth. `C` switches the selected points; a right-click (or the menu
  key) offers the same, **Type its position...** and Delete.
- **Grid.** The magnet, or the Snap key, turns the grid on and off; Shift skips it for one drag. The big editor also
  chooses its cells, 4 x 4 to 64 x 32.
- **A crowded curve** (points nearer than their own size) is drawn as its line; a dot or bend handle shows under the
  pointer or when chosen.
- **A mistake changes nothing.** The picture keeps the last formula that read, the line below says what is wrong in the
  error colour, and Save and Use are off. Return on a mistake does nothing.
- **Undo.** The box has an undo of its own (`SketchHistory`): Cmd+Z and Cmd+Shift+Z step through strokes and runs of
  typing while it is open. With nothing to undo in the box the keys reach the app. What Use writes is one step of the app's.
- **Long text.** The field grows a line at a time to six lines, over 160 ms (at once under Reduce Motion), and then
  scrolls. A pasted line break becomes a space. `FormulaField` puts line breaks of its own after an operator about every
  500 characters, because the text editor lays a whole paragraph out again on each key; `getFormula()` takes them out.
- **Keys.** The formula has the keys when the box opens and is chosen whole, so typing replaces it. Shift+Tab reaches the picture and the tools. The digits and `C`
  act only while the keys are outside the formula. Return uses the shape, Escape closes the box and gives the keys back.
- **Save** adds the shape to the saved shapes, through the same naming question as the shape window (`ShapeSaveFlow`). For
  a wavetable it saves the frame in the picture.
- **Motion.** The picture eases to a new curve over 160 ms, the box grows into the big editor over 220 ms with every part
  gliding to its new place, always on the same side of its button, and all of it lands at once under Reduce Motion or Animations: Off.
- It starts from what plays (the table, the LFO's shape), else from what was last used from the same place.

### The big editor for a wavetable

The big editor of a Wavetable edits a whole table, up to 64 frames (`TableSketch`):

- **Frames** in a row, the one being drawn outlined. Left and Right choose, a drag or Option+Left/Right moves one, `+` or
  Cmd+D copies it, Delete removes it. A sound file dropped on the row adds its waves after the frame on show; **Load a
  sound...** replaces the table.
- **Between frames**: Fade mixes one frame into the next. Harmonics moves each harmonic's level and phase from one to the
  next, so a peak travels where a fade would only cross over.
- **Change**: This frame, or All frames. With All frames a stroke reaches every frame where it changed the one on show.
- **Harmonics**: the first 32, their level or their phase. The wave follows a drag; the drag is one undo step.
- **Tidy up**: Full height, Centre, Join the ends, Reverse, Turn upside down.
- **Formulas.** One with `w` makes the whole table. One without makes the frame on show, and the line below says which.
  Changing one frame of a table made by a formula with `w` turns that table into frames.

It stays open while another app is in front, so a file can be dragged in from there.

## Where it opens

Everywhere it is the same pencil and the same words, **Draw your own...**

| From | Use does |
|---|---|
| The pencil on the Wavetable card's wave, a double-click on the wave, or the Table menu's last row | the shape or the frames become the table, one undo step ([wavetable](../modules/wavetable.md#a-table-you-draw-or-type)) |
| An LFO's row in the timeline: the last row of its wave menu | the LFO plays the shape as its Custom shape, one undo step ([modulators](../timeline/modulators.md)) |
| The Draw pen's shape list, last row | the shape becomes the pen's, like any periodic shape ([automation](../timeline/automation.md#draw-shapes-and-the-lane-range)); a lane range is filled at once |

**The LFO shape window** needs no box: it is a big editor already. Its bottom bar has the formula itself
(`ShapeFormulaRow`), which follows the drawing and reshapes the curve as it is typed. One run of typing is one undo step.
The field always has room for three lines and scrolls past that, so a stroke never moves the curve under the pointer.

The Filter's shape window has no formula: its curve is a frequency response, where a formula of `x` in -1..1 has no clear
meaning.

Tests: `Tests/SoundBrowser/ShapeFormulaTests.cpp`, `ShapeFormulaGridTests.cpp`, `FormulaFromWaveTests.cpp` and
`DrawnFormulaTests.cpp`; `Tests/UI/ModuleViews/ShapeEditor/Formula/` (the box, its field, the big editor, the frames);
`Tests/UI/ModuleViews/CurveEditor/CurveEditorCornersTests.cpp`; `Tests/UI/ModuleViews/ShapeEditor/LfoShapesWindowTests.cpp`;
`Tests/UI/Timeline/AutomationLanes/AutomationLanesFormulaTests.cpp` and `AutomationLanesLfoShapeTests.cpp`;
`Tests/UI/Graph/ModuleComponent/ModuleComponentWavetableFormulaTests.cpp`;
`Tests/Modules/WavetableOscillatorModule/WavetableOscillatorModuleDrawnTests.cpp`.
