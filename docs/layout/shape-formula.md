# Shape formulas and the formula box

A line of maths, `sin(3*pi*x)*x`, can be the shape a timeline lane stamps, a curve of the LFO's Custom wave, or the
Wavetable's table. One evaluator and one box serve all three.

## The language

`synth::shapes::ShapeFormula` (`Source/Modules/Shapes/ShapeFormula.h`) is a small parser of its own: numbers, `+ - * / ^`,
brackets, `sin cos tan abs sqrt exp log min max floor sign`, `pi`, `x`, and `w` for a wavetable. There is nothing else to
name, so a formula cannot call, read or run anything. The text is at most 50,000 characters (`kMaxLength`), room
for a formula a program wrote, and 24 levels deep (`kMaxDepth`). A flat sum is one level however many terms it has.

- `x` runs from -1 to 1 across the shape. `w` runs from 0 to 1 across the table's frames.
- `parse()` returns the formula or a `problem` in plain words ("A bracket is still open"), never both.
- Line breaks and tabs count as spaces. A message about a long word quotes only its start.
- `evaluate()` gives 0 where the maths has no finite answer and clamps the rest to -1..1.
- It runs on the message thread only: a formula is drawn into points or a table before the audio thread sees it.

`waveFromFormula()` turns a formula into an `LfoCustomWave` of straight segments, with as few points as keep to the curve.

### Long formulas

`ShapeFormulaGrid` works a formula out at many points at once, to exactly the values `evaluate()` gives. It splits the
formula into the parts that use only `x`, only `w`, or both, so a part without `w` is worked out once and not once per
frame. `work()` says beforehand how much there is to do, in sines.

- **On the message thread**: reading a formula, its picture and an LFO or lane curve. At 36,000 characters each takes a few
  milliseconds, a curve up to 30.
- **On a worker**: a Wavetable's table, when `work()` says it takes longer than about 10 ms: see
  [wavetable](../modules/wavetable.md#a-formula-as-the-table).

## The box

`FormulaPanel` (`Source/UI/ModuleViews/ShapeEditor/Formula/`) opens through `FormulaPopover`: a picture, the text field,
one line that says what `x` is or what is wrong, and **Examples**, **Save...** and **Use**.

- **A mistake changes nothing.** The picture keeps the last formula that read, the line below says what is wrong in the
  error colour, and Save and Use are off. Return on a mistake does nothing.
- **Long text.** The field grows a line at a time to six lines, over 160 ms (at once under Reduce Motion), and then
  scrolls. A pasted line break becomes a space. `FormulaField` puts line breaks of its own after an operator about every
  500 characters, because the text editor lays a whole paragraph out again on each key; `getFormula()` takes them out.
- **Keys.** The field has the keys when the box opens. Return uses the formula, Escape closes the box and gives the keys
  back to the button that opened it, Tab goes field, Examples, Save, Use.
- **Save** adds the shape to the saved shapes, through the same naming question as the shape window (`ShapeSaveFlow`). A
  wavetable formula with `w` saves the frame in the picture.
- **Motion.** The picture eases from the curve it shows to the new one over 160 ms, and lands at once under Reduce Motion
  or Animations: Off.
- It starts from the formula last used from the same place, or for a Wavetable from the one that is playing.

## Where it opens

| From | Use does |
|---|---|
| The Draw pen's shape list, last row (`Formula...`) | the formula becomes the pen's shape, like any periodic shape ([automation](../timeline/automation.md#draw-shapes-and-the-lane-range)); a lane range is filled at once |
| The LFO shape window's Draw list, last row | the curve of the selected shape is replaced, one undo step ([lfo](../modules/lfo.md)) |
| The Wavetable card's Table menu, last row | the formula becomes the table, one undo step ([wavetable](../modules/wavetable.md#a-formula-as-the-table)) |

The Filter's shape window has no Formula row: its curve is a frequency response, where a formula of `x` in -1..1 has no
clear meaning. The row has no shortcut of its own (Shift+8 opens the list) and the Draw key's stepping skips it.

Tests: `Tests/SoundBrowser/ShapeFormulaTests.cpp`, `ShapeFormulaGridTests.cpp`,
`Tests/UI/ModuleViews/ShapeEditor/Formula/FormulaFieldTests.cpp`, `Tests/UI/ModuleViews/ShapeEditor/Formula/FormulaPanelTests.cpp`,
`Tests/UI/Timeline/AutomationLanes/AutomationLanesFormulaTests.cpp`,
`Tests/UI/Graph/ModuleComponent/ModuleComponentWavetableFormulaTests.cpp`.
