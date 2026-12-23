# Layout Editor shortcuts

The Layout Editor category of Settings > Shortcuts; the rest of the shortcut system is in [shortcuts.md](shortcuts.md).

## Layout Editor

The card layout editor's list ([module-card-layout.md](../layout/module-card-layout.md#editing-a-layout))
resolves the first four itself (`CardLayoutEditorComponent`'s row keys) while one of its rows has focus,
and the on-card editor resolves the arrow-key actions (`CardLayoutOnCardEditor`) while a control's outline
has focus (the lane keys by `CardLayoutOnCardEditor::handleLaneKey`); the editor is the only thing focused while it is open, so they share keys freely with every
other category. Up/Down between rows are fixed list keys, and Escape is left to the panel's CallOutBox,
which closes it; in the on-card editor Escape ends a drag, else cancels the session (not an action).

| Shortcut (macOS) | Windows / Linux | Action |
|------------------|-----------------|--------|
| Space | Space | Show or Hide the Control on the Card (`layoutEditorToggleShown`) |
| Cmd+Up | Ctrl+Up | Move the Control Up (`layoutEditorMoveUp`), into the group above at a group's top |
| Cmd+Down | Ctrl+Down | Move the Control Down (`layoutEditorMoveDown`), into the group below at a group's end |
| Return | Return | Rename the Control (`layoutEditorRename`), or the focused group's title |
| Left / Right / Up / Down | Left / Right / Up / Down | Nudge the Control 1 pixel on the card (`layoutEditorNudgeLeft`, `layoutEditorNudgeRight`, `layoutEditorNudgeUp`, `layoutEditorNudgeDown`) |
| Shift+Left / Right / Up / Down | Shift+Left / Right / Up / Down | Nudge the Control 8 pixels (`layoutEditorNudgeLeftBig`, `layoutEditorNudgeRightBig`, `layoutEditorNudgeUpBig`, `layoutEditorNudgeDownBig`) |
| Backspace (also Delete) | Backspace (also Delete) | Remove the Control from the Card (`layoutEditorRemoveControl`), on the on-card editor's focused control: the same as Hide from card, one undo step |
| Alt+Left / Right | Alt+Left / Right | On a lane card: move the Control to the previous or next slot of its lane, across to the neighbouring lane's end or start at an edge (`layoutEditorLanePrevSlot`, `layoutEditorLaneNextSlot`); one undo step each |
| Alt+Up / Down | Alt+Up / Down | On a lane card: move the Control to the previous or next slot in the order the cells show (`layoutEditorLaneSlotUp`, `layoutEditorLaneSlotDown`) |
| Shift+Alt+Left / Right / Up / Down | Shift+Alt+Left / Right / Up / Down | On a lane card: place the Control freely anywhere on the card, 1 pixel a key and 4 once a held key repeats; written once the keys settle (`layoutEditorLaneNudgeLeft`, `layoutEditorLaneNudgeRight`, `layoutEditorLaneNudgeUp`, `layoutEditorLaneNudgeDown`) |
| Shift+Alt+0 | Shift+Alt+0 | On a lane card: put the Control back at its slot, clearing its free placement (`layoutEditorLaneNudgeReset`) |
