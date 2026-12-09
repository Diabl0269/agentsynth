# Where a key acts

Which focus a rebindable shortcut works from; the full key list is [shortcuts.md](shortcuts.md).

**A key that clashes with nothing in the focused area works from anywhere.** Every rebindable action has a scope
(`Source/ShortcutManager/ShortcutScope.cpp`):

- **Command**: every command action. `MainComponent::keyPressed` dispatches it from any focus; its own active state
  decides (a timeline-only command on a closed timeline says "Timeline is closed").
- **Global**: a surface action that names the area it runs on. The timeline's J, P, F, Ctrl+F, Cmd+Left/Right, the
  tool digits 1-8, the Shift+digit shapes, the Option+1/2 locator jumps and Shift+Cmd+J; the piano roll's scale
  filter (Option+S) and velocity strip (Ctrl+V on the Mac) while a clip is open in it; the mixer's Inserts and EQ
  section toggles while it shows; the AI panel's New Chat, History and Export while it is open; the Sounds view's
  preview key (Shift+Space) while it shows.
- **Panel**: a surface action that acts only where its own area holds the keyboard, with the reason written beside
  it. It acts on the focused item of that area (a track row's M/S/R, a mixer column's E, a drum cell, an EQ band);
  it is an edit of that area's selection (quantise, nudge, transpose, the clip and track copy keys: like Copy and
  Delete, an edit follows the area that holds the keyboard); it is an arrow, Return or Space, which every area keeps
  for its own walk; it belongs to a tool window (the shape window's tool digits, the sampler map's P); it opens a
  menu (Shift+8, the pen's shape menu: a menu opened by keyboard opens beside the focused control); or its chord is
  also a command's or another global key's on one platform (the mixer's Sends toggle and the piano roll's Scale
  panel share Ctrl+S on the Mac, and Ctrl+S is Save off it; the drum machine's Shift+Space is the Sounds preview).

**"No clash" is JUCE's own bubbling.** The focused component and its parents get a key first, so a text field types
its digits, a knob opens its type-in on a digit, a track row keeps M, a tool window keeps its own tool digits and
Snap key. A key that reaches `MainComponent::keyPressed` unconsumed is one the focused area did not want: a command
runs first, then `MainComponent::forwardGlobalSurfaceKey` runs the first global action bound to it whose area shows,
by calling that area's own `keyPressed` (so the key does exactly what it does there, with the same toast and the same
lit tool button). A global action whose area already had the key (focus inside it) is not run twice. A timeline key
that needs the view (a tool, a draw shape, snap, follow, make section) with the timeline off screen (the dock closed,
or on another tab) changes nothing and toasts "Timeline is closed" with a Show timeline button. The Option+1/2 locator jumps only move the play cursor, so they are declared view-free in `ShortcutScope.cpp`
and work with the timeline closed (with no loop locators set they toast "No loop locators set"); the Cmd+Left/Right
glides are held keys driven by animation frames, so they stay view-only. The other areas let the key go when they are
not open. Tool windows relay a global key
too (`isWindowForwardableShortcut` in `AppShortcutRelay.cpp`), and a detached
panel's window hands it to `MainComponent::keyPressed`.

**Guards.** `ShortcutScopeTests` fails on an action with no scope (a new action must be tagged), on a global action
that shares its chord with a command or another global action on either platform's defaults, and on two commands
that share a chord. `GlobalKeySweepTests` presses every global action's current binding from every focus region of a
real window (each main view, a piano roll open, the AI panel and Sounds view open) and needs it to run; it presses
the tool and Snap keys on every focusable control and fails a control that takes them and does nothing with them
(a text field must type the digit and leave the tool alone); it checks a rebind, the closed-timeline toast and the
tool-window relay. A global action with no probe in the sweep fails it.
