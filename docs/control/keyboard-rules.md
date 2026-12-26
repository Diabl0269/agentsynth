# Keyboard rules

One rule set for arrows, Option+arrows, Tab, delete keys and warning dialogs (FRO1903). Option is Alt off the Mac.
The mechanics live elsewhere and are not repeated here: [key standards](../development/accessibility.md#key-standards-on-every-control),
[which key walks what](../development/accessibility.md#key-rings), [focus regions](focus-regions.md),
[point editing](point-editing.md), [shortcuts](shortcuts.md).

A rule marked **(proposed)** is not what the whole app does today; the [audit](#audit) says where it differs.

## Arrows

- A bar of controls takes Left/Right; a list or panel of controls takes Up/Down.
- A control that edits a value keeps the arrows for its value.
- A switch that changes the view does not: the arrows pass it and Return switches.
- Where an arrow goes in, the opposite arrow goes back.

## Option+arrows

What they do depends on what has the keys:

- **A control in a bar or list:** step to the neighbouring control, so a control that owns the arrows is never a trap.
  It works from every stop, so nobody has to know which one owns the arrows. Up/Left is the previous control,
  Down/Right the next; it stops at the ends, and a text field keeps Option+Left/Right (its word steps). One rule,
  `optionStepDirection` (`UI/Layout/FocusStepWithin.h`): a control that reads arrow key codes itself returns false
  for Option.
- **An item in a collection** (card, clip, point, mixer strip or row, lane): move the item.

## Tab

- Tab and Shift+Tab move between focus areas ([focus regions](focus-regions.md)).
- An area may use Tab for its own contents first (a track's clips, a card's controls), then leaves. In a dialog Tab walks every control and wraps.
- A top bar or editor header is one Tab stop with the arrows moving inside it **(proposed)**.
- Escape goes back out one level.

## Delete keys

- Backspace or Delete, with no modifier, deletes the selected thing, and undo brings it back.
- Deleting a whole track uses the same keys and asks first, not a different chord. The existing "don't ask"
  preference still turns the question off.
- A modifier may change how something is deleted (Shift+Delete on a range also closes the gap), never be needed to
  delete. A text field keeps its own editing keys.

Other DAWs (from memory, not re-checked): Ableton Live deletes a selected track with plain Delete/Backspace, no
question, undoable. Cubase deletes selected events with Delete/Backspace but removes tracks through a separate
command; unsure of its current default key and when it asks.

## Warning dialogs and menus

- Return presses the default button, Escape cancels, Tab and Shift+Tab walk the tick box and buttons.
- Left/Right move between the buttons, and Return presses the one with the ring (`UI/Chrome/AlertKeys.h`, every alert
  and name prompt). A system message box (the operating system's own window) keeps the system's keys.
- Pop-up menus: Up/Down move, Return picks, Escape closes.

## Audit

Read from the code, not re-tested in the running app. Paths are under `Source/`.

| Surface | Today | Against the rule |
| --- | --- | --- |
| Swing and Humanise fields (drum header) | All four arrows change the value; Option+Left/Right step to the neighbour (`UI/Graph/CardWidgets/CardStepper.cpp`, `UI/Layout/EditorTabWalk.cpp`) | Follows |
| Drum machine / Piano roll switch (both headers) | Left/Right walk the header, Return switches, Space stays play/stop (`UI/Graph/CardWidgets/CardSegmentedSwitch.cpp`) | Follows |
| Drum grid | Arrows move the cell; Shift+arrows extend the selection; Cmd+Left/Right carry the hit, Cmd+Up/Down its loudness; Option+Left/Right set the row's length (`UI/DrumMachine/DrumMachineKeys.cpp`, `UI/DrumMachine/DrumMachineRowLength.cpp`) | Differs: Cmd moves the item because Option is taken. Kept as it is for now |
| Piano roll notes | Arrows move notes; Option+Left/Right pick the next note (`UI/PianoRoll/PianoRollComponent/PianoRollZoom.cpp`) | Differs: the pair is swapped. Kept as it is for now |
| Settings tabs, dialogs, popovers, side panes, AI and MIDI Remote panels | A control that keeps its arrows keeps them; Option+arrows step from every stop (`UI/Layout/ArrowKeyNavigation.cpp`, `UI/Layout/FocusStepWithin.h`, `UI/Layout/PopupMotion.cpp`, `UI/Layout/PopupHost.cpp`) | Follows |
| Module card controls | Tab and Option+arrows walk them; with the card itself selected Option+arrows move it (`UI/Graph/ModuleComponent/ModuleComponentKeyboard.cpp`, `UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.cpp`) | Follows |
| Clip editor headers (Tab) | Tab walks each control, then leaves (`UI/Layout/EditorTabWalk.cpp`) | Differs: not one Tab stop. Kept as it is for now |
| Track delete (timeline row) | Backspace or Delete asks first (`UI/Timeline/DeleteTrackKey.h`, `UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.cpp`, `MainComponent/MainComponentTrackDelete.cpp`); the row menu's Delete asks only when a macro is involved | Follows |
| Track delete (mixer strip) | Same binding and question; a focused row, the top bar ring and the side pane list never delete the track (`UI/Mixer/MixerPanelComponent/MixerPanelKeyboard.cpp`) | Follows |
| Macro delete (canvas) | Backspace or Delete; asks only when a track plays the macro (`UI/Graph/GraphEditor/GraphEditorCommands.cpp`, `MainComponent/MainComponentMacroDelete.cpp`) | Follows |
| Confirm dialogs and name prompts | Left/Right move the ring, Return presses the ringed button (the default from a text field), Escape cancels (`UI/Chrome/AlertKeys.cpp`) | Follows |
| Mixer arrows | Left/Right pick a strip, Down enters its rows, Option+arrows move strips and rows, Delete removes a row, Down leaves the top bar for a strip and Up goes back (`UI/Mixer/MixerPanelComponent/MixerPanelKeyboard.cpp`, `MixerPanelRowKeyboard.cpp` beside it) | Follows |
| Mixer and Timeline top bars | One Tab stop, arrows move inside (`UI/Layout/KeyRing.cpp`, `UI/Mixer/MixerPanelComponent/MixerPanelKeyboard.cpp`) | Follows |
| Timeline rows and clips | Up/Down walk rows, Right enters clips, Option+Left/Right move a clip, Delete removes clips (`UI/Timeline/TimelineClipLaneArea/TimelineClipLaneKeyboard.cpp`, `TimelineClipLaneSelection.cpp` beside it) | Follows: Right enters the clips and Left on the first clip goes back to the track |
