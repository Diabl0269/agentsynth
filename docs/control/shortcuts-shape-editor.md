# Shape editor shortcuts

The shape window's tools (Filter and LFO), and those of the ["Draw or type" box](../layout/shape-formula.md#the-box), read
from anywhere in them except a text field. They are their own category, so the timeline's bare digits are separate bindings and a key pressed here never changes the timeline tool.

| Shortcut | Action |
|----------|--------|
| 1 | Select: the plain cursor, draw mode off (`shapeEditorToolSelect`) |
| 2 / 3 | Free / Line pen (`shapeEditorToolFree`, `shapeEditorToolLine`) |
| 4 / 5 / 6 / 7 | Sine / Triangle / Saw / Square pen (`shapeEditorToolSine` ... `shapeEditorToolSquare`) |
| 8 | Steps pen: one level per grid cell (`shapeEditorToolSteps`) |

With the focus on the curve, Cmd+= / Cmd+- zoom it and Cmd+Shift+0 shows all of it (`pointEditorZoomFit`; [zoom](point-editing.md#zoom)).

The Draw button's tooltip (while no pen is on) and the tool list's rows name the bound keys. The pens need no Shift here, unlike the
timeline's Shift+1..6, because nothing else in the window reads a digit.

The general rules (rebinding, categories) are in [shortcuts.md](shortcuts.md).
