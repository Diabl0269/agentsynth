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
- **Panel**: a surface action that acts only where its own area holds the keyboard, with the reason written beside
  it. It acts on the focused item of that area (a track row's M/S/R, a mixer column's E, a drum cell, an EQ band);
  it is an edit of that area's selection (quantise, nudge, transpose, the clip and track copy keys: like Copy and
  Delete, an edit follows the area that holds the keyboard); it is an arrow, Return or Space, which every area keeps
  for its own walk; it belongs to a tool window (the shape window's tool digits, the sampler map's P); it opens a
  menu (Shift+8, the pen's shape menu: a menu opened by keyboard opens beside the focused control); or its chord is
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

**Guards.** `ShortcutScopeTests` fails on an action with no scope (a new action must be tagged), on a global action
that shares its chord with a command or another global action on either platform's defaults, and on two commands
that share a chord. `GlobalKeySweepTests` presses every global action's current binding from every focus region of a
real window (each main view, a piano roll open, the AI panel and Sounds view open) and needs it to run; it presses
the tool and Snap keys on every focusable control and fails a control that takes them and does nothing with them
(a text field must type the digit and leave the tool alone); it checks a rebind, the tool toast on a closed timeline, a closed-timeline glide and the
tool-window relay; `EveryGlobalKeyActsWithItsAreaClosed` presses every global action with its own area closed and needs it to
run and to toast (the glides and the AI panel's keys excepted), never a toast that says anything is closed. A global action with no probe in the sweep fails it.
