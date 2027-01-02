# Where a key acts

Which focus a rebindable shortcut works from; the full key list is [shortcuts.md](shortcuts.md).

**A key that clashes with nothing in the focused area works from anywhere.** Every rebindable action has a scope
(`Source/ShortcutManager/ShortcutScope.cpp`):

- **Command**: every command action. `MainComponent::keyPressed` dispatches it from any focus; its own active state
  decides. The snap grid values and the track steps are active with the timeline closed.
- **Global**: a surface action that names the area it runs on. The timeline's J, P, F, Ctrl+F, Cmd+Left/Right, the
  tool digits 1-8, the Shift+digit shapes, the Option+1/2 locator jumps and Shift+Cmd+J; the piano roll's scale
  filter (Option+S) and velocity strip (Ctrl+V on the Mac); the mixer's Inserts and EQ section toggles; the AI panel's New
  Chat, History and Export; the Sounds view's preview key (Shift+Space). Each works with its area closed too.
- **Visible editor**: an edit of the clip that is open in a clip editor. It runs from anywhere while that editor is on
  screen, and never otherwise. The piano roll's Q, Alt+Q, Shift+Q, Option+Shift+Q and Shift+F, and its unbound verbs
  (Legato, Fixed Length, Delete Overlapping and Duplicate Notes, Velocity Louder and Softer); the audio clip editor's
  Reverse, Normalize, Keep Only the Selected Part, and its fade, gain and pitch keys.
- **Panel**: a surface action that acts only where its own area holds the keyboard, with the reason written beside
  it. It acts on the focused item of that area (a track row's M/S/R, a mixer column's E, a drum cell, an EQ band);
  it is an edit of that area's selection (nudge, transpose, the clip and track copy keys: like Copy and
  Delete, an edit follows the area that holds the keyboard); it is an arrow, Return or Space, which every area keeps
  for its own walk; it belongs to a tool window (the shape window's tool digits, the sampler map's P, Show All in a point editor's window); it opens a
  menu (Shift+8, the pen's shape menu: a menu opened by keyboard opens beside the focused control, except the
  visible-editor menus below); or its chord is
  also a command's or another global key's on one platform (the piano roll's Scale panel shares Ctrl+S with the
  mixer's Sends toggle on the Mac, where a focused piano roll takes it first, and Ctrl+S is Save off it; the drum machine's
  Shift+Space is the Sounds preview).

**"No clash" is JUCE's own bubbling.** The focused component and its parents get a key first, so a text field types
its digits, a knob opens its type-in on a digit, a track row keeps M, a tool window keeps its own tool digits and
Snap key. A key that reaches `MainComponent::keyPressed` unconsumed is one the focused area did not want: a command
runs first, then `MainComponent::forwardGlobalSurfaceKey` runs the first global action bound to it whose area owns it, by
calling that area's own `keyPressed` (so the key does exactly what it does there, with the same toast and the same lit tool
button). A global action whose area already had the key (focus inside it) is not run twice.

**No global key refuses with its area closed.** The key acts on the hidden area, and a toast over the canvas says what it
did ("Tool: Range", "Cursor: locator 1", "Inserts hidden", "Velocity lane on", "Previewing Kick", "No sound selected") with a button that shows the area ("Show timeline", "Show mixer", "Show
Sounds"). An action that already said what it did (Snap on, Follow playhead on, "Section made") is not toasted twice, and
the Cmd+Left/Right glides, held keys, need no toast: the transport readout shows the move. A
locator jump with no loop locators set toasts "No loop locators set". The AI panel's keys are the one exception in
kind: what they do lives inside the panel (a history menu, a new chat nobody sees), so they open the panel first and then
run. A key the area cannot act on (the piano roll's scale filter with no clip open) is let go to whatever else binds it.
Two things differ with the timeline closed: Make Section opens no name editor (nobody could type into it), and the Select
key pressed again keeps Select instead of stepping the Sizing mode. The glides are held keys driven by animation frames
that a closed timeline never gets, so a press is a tap: one grid step (one beat with snap off), and the OS key repeat
steps again. Tool windows relay a global key too (`isWindowForwardableShortcut` in `AppShortcutRelay.cpp`), and a
detached panel's window hands it to `MainComponent::keyPressed`.

**A visible-editor key acts on the editor the user is looking at.** After the commands and the global keys,
`runKeyOnOpenClipEditor` (`TimelinePanelVisibleEditorKeys.cpp`) moves the keyboard into the open editor and gives it the
key, so the key does there exactly what it does with the editor focused, and the next key lands there too. Four rules:

- **On screen means `isTimelineShowing()` with that editor open**: in the dock, in the main area or in a window of its
  own. With the editor closed, the dock collapsed or another dock tab in front the key is let go: no toast, no change.
  This is the deliberate exception to "no global key refuses with its area closed", since it would edit notes or audio
  out of view.
- **A key goes only to the editor its action names.** The clip lanes answer the audio ids too, for their own selected
  clips, but only while they hold the keyboard. The drum machine has none of these keys, so with it open they are let go.
- **A menu opens at its chip in the editor**, not beside the control that had the keyboard, and a menu opened by a key
  has its first row lit (`showMenuFromKey`); one opened by a click does not.
- **A key with nothing to act on says why in the editor**: "No key set", "The grid is off", "No notes in this clip yet",
  "Select a part of the audio first".

The focused area still comes first, so arrows, Delete, Return, Space, Cmd+C and Cmd+D and a drum cell's keys stay with it,
and a mixer fader keeps the arrow chords it uses. A tool window asks `ShortcutManager::visibleEditorTakesKey` before it
relays one of these keys: with the editor hidden the key stays unhandled in that window.

**Guards.** `ShortcutScopeTests` fails on an action with no scope (a new action must be tagged), on a global
or visible-editor action that shares its chord with a command or another global action on either platform's defaults, and on two commands
that share a chord. `GlobalKeySweepTests` presses every global action's current binding from every focus region of a
real window (each main view, a piano roll open, the AI panel and Sounds view open) and needs it to run; it presses
the tool and Snap keys on every focusable control and fails a control that takes them and does nothing with them
(a text field must type the digit and leave the tool alone); it checks a rebind, the tool toast on a closed timeline, a closed-timeline glide and the
tool-window relay; `EveryGlobalKeyActsWithItsAreaClosed` presses every global action with its own area closed and needs it to
run and to toast (the glides and the AI panel's keys excepted), never a toast that says anything is closed. A global action with no probe in the sweep fails it.
`VisibleEditorKeySweepTests` does the same for the visible-editor keys: each runs from every region, the track headers
and the timeline panel with its editor on screen and moves the keyboard there, and changes nothing in all three hidden
ways; it also covers the lit first row, a text field, the tool-window relay, a detached timeline and the drum machine.
