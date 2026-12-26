# A Macros controller's settings

A Macros controller's name, polarity, look and curve also open in one step, without Edit Layout: **Edit controller...**,
the first item of its right-click menu (its control or its Uni / Bi chip), or the card editor key (E, `cardOpenEditor`)
with the control focused, on a Macros card and on a folded macro's face. The panel is the same `CardLayoutControlPanel`,
built as `Use::Controller`: Name first (selected), Polarity, Show as, a pad's Y macro or a button's Mode, then the curve
box. Size, Direction, Fader size, Range, Label and Hide stay in Edit Layout. An XY pad draws two controllers, so its
panel starts with an **Axis** switch, X | Y: Name, Polarity and the curve belong to the chosen one (a right-click on the
Y chip opens on Y).

- **Where a write goes.** `MacroControllerPanel.cpp` holds one `ControllerSession` per open panel. It keeps keys (macro
  id, node, item key), never a card or widget, because each write can rebuild them; the layout source, the body and the
  control are looked up for every write. Name and polarity go through `setMacroKnob` and the curve through
  `ModCurveEditTarget::forMacroKnob`, so they change on every card that shows the controller. Show as, Y macro and Mode
  are the layout's: on a folded macro they change that face only.
- **One undo step per change**, taken back while the panel stays open (`AppUndoAware`). A name still being typed is
  written before any other field's change, and when the panel closes by a press elsewhere.
- **A changed look keeps its row apart.** The write packs the row again with `repackedAfterResize` (`OnCardCells.h`),
  the function Edit Layout uses, inside the same step.
- **Motion.** The panel grows out of the control and shrinks back into it (40% to full size, 160 ms in, 110 ms out;
  a plain 80 ms fade under Reduce Motion). Esc gives the keys back to the control now on the card, which a changed look
  has rebuilt. The panel closes itself when its control is gone.

`ControllerPanel/MacroPanelWiring` holds what this panel and Edit Layout's share: the wiring of the Macros fields, the
name and polarity read off the module, and the call-out's side.

## Accessibility

- The panel is titled "<name> settings". Tab order: Axis (a pad), "Name", "Polarity", "Show as", "Y macro" or "Mode", then the
  curve box; it opens with Name focused and selected; Esc closes it and focuses the control.
- E on the focused control opens it, and Shift+F10 opens the menu whose first item does.

## Tests

- `Tests/UI/Graph/CardLayoutEditor/OnCard/MacroControllerPanelTests.cpp`: the menu, the chip and the key, on a card and a folded
  macro's face; the rows shown and left out; one undo step per change; the X | Y switch; a typed name written on close;
  no overlap after a changed look; Esc focusing the rebuilt control.
- `Tests/UI/Theme/ThemeSweep/ThemeSweepPopoverTests.cpp`: the panel's own opaque background and its captions in every theme.

Related: [the Edit Layout control panel](module-card-layout.md), [the polarity mark](polarity-mark.md).
