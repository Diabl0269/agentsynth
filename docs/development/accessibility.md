# Accessibility

Every control in the app must work for someone who never touches a mouse or who hears the UI through
a screen reader. The coverage test (below) keeps the gaps from growing.

Which key does what across the app (arrows, Option+arrows, Tab, delete, warning dialogs): [keyboard rules](../control/keyboard-rules.md).

## The rule

Every new or changed control:

1. **Is keyboard-reachable** - either it is its own Tab stop (`setWantsKeyboardFocus(true)`), or it
   sits inside a focus region that moves between its items with the arrow keys (the mixer panel is
   one focusable leaf; its columns are reached with Left/Right, Down moves from a column into its insert, send
   and EQ rows and Up back, Shift+Up/Down nudges the fader; the small icon buttons that take no key of their
   own -- a column's colour dot and sources badge, and each row's bypass button and delete cross -- are Tab stops too). It acts on
   Space/Enter or the arrow keys the way a native control would, and every new key is a rebindable
   action (below). The exceptions are the arrow keys of a list of controls (below), the Settings window's
   Cmd+1..9 (a fixed positional key; see Switching tabs and Tab strips), and a key inside a focused editor that a native control would also
   own (the arrows, Return and their modifiers in the EQ curve and the curve editor): that is the
   control's own behaviour, not a global shortcut, and is documented with the view
   ([`visualizers.md`](../layout/visualizers.md)); every editor with ordered dots follows the one key map in
   [`point-editing.md`](../control/point-editing.md).
2. **Shows the accent focus ring** when it holds keyboard focus.
3. **Has a screen-reader name** - `setTitle("...")` on the component (a button's text counts), plus a
   value or role where it applies (a slider's `textFromValueFunction`, a meter's accessibility value).
4. **Has a tooltip** that names its shortcut when it has one (`Play (Space)`).
   **Length:** a tip is a name and two or three keys, at most 90 characters, never a how-to (a long tip covers the control
   and hid a whole proof video). The full key list goes in the module help (`docs/modules`) and the control's accessible
   description. `ThemeSweepTooltips` (`Tests/UI/Theme/ThemeSweep/ThemeSweepTooltipTests.cpp`) walks every component of every
   module card and swept dialog and fails a longer tip; its named allow-list only shrinks.
   A button that shows its words gets only the explanation ("Draw the filter's output...", never "Show Spectrum: draw
   ..."), and a button named by a caption beside it (a Macros button's "M2" under its On/Off) never repeats the caption
   either; an icon-only button's tooltip starts with its name. `synth::ui::setButtonTooltip` (`Source/UI/Layout/ButtonTooltip.h`)
   applies both, and an action with a button on two surfaces (a card and the window it opens) takes its label and tooltip
   from one constant in `Source/UI/Layout/ActionTexts.h`. `Tests/UI/Accessibility/TooltipRulesTests.cpp` walks every card
   and the EQ and Sampler windows for both, and `ShapeWindowThemeTests.cpp` runs the same walk
   (`TooltipRulesWalk.h`) on the Filter and LFO shape windows. A row of the shared list popup (`ModMatrixPicker`) is not
   a button: its screen-reader name is always set, but its tooltip ("Name, detail") shows only while its name or second
   line is cut off at the row's width, so it never repeats words that are already visible (`textIsCut`,
   `Source/UI/Layout/TextFit.h`, the rule the Sound packs rows also use); it follows every resize of the row.
   `TooltipRulesPickerRows` in `TooltipRulesTests.cpp` and `ModMatrixPickerTooltip` in `ModMatrixPickerSpacingTests.cpp`
   guard it.

## Lists with painted rows or messages

A list whose rows are painted (the module library) is one element with a `list` handler whose
read-only value text follows the keyboard-focused row, and it posts a value-changed event only when
that text changes; the wording lives in a pure header with a unit test
([`docs/layout/module-library.md`](../layout/module-library.md#screen-reader)). A list of real
components (the AI chat's messages) is a `list`-role container whose children are `listItem`-role
components titled with their text ([`docs/ai/chat-component.md`](../ai/chat-component.md#screen-reader)).

A stock JUCE list whose rows ignore the selection when they paint (the Settings Audio tab's channel and
MIDI input lists inside `juce::AudioDeviceSelectorComponent`) gets `synth::ui::ListBoxFocusRing`
(`Source/UI/Layout/ListBoxFocusRing.h`): while such a list has keyboard focus the accent ring is drawn
around its selected row, and a list that takes focus with nothing selected selects row 0 (selecting never
flips a tick; Return does). The selector rebuilds its lists when the device changes, so the helper re-scans on
child changes and focus changes, and polls the selected row with a light timer only while a list has focus.

## Focus order

Focus moves between regions with Tab/Shift+Tab (`control/focus-regions.md`) and inside a region with that region's own
keys. A region whose root is a plain container (the Timeline's routing pane, the piano roll's scale pane, the AI panel, the MIDI Remote panel) takes focus
itself, enters its controls with Down, steps with Up/Down in on-screen order and returns with Escape
(`Source/UI/Layout/FocusStepWithin.h`; the AI panel's message box keeps its own Up/Down and leaves with Escape, and the MIDI Remote panel's controller surface keeps Escape for clearing its selection, a second Escape returns to the panel; the Mixer does the same with several selected strips, [strip selection](../mixer/strip-focus.md#select-delete-and-move-strips); controls that show later, such as Sign in and a reply's Upgrade to Pro, are stepped to by the root through bubbled keys); its controls are Tab-reachable through the region cycle, not as stops of the region
before it. A header row of a search box and a button (the Sounds search and its Filters button) keeps Tab inside the row: Tab from the search box steps to the button, Shift+Tab from the button back (`SoundBrowserComponent::handleHeaderTab`). The timeline's track column is one Up/Down walk of track rows and their open lanes. Arrows only navigate where the
focused control does not use them itself (a combo box or text field keeps its Up/Down). A stop is always the control
itself, never one of its parts: a `juce::Slider` turns its own focus off and its text box can take it, so a slider that
is a stop opts in with `setWantsKeyboardFocus(true)`, and the stepping never lands on its text box (VoiceOver would lose
the slider).

A track row also takes Cmd+D (rebindable `timelineDuplicateFocusedTrack`) to duplicate its track, named in the row's tooltip and
beside "Duplicate Track" in its menu; focus follows the copy. It takes Ctrl+E (`timelineShowFocusedTrackModule`) to show its module on the canvas and Ctrl+Cmd+E (Ctrl+Alt+E off the Mac, `timelineToggleFocusedTrackPluginWindow`) to open or close a hosted plugin's window, both named in its tooltip; the row's target button does the same, is a Tab stop with the focus ring, and is named "Show <track> module" (the mixer column header has the same button, "Edit <channel> on canvas"). A row that has a menu (a track row, an automation lane header, a modulator row) has no "..." button: the menu is a
right-click, Shift+F10 (`KeyboardContextMenuProvider`) or Return on the focused row, the row is named for what it is
("Cutoff automation lane") and its tooltip lists the three ways in. A modulator row's wave button is its Shape menu (a
Tab stop whose tooltip and spoken value name the shape); controls its height has faded out are no Tab stops.
A lane header's control chips, its "+" button and the "+" row's buttons are Tab stops with a name and a tooltip ("Name: what it does"); in Edit controls Left/Right walk the chips and Alt+Left/Right move one, as the arrows of a list of controls ([`lane-controls.md`](../timeline/lane-controls.md)).

The question that Backspace or Delete on a track row (or mixer strip) asks is an alert window: Delete is the default button (focused on open, so Return confirms; Cmd+Z undoes it),
Left/Right move between the buttons and Return presses the focused one, Escape cancels, Tab reaches the **Don't ask again** box (named, tooltipped, with the preference's way back) and **Delete**,
and every button draws the shared focus ring. It appears and disappears with the popup motion
([animation](../layout/animation.md#popup-windows)); the shared window is `showConfirmDontAsk` (`ConfirmDontAskDialog.h`; its box reads at 3:1 on the window in every theme and lines up with the message text, see [theming](../layout/theming.md#themed-widgets)); the LFO-removal question adds a **Keep module** button between
Remove LFO and Cancel (Tab order = the visual order) and calls its box **Remember my choice**, named and tooltipped the same way; the "Delete the macro of <track>?" question has the same shape
with **Keep track** and **Remove track** (Return), and the track-delete question for a track with a macro mirrors it with **Keep macro**
and **Remove macro** (Return).

Every alert and name prompt shares those keys (`installAlertKeys`, reached through `PopupMotion::attach`), and one that
asks for text opens in its field with the suggested text selected, Tab going on to the buttons. No button
may keep a window-wide Return shortcut (`Button::addShortcut`): JUCE clicks a shortcut button when the key is
released, so Return on a focused **Keep** button would also press **Remove**.

## Module cards

The canvas is one focus region; inside it the arrows move between cards, Return steps into the selected card,
Tab/Shift+Tab walk that card's controls, and Escape (or Tab past the last control, Shift+Tab before the first) goes back out with the card still selected, so the next Tab moves to the next region
([shortcuts](../control/shortcuts.md#canvas-card-keys)). The selected card's accent border is its ring;
each control inside draws its own (`AppLookAndFeel`). A card is a `group` named after its title
(`ModuleComponentAccessibility.cpp`, through `TooltipHelpHandler`). The card is also the tree container of its controls (a focus container for the tree only, so Tab and the arrows are unchanged) with a traverser that keeps a rule-disabled control: JUCE's own walk drops every disabled component, so a greyed Pan would vanish from the screen reader instead of staying named "Pan", reporting disabled and carrying its hint. Every knob, combo and toggle on it is named
after its parameter and, unless its name is already drawn beside it, gets a tooltip naming it (a knob or combo with a
visible caption keeps the screen-reader name and shows no duplicate name tooltip; a mapped one shows only its MIDI mapping), by one pass that runs after the card has built its controls
(`applyControlAccessibility`; it also tells the MIDI Learn registry, which composes a mapped control's
tooltip from the base one). A knob's spoken value is the parameter's own text through the slider's text
function, so a frequency parameter that formats itself (`Source/Modules/ParameterText.h`, the Filter cutoff)
reads "Cutoff, 1.2 kHz". Card knobs are `CardKnobSlider`s: they take focus and each key step is one change
gesture (one undo step). A card fader (`CardFader`) is a slider too, with the same keys (arrows, Shift for a
fine step, Page Up/Down, Home/End) and its focus ring drawn round the cap by the fader painter. A
segmented switch (`CardSegmentedSwitch`) is ONE Tab stop that Left/Right/Home/End move; to a screen reader it
is a `group` named after the parameter holding one titled radio button per value, the selected one checked.
The Depth picker in Settings > Appearance > Controls (`DepthPicker`) is one of these switches, titled "Depth", beside a
"Depth" caption: Flat, Soft and Rich radio buttons, one Tab stop, Left/Right/Home/End pick as they move, tooltip "Flat, Soft or Rich: how much light, shade and lift cards, icons and knobs get".
A stepper (`CardStepper`, the number field) is ONE Tab stop titled after the parameter ("Octave", "Steps", "Swing") with a
focus ring; Up/Down (Left/Right in a row) step, Enter or a digit opens the type-in box (typable fields), and to a screen
reader it is one element whose value is the value text. Its tooltip names the gestures. A composite control (the stepper) is registered for
MIDI Learn as a whole: a right click on any part of it resolves to the registered ancestor
(`ModuleComponent::mouseDown`). A Hosted Plugin's "+ N more outputs" fold line is a Tab stop that Enter or Space toggles, and its Outputs panel is a popover whose Show switches are Tab stops (Up/Down move between rows, Space toggles, Esc closes), each titled and with a tooltip ([plugin-card-layout](../control/plugin-card-layout.md#outputs-panel)). None of these keys is global, so none is a `ShortcutManager` action. The painted jacks get invisible stand-ins named
"Audio L input" and so on that take no click (a press on the jack still starts a cable) but are Tab stops, after the
card's body controls and before its header buttons. Return on a jack opens its connections panel
(`PortPanelController::openFromKeyboard`), the panel takes the keys, and Esc puts them back on the jack. The jack
that holds the keys wears the shared accent round focus ring (`paintFocusRingAlways`, radius 10 round its dot, stroke
the theme's focus stroke, outside the shaped-output ring), painted in the card's live layer from real focus; never a
box. There is no keyboard cable creation: the panel's Add destination connects.

## Which focus helper

| Thing that takes focus | Helper |
| --- | --- |
| A whole panel or focus region | `paintFocusRegionOutline` (`Source/UI/Layout/FocusRegion.h`) - translucent, panel-weight outline |
| A small control (button, toggle, knob, slider, custom widget) | `paintFocusRing` (`Source/UI/Layout/FocusRing.h`) - solid accent ring, 1.5x the theme border weight (2.5x on a light theme, where a thin ring vanishes against a white control) |

### The ring is for the keyboard

A mouse press moves keyboard focus as always but shows no ring; the next key shows it (a shortcut chord aside, below), on whatever the keys act on, and
acts there at once (what `:focus-visible` does on the web). A text field or a combo box keeps its ring after a press,
since typing goes there, and so do the thin region outlines: they say which panel has the keys. A modifier held alone is
not a key. One app-wide watcher (`Source/UI/Layout/FocusVisible.h`, installed by `MainComponent`) holds the answer;
`showsFocusRing` and `paintFocusRing` already ask it, and a painter that calls `paintFocusRingAlways` for a mark that
stands for keyboard focus asks `showsFocusRing(*this)` or `focusMarksShown()` first, never `hasKeyboardFocus` alone and
never a flag of its own.

A Cmd or Ctrl chord is a shortcut, not keyboard driving: undo, redo, copy, paste, duplicate and the rest leave the
rings as they are, hidden after a press and shown after a key. A chord that moves the keys still shows them: Cmd or
Ctrl with an arrow, Tab, Home, End, Page Up or Page Down (a move inside a grid changes no JUCE focus, so the key itself
is what says so), and a command whose whole job is to move to another place (focus a region or panel, show a bottom
tab, select the next module), which calls `revealFocusMarks()`. Alt with an arrow and plain keys show them as before.
`FocusVisible.AShortcutLeavesTheMarksAsTheyAreAndANavigationChordShowsThem` and the `ChordFixture` tests in
`DrumMachinePasteFocusTests.cpp` hold it. `ReachSweepShell.APressShowsNoFocusRingInAnyRegionAndTheNextKeyBringsIt` presses two controls
of every class in every focus region of every scene and compares the window after the press and after the next key; a
painter that skips the question, or a region no scene opens, fails it. `FocusVisibleTests.cpp` pins the rule itself.

A right press is the exception: it shows the ring at once on what it pressed, while its menu is open and after, so the
ring says what the menu is about. It does so only when the keys end up on the pressed component or a parent of it (a
parent may paint the ring on the pressed part of itself); a right press on something that takes no focus lights no ring
elsewhere. This lives in `FocusVisible.cpp` alone, never in a widget: some parents take the keys from a mouse listener
that runs after the watcher, so it asks again on each focus change until the next press or key, and that second look only
turns the ring on. `ReachSweepShell.ARightPressShowsTheFocusRingOnWhatItPressedInEveryRegion` presses every region with
the right button and judges with the menu still open.

### A press moves the keys

A left press or a right press on anything the keyboard can reach makes it what the keys act on, whether it is a real
component or a cursor its owner paints (a step cell, a morph dot, a mixer row). A new painted cursor:

- moves on **both** buttons, in `mouseDown`, **before** any `isPopupMenu()` return and before a menu opens;
- on a right press does nothing else: no drag, seek, toggle or edit starts;
- keeps a multi-selection when the pressed item is already in it, and selects the item alone when it is not;
- joins the press sweep: a row in one of the `Tests/UI/Layout/PressFocus*SweepTests.cpp` tables (the curve
  and morph map rows are in `Tests/UI/Layout/PointEditing/PointEditorSharedMouseTests.cpp`) and in `PressFocusSweepNames.h`. `PressFocusRegistry.EveryPaintedCursorIsInThePressSweepOrSaysWhyNot` fails for a file that
  asks whether focus marks show and is on no row and has no stated reason.

An owner whose `mouseDown` hands the keys to a part of itself or to a neighbour (a morph map's dot, the take a header
names) calls `rightPressIsOn(part)` (`FocusVisible.h`) there, or the right press would show no ring on it.

Where rows share one owner and a press can also land beside them, a press on another part ends the row
(`MixerPanelComponent::pressPartRow`), or Delete would act on a row the user has left. A bar with a roving ring (`KeyRing`, `ToolbarComponent`, `CanvasToolbar`) moves its slot
to the pressed button without starting the ring or taking the keys, so Return never presses an older one; the module
library keeps its row the same way.

Every ring is that one stroke: a painter never sets its own width. A ring that stands off a control (a fader's cap,
a ticked box, the active dock tab, the Morph Map's plot) sits `kFocusRingGap` (3 px, `FocusRing.h`) outside it, or for the
dock tab `kTabFocusRingGap` (`BottomDockTabModel.h`) inside its edge, where a band of the strip's background colour keeps
the ring clear of the tab's accent fill. The dock tab's ring has the tab's own rounded shape (`theme.metrics.pillRadius`) and its band is a stroke concentric to it, so both line up with the resting tabs and stay even round the corners (`TheTabsFocusRingHasTheTabsOwnRoundedShapeInEveryTheme`; `TheTabsIconsAndLabelSitOnItsVerticalCentreInEveryTheme` measures the label and icons against the tab's centre). A painter with a theme but no component (the fader) calls `paintFocusRingForTheme`. `FocusRingConsistencyTests.cpp` pins the thickness in every built-in theme, the fader's
ring against it, the tab's gap, and 4.5:1 for the icons on the active tab.
`FocusRingSweepTests.cpp` measures every focusable control in every theme (thickness, flush or stood off, centred, clear of its text); a control that paints its ring in its own bounds is flush with them (the Library sidebar's Modules/Sounds switch is its own track, the sidebar leaves the air round it; an icon in a header button keeps `kHeaderIconEdgeIndent` clear of the ring). The gaps it still lists are controls whose selected or on state is filled with the accent to the edge, so a ring over it shows thin, and the pill search fields, whose ring stands off outside their bounds; the list only shrinks.

A ring that follows a tracked item rather than the component's own focus (the piano roll's focused
note) calls `paintFocusRingAlways`, which draws the same ring without the focus check (the painter makes the check above).

A control that is only painted (no child component), such as the piano roll's header chips, gets a
transparent child button over it: it is the Tab stop and carries the name, role and tooltip, while
the parent keeps handling the pointer (`PianoRollHeaderChip`). A timeline lane header's name is the same
idea with a painted button (`LaneNameButton`): mouse-inert, so a drag from the name still reorders the lane, with the
header firing its `onClick` on a click and the button taking Return and Space itself.

`AppLookAndFeel` already draws the ring for buttons, combo boxes, text editors, toggles, rotary
knobs and sliders, so a stock control needs nothing. A custom-painted control calls
`paintFocusRing(g, area, *this, cornerRadius)` at the end of its `paint()` and repaints in
`focusGained`/`focusLost`.

## Adding a rebindable key

1. Add a row to `ShortcutManager::getActionTable()` (`Source/ShortcutManager/ShortcutManagerActionTable.cpp`),
   keeping each category's rows contiguous.
2. Give it a default in its category's `add…DefaultBindings()` in
   `Source/ShortcutManager/ShortcutManagerDefaults.cpp`.
3. Add its `getActionDescription` text in `Source/ShortcutManager/ShortcutManagerActionNames.cpp`.
4. Update the row-order pin in `Tests/UI/Settings/ShortcutsSettingsTabTests.cpp`.
5. Add it to [`docs/control/shortcuts.md`](../control/shortcuts.md).
6. A command action also needs its `AppCommands.h` enumerator and `getCommandForAction` mapping, and a row
   in `MainComponentCommandTable.cpp` (the row-order pin is `MainComponentCommandTableTests.cpp`).

## formatShortcutHint

```cpp
juce::String formatShortcutHint(const juce::String& base,
                                const juce::String& shortcutDisplay);
```

Composes tooltip text with an optional keyboard shortcut hint appended in `[brackets]`. An empty
`shortcutDisplay` omits the hint. Used by feature controls to produce consistent `setTooltip()`
strings.

## The coverage test and its baseline

`Tests/UI/Accessibility/AccessibilityCoverageTests.cpp` audits every visible, accessible interactive
control (buttons, sliders, combo boxes, text editors, anything that wants keyboard focus) on a
headless `MainComponent` (panel state pinned: library open, bottom dock open on the Timeline tab, AI chat and mod matrix closed, so the count does not depend on saved settings), one card for every built-in module type (`ModuleCards`, one aggregate entry; types needing a plugin binary, a timeline track or mixer/macro plumbing are skipped, the list is in the test), each Settings tab, the module library, the AI chat (one message in the list), the MIDI Remote panel (a controller from a template with one control selected), the Mod Matrix (two routings, `ModMatrix`) and its search picker (`ModMatrixPicker`), the mod dot's panel on both its pages (`ModDotPopover`), the piano roll (a clip loaded, the velocity strip shown, the scale-assist panel open on its custom-scale editor), the mixer panel (`Mixer`: two tracks, a bus, a send and an EQ insert, with sends, inserts and EQ shown), and every dialog and popup that can be built without a window (Export Audio, Sign in, Configure I/O for a macro, the macro auto-port prompt, the per-module Dual I/O popup, the EQ window, the module views built on their own (`ModuleViews`: the EQ curve, the curve editor and the threshold control, the three that take focus, with the read-only visualizers beside them), the welcome screen, the colour picker, the module library help popover), and counts two gaps per
surface: **missingName** (empty `setTitle`, and for a button empty text; a custom accessibility handler is not consulted because it does not exist without a native window) and **missingTooltip**. The counts must equal the
entry in `Tests/UI/Accessibility/AccessibilityBaseline.h`:

- More gaps than the entry fails and prints every gap path: fix the control you just added.
- Fewer gaps than the entry passes but prints a `[ NOTE ]` line: lower the entry in the same change
  that fixed the gap. (Equality would be stricter, but a few controls exist only on some machines, so
  it would fail on one CI platform or another.)
- Never raise an entry. A new surface is added with its real counts.

## Key rings

**Which key walks what** (FRO1549): a bar of controls takes Left/Right, a panel of controls takes Up/Down, and Tab stays the region cycle or the editor's walk. The drum clip header and the piano roll header are bars: Left/Right (`EditorTabWalk`) step along the same stops Tab walks, and past either end go back to the grid. A stop that owns the plain arrows (a slider, the Swing field, the velocity box) keeps them and takes Alt+Left/Right instead, so every stop is reachable and leavable by arrows. The Drum Ideas popover is a panel: Up/Down step its controls and Escape closes it. A ring-owned top bar (the Mixer's, the Timeline's) is one Tab stop: Tab enters the ring, the arrows move inside it, the next Tab leaves ([Mixer top bar keys](../mixer/top-bar-keys.md#tab-the-top-bar-is-one-stop)); the piano roll and drum machine headers still Tab-walk their controls one by one.

A panel that keeps real focus on its root while a ring moves across its top bar uses `synth::ui::KeyRing`
(`Source/UI/Layout/KeyRing.h`): the Timeline's and the Mixer's top bars. The ring is a painted box (`paintFocusRingAlways`,
drawn in `paintOverChildren`), or, on a [neutral toolbar button](../layout/chrome.md#neutral-chips), drawn by the button inside its own chip: `KeyRingStop`),
so it tells a screen reader nothing by itself: the owner returns
`KeyRing::createAccessibilityHandler()` from its own `createAccessibilityHandler()` (role group, value = the ringed
control's name, empty when off) and the ring notifies `valueChanged` on every enter, move and leave. The owner's
`focusLost` calls `leave()`. Down leaves the ring and then runs the owner's optional `KeyRing::onDown`, which puts focus on the first control below the bar (the Timeline's Add Track, the Mixer's strip), so the key never ends on a panel root that draws no ring; Escape only leaves. The Timeline sorts stops by on-screen X; the Mixer passes `Order::given` because its
reading order is not left to right. A stop is skipped unless it is enabled, visible up to the owner and laid out to a
non-empty rectangle, and the step helper's Up/Down (`neighbourStop` over `shownFocusableDescendants`, `FocusStepWithin.h`) skips zero-size
controls the same way, so a key
never lands on something that shows nothing. `makeKeyRingProbe(ring, id)` gives the owner a hidden child that reports
the ringed control's name to test mode (`topBarRing`). The main Toolbar and Canvas toolbar keep their own, older ring, with the same keys ([Arrows go round in a bar](#arrows-go-round-in-a-bar)).

## Arrows go round in a bar

In a bar of buttons, **Left on the first one goes to the last, Right on the last goes to the first**; Home and End jump
to the ends; hidden and disabled stops are skipped, across the wrap too; with one stop in use the ring stays on it. The
ring is simply at the other end, nothing slides. There is no preference and no hop from one bar to the next: Tab moves
between areas, Down or Escape leaves a bar for what it belongs to. One helper, `ringStep`
(`Source/UI/Layout/RingStep.h`), does the walk for every bar and for a search list's highlight:

| Bar | Down / Escape |
|---|---|
| Timeline top bar, Mixer top bar (`KeyRing`) | Down to the first control below, Escape back to the panel |
| Main toolbar | the view in the main area |
| Canvas toolbar | the canvas |
| [Lane chips](../layout/lane-chips.md) | the editor's grid |
| The audio clip editor's selection strip (`EditorTabWalk::setArrowRing`) | Down to the waveform; Escape clears the selected part and lands there. Tab walks on through the strip to the back chip |
| The AI panel's title bar | As the rest of the AI panel: Down steps on to the panel's next control (the next button in the row first), Escape goes back to the panel |

Not a bar, so the old ends stay: [tab strips](#tab-strips), lists in Settings and dialogs, rows where the last step
already leads somewhere (the EQ band chips go on to "+", the piano roll and drum machine headers back to the grid).
Guards: `RingStepTests.cpp` and each bar's keyboard tests.

## The reach test

`Tests/UI/Layout/KeyboardReachTests.cpp` checks that every operable control (button, slider, combo box, text editor) in every keyboard focus region is a keyboard stop. It walks the regions of a real `MainComponent`'s `FocusRegionRegistry` (each main view in turn, the routing pane and Mod Matrix open, then the piano roll and the drum machine open on a clip) and every dialog of the theme sweep registry, so a new region or dialog is covered without being listed. A control is reached when it is one of `focusableDescendants(region root)`. A control that takes no clicks (`setInterceptsMouseClicks(false, ...)`, such as the routing pane's channel chip) is read-only and not walked; the control beside it that does the finding carries its facts in its description. A region that reaches controls with keys of its own (the toolbars' key rings, the timeline top bar and the mixer's top bar, both `synth::ui::KeyRing`; the mixer's one-leaf keys; the Settings tab strip) has an adapter in the test with a one-line reason; a segmented switch and a lane chip row count as one control. A control that is not reached fails with `<region> / <control>`, unless `kKnownGaps` lists it with its ticket. The list may only shrink: a listed control that is now reached fails with "fixed - remove it from kKnownGaps". A region with no operable control and no adapter fails, since the walk is then not seeing it. Every stop a key can land on, the region's `shownFocusableDescendants` and its key ring's stops, must also show: visible up to the region root with a non-empty size, or the test fails with "a keyboard stop that does not show". The per-region counts are printed in the test output.

## Key standards on every control

`Tests/UI/Layout/KeyStandardsSweepTests.cpp` gives every focusable control of every focus region (the reach test's scenes) and every dialog real keyboard focus and presses keys through `RealKeyDelivery.h`, which hands the key to the window's `ComponentPeer::handleKeyPress` (key listeners, then `keyPressed` up the parents) and reports whether and by which component it was handled. It checks: Space reaches the transport (a focused button that consumes it to press itself is fine; a modal prompt keeps it, a tool window hands it to the app) and opens no menu; Cmd+Z reaches the app's undo (not in a text field, nor in the Controllers panel, which has its own history); Return clicks a button once and opens a combo box's menu, which appears touching the combo box and closes on the next Escape; Escape closes a dialog (a text field keeps it). Failures are `<surface> / <control>: <what>`; known ones are in `kKnownGaps` and may only shrink. It runs on macOS and Windows; an entry carries a `GapPlatform` (`SweepPlatform.h`) when only one platform has it, and is not judged on the other. `RealKeyDelivery.h` is the helper for any test that needs a key delivered as the OS does.

`Tests/UI/Layout/ReachSweepTests.cpp` (walker in `ReachSweepWalk.h`) is the real-key reach sweep. In each scene (every main view with the dock open, the canvas with it closed, the library showing Sounds, the timeline's and the mixer's side panes, a piano roll, a drum machine, the AI panel with the Mod Matrix) it focuses each region and presses Down, Up, Left, Right, Tab, Shift+Tab and Escape from every place focus lands, walks the key rings (toolbars, the timeline's and mixer's top bars, the mixer's focused column, the zones pane's cursor) to their end, and presses Cmd+1..4 and Cmd+Shift+Up each followed by the arrows, all through `RealKeyDelivery.h`. After every key it asserts: focus is in some region; the stop it landed on draws a ring (a ring source of its region shows, or rendering the region with focus on the stop and on a neutral helper differs around it); no ring is left on after focus left its owner; Tab and Shift+Tab that leave a region land in the next open one. After the walk every stop of the region (and every ring stop) must have been reached by keys. Failures are `<scene> / <region id> / <control>: <what>` and known ones live in `kKnownGaps`, a list that may only shrink; a gap marked `varies` shows on some machines only (the CI runner's screen and timing differ) and is not judged when it is not found. `AGENTSYNTH_REACH_VERBOSE=1` prints every step. `ATabWhileAnActionToastShowsLandsOnItsButtonFromEveryRegionOfEveryScene` shows an action toast on each surface (canvas, timeline) in every scene and presses real Tab, Shift+Tab, Escape and Return from every open region: Tab lands on the toast's button, Escape dismisses it and gives the keys back, Return presses it once. `TheLibraryColumnStepsRootSwitchSearchListWithRealKeysInBothViews` in the same file presses real Down and Up keys through the library column in every scene and both views: the region cycle lands on the column's root (ringed whole), then the Modules / Sounds switch, the search field and the list, and back.

## Tab order follows reading order

`juce::KeyboardFocusTraverser` orders the children of one parent by top edge, then left edge, so a row that mixes control heights (a full-height button beside a short bar) is walked out of reading order unless it sets an explicit focus order. `Tests/UI/Layout/TabOrderReadingSweepTests.cpp` guards the whole app: it walks every parent in every focus region (the same scenes as the keyboard reach test: each main view, the piano roll and the drum machine open) and every dialog of the theme sweep registry, asks the parent's own traverser for the Tab order, and checks that the parent's children, each standing for the stops inside it, follow reading order: top to bottom by row band (two children are one row when their vertical extents overlap by half of the shorter), then left to right. Children whose bounds overlap (a handle on its bar) are layered, not in a row, and are not compared. A violation fails with `<surface> / <parent class>: <first stop> before <second stop>`. Fix it with `synth::ui::setReadingFocusOrder` (`Source/UI/Layout/ReadingFocusOrder.h`; the transport bar, the track header and the timeline panel use it; name every focusable sibling, since one left out sorts after the named ones) or `setExplicitFocusOrder` in reading order (`ModDotSourceRow`) or equal heights; one that cannot be fixed yet goes in `kKnownGaps` with its ticket. The list may only shrink: a listed finding that is now in order fails with "fixed - remove it from kKnownGaps". The fixtures are shared with the keyboard reach test (`KeyboardReachFixture.h`). The one-row guard `TabWalksAModRowInReadingOrderOnBothPanels` stays.

A module card walks its own controls (`ModuleComponent::getKeyboardControls`, and its own traverser for the screen reader), and both read the header as one line, so the shorter scope chip keeps its place between its neighbours (`ModuleDesignLanguage.TabWalksEveryCardHeaderLeftToRight`).

The main toolbar and the canvas toolbar show one ring at one weight: while a button is ringed, the thin region outline
of the whole bar is not painted (it only stands in while no button is ringed).

## Controls inside a focus region

Tab is the region cycle, so a region that holds more than one stop (a clip editor's grid plus its header) claims Tab
itself with `synth::ui::EditorTabWalk` (`Source/UI/Layout/EditorTabWalk.h`): the grid is home, the stops are walked in
screen order, and the Tab after a full walk leaves the region
([focus.md](../timeline/focus.md#clip-editor-tab-walk)). `Tests/UI/Layout/EditorHeaderTabReachTests.cpp` checks every
header control of every clip editor is landed on, named and tooltipped; a new editor adds one row there.
The Mixer does not walk its top bar: Tab on the panel puts the key ring on it and the next Tab leaves for the next
region ([Mixer top bar keys](../mixer/top-bar-keys.md#tab-the-top-bar-is-one-stop)).

## Dialogs: Tab order, hidden stops, Escape

Every dialog, tab and popup is held to three more things, all in `Source/UI/Layout/DialogKeyboard.h`
and pinned by `Tests/UI/Accessibility/DialogKeyboardTests.cpp`:

- **Tab and Shift+Tab visit every control once, in visual order, and wrap.** JUCE sorts the siblings of
  one parent by their pixel `y` and then `x`, so controls centred at different heights in one visual
  row come out in the wrong order (the macro port rows do): give them `setExplicitFocusOrder`. A
  control that is visible but has no bounds (a hidden-by-layout combo that was never `setVisible(false)`)
  is a Tab stop nobody can see. The tests walk `juce::KeyboardFocusTraverser` (what Tab asks) with
  `walkTabOrder()` from `TabOrderHelpers.h` and assert the exact sequence of names.
- **No invisible Tab stops.** `removeHiddenTabStops(editor)` takes every focus-wanting part out of a
  `juce::TextEditor` (stock JUCE already keeps its viewport out, so this is the safety net; call it on
  each text field). The stops that really do hide are elsewhere: a `juce::Viewport` hosting a tab's rows
  wants focus by default (`setWantsKeyboardFocus(false)`, and `ScrollIntoViewOnFocus` scrolls the
  focused control into view instead), and an editable slider text box is its own stop, which an
  `ExpandingRangeSlider`-style subclass names (`<title> value`). `TabbedButtonBar` is a keyboard focus
  container whose buttons Tab never reaches, so the tab buttons are not stops at all: the strip is one stop
  (see [Tab strips](#tab-strips)). A tab's content wrapper never wants focus, and the window puts focus on
  the strip when it first shows.
- **Escape closes with Cancel semantics.** The surface's own `keyPressed` handles Escape (an
  `onRequestClose` callback if the caller set one, else `closeHostingWindow()`, which presses the
  hosting `DialogWindow`'s close button or dismisses the `CallOutBox`). A `juce::TextEditor` swallows
  Escape, so each text field calls `bubbleEscapeToParents` and Escape travels up as it would from any
  other control. Return presses the dialog's default button where it has one (Export, Open in Browser).
  **Every dialog opened through `PopupMotion::launchDialog` also closes on Escape and on Cmd+W (Ctrl+W off the
  Mac) from any focused child**, through a key listener the window owns: it sees only keys that nothing below used,
  so an open menu, a text field and a rename editor take Escape first and the window stays. A control inside a
  dialog must therefore return false for Escape and Cmd+W, never use them to refocus; never open a dialog with
  `launchAsync()` directly. Pinned by `Tests/UI/Layout/ModalCloseKeysTests.cpp`, which delivers both keys from every
  focusable control of the shape editor, sampler map and EQ windows, and Escape from every empty text field of the Settings AI, Keyboard Shortcuts, Preferences, Appearance and Feedback tabs.
- **A dialog opens with keyboard focus inside it.** A native window opening is not enough: the first Tab would go
  to the main window's old control until a click. `PopupMotion::launchDialog` and `launchNonModalDialog` therefore
  move focus, once the window is shown, to the content's first focusable child (else the content, else the window),
  unless a control of the dialog already took it. Never add a per-dialog `grabKeyboardFocus` for this; a dialog that
  wants a different first stop takes focus itself before returning. `ModalCloseKeysTests` opens each dialog kind
  (shape editor, sampler map, EQ, Export audio, Export stems, a generic and a non-modal one) and asserts focus is
  inside right after open, that a real Tab moves focus to a different control of it and that Shift+Tab stays inside.

## The colour picker

`ColourPickerPopup` builds its `juce::ColourSelector` without the selector's own colour square and hue bar (private
classes with no focus and no keys) and puts two project controls in their place (`Chrome/ColourPickerFields.h`). Tab
order: the saturation and brightness square, the hue bar, each colour slider and its hex value box, the add-to-favourites
star, each favourite.

| Control | Keys | Screen reader |
| --- | --- | --- |
| `SaturationBrightnessField` | Left/Right saturation, Up/Down brightness, 1 percent a step, 10 with Shift, Home/End saturation to 0 / 100 | title "Saturation and brightness", value "Saturation 40%, brightness 80%", tooltip names the keys |
| `HueBar` | Left/Up and Right/Down hue, 1 degree a step, 10 with Shift, Home/End to 0 / 360 | title "Hue", value "Hue 210 degrees", tooltip names the keys |
| each selector slider (`setWantsKeyboardFocus(true)`, set again after every look and feel change) | arrows, Home, End: the stock `juce::Slider` keys | title "Red", "Green", "Blue" |

Every change goes through `previewNow`, the one live-preview path, and the fields and sliders follow each other. A grey
keeps the hue the user chose. Escape and undo are unchanged: the colour goes back to the opening one. Pinned by
`ColourPickerKeyboardTests.cpp` (real key dispatch, Tab order, names and values) and `ColourPickerEscapeTests.cpp`.

## Grids of painted cells

A grid whose cells act on one pick (the Drum Kit's pad grid, [`drum-kit.md`](../modules/drum-kit.md#the-card)) is one
Tab stop: a `group`-role component titled after the grid, with the solid focus ring around it. It handles the arrows,
Home/End and Space/Return itself, and passes on any key with Cmd, Ctrl or Alt to the app's shortcuts. Each cell is a
mouse-inert, non-focusable child with a `button` handler (press does what a click does), titled with its name, kind
and place ("Snare pad, built-in sound, 2 of 8"). A pick is announced. The grid's tooltip follows the cell under the
mouse.

## The morph map and shape editor

The Filter card (Custom type), the LFO card (Custom shape) and the shape editor window use `MorphMap`; the audit covers
them as the `MorphShapesCard` (both cards) and `ShapeEditorWindow` surfaces (no baseline gaps). The map is a Tab stop with the soft region
outline, and each dot, the cursor and the two edge sliders is a transparent, mouse-inert stop over the painted thing
(the `PianoRollHeaderChip` idea) with the solid focus ring: Tab goes map, dots, cursor, Morph X, Morph Y, then Morph Z and Morph 4 to 6 when they show. Each of those four bars is named for what it sets (the selected shape, or the position), a greyed one says why, and Shift+F10 on a 4, 5 or 6 bar offers **Remove this direction**. From a focused dot, the cursor or a strip, Tab and Shift+Tab (the region-cycle bindings, `focusCycleDirection`) walk that same list by index and, past either end, leave through the normal region cycle, so a dot is never a trap and the arrows stay free to move it. Names carry
values and are re-set on every change, including a move, an insert and a removal: a dot reads its place in the list, its
shape and its position ("Dot 2 of 4, shape ah, position X 20%, Y 25%"), the rest "Morph cursor, X 0.40, Y 0.62", "Morph X, 0.40"; tooltips
read "<name> - drag to move, double-click to delete, Return for its menu", "Morph cursor - drag to blend shapes". Keys, all inside the
focused stop and therefore not rebindable actions (the native-control exception in [the rule](#the-rule)): the arrows
move the focused dot, cursor or slider (Shift for a bigger step; held, they glide on, speeding up the longer they are
held, and the whole hold is one undo step), Return on a dot opens its menu (Edit is its first item, so Return twice edits; Escape closes it with focus still on the dot), Delete or Backspace removes it and focuses the
morph cursor (the last shape stays), F2 renames it, the open-context-menu key opens its menu
(`KeyboardContextMenuProvider`), Ctrl+T adds a dot halfway to the next one (the last dot has none; a full list has no
room; both say so in a line under the map and to a screen reader). Each of those key steps, like a press, shows the value readout beside the map ("0.42" or "X: 0.40, Y: 0.62"; visual only: the screen reader already speaks the new value through the stop's title) and it fades 1.2 s after the last step. Escape is not used by the map: it closes the window. In the window Tab continues through the shape chips
(named "<name> shape"), the curve editor ("Shape curve", its own keys above) and the buttons to Done. The tool button shows the tool you are on and is named after it ("Select tool", "Sine tool"), is never lit, opens the tool list on a click, right-click or held press, and its tooltip says what Shift, Escape and Enter do; the pen has a keyboard route: the tool button opens the flyout (Up/Down/Return pick), then with the curve focused Enter applies the pen to the selected stretch of points (the whole curve when fewer than two are selected), announced like any edit; a pen choice is announced ("Sine pen on", "Draw mode off"); Escape closes the
window with the shared fade (`closeHostingWindow`); the window is not modal, so a click in the main window moves the
keyboard there and a click back in the window returns it; the window opens with focus on the map, and the app shortcuts that make
sense there (Space, undo, redo) still work from it (`AppShortcutRelay`). Pinned by `Tests/UI/ModuleViews/ShapeEditor/`.

The Filter window's grid rows are ordinary Tab stops in visual order: Grid (a segmented switch titled "Grid"), Level
("Level"), the one Snap button ("Snap", on or off; its tooltip names the bound key, J by default), then the second row's one visible control: Steps,
the shared Key field (its picker opens on Return or Down) or the Root box ("Root"), and Guides. Each has a tooltip
saying what it does; the Root's says when the Played note needs a Pitch cable. Grid lines never rely on hue: a
landmark is brighter and wider than a snap line, and an out-of-key note is dotted; the kind hue (accent for notes,
warning for harmonics) only adds to that. **Ring helpers** is a button after the tool button (Return or Space opens its menu, the
arrows pick an item; Stack harmonics opens a popover whose Root, Harmonics, Each quieter by, Width, Cancel and
Stack are each a named, tooltipped Tab stop, Return stacks, Esc closes). On the card, the Custom type's Cutoff knob menu (right-click or the open-context-menu key)
holds **Snap to notes**; snapped, Up/Down step one note and the knob's value reads "A2 220" (the note and the whole hertz; a screen reader hears "A2 220 hertz").

## Verifying for real

The test proves names exist, not that they read well or that Tab reaches them. Run the app, Tab
through the area you changed and watch the ring, then dump the macOS accessibility tree of the running
process with pyobjc (`AXUIElementCreateApplication(pid)`, walk `AXChildren`, print `AXRole`,
`AXTitle`, `AXValue`, `AXDescription`) and check the new names appear.

## Tab strips

**Every tab strip is one Tab stop, and every new one follows this rule** (the bottom dock's strip and the
Settings window's strip both do):

- One focusable leaf lays over the strip (`BottomDockComponent::TabStripFocus`, `SettingsTabs::StripFocus`);
  the tab buttons themselves do not want keyboard focus. The leaf has a screen-reader name and role and a
  tooltip, and draws the accent ring (`paintFocusRingAlways`) around the open tab's button while it has focus.
- With the leaf focused, plain Left / Right switch to the previous / next tab at once and stop at the ends
  (no wrap), Home / End jump to the first / last. The decision is one pure function,
  `synth::ui::tabStripKeyTarget` (`Source/UI/Layout/TabStripKeys.h`); a strip never re-implements it.
- Return (and Space where the surface wants it) moves focus into the open tab's first control (the dock hands
  it to the panel's region root); Tab goes into the content by normal traversal, so the leaf is ahead of the
  content in the Tab order, and Shift+Tab from the content's first control returns to the leaf.
- Keys with a modifier, Tab and Escape are not the strip's: they bubble up to the window.
- A tab's icons (the dock's swap and detach icons) are buttons inside its radio element, never Tab stops of their own: the focused strip presses them with Shift+Return and Option+Return and shows the ring on the icon while that modifier is held.
- There is no global "next tab" chord: the former rebindable `tabPrevious` / `tabNext` actions were removed
  because the focused strip's arrows do the job. A saved binding that still names them is ignored on load.

## Switching tabs

- **A text field may swallow the key.** A key press walks up from the focused control and each
  component's key listeners run before its own `keyPressed`, but a `juce::TextEditor` is at the bottom of
  that walk and answers first: where the platform delivers a text character with Ctrl+digit it types the
  digit of Cmd+1 and consumes the key before the window's handler is reached. (On macOS the peer drops the
  text character while Command is held, so there the key already bubbles.) `synth::ui::TabSwitchKeys`
  (`Source/UI/Layout/TabSwitchKeys.h`) is the one shared guard: attach it to every text field of the surface
  (`attachToTextEditorsIn`) with the surface's tab handler. Combo boxes, sliders, toggles and buttons let
  the key bubble up untouched.
- **Cmd+1..9 is the second fixed key.** The Settings window opens its Nth tab on Cmd+N (a number past the
  last tab does nothing). The key names a position, so there is nothing to rebind, and the tab button
  tooltips say "(Cmd+N)"; holding Cmd over the window also shows each tab's Cmd+N as a hint badge
  (`ShortcutHintOverlay::addFixedKeyTarget`). It is the second exception to "every new key is a rebindable
  action", beside the list arrow keys below. The bottom dock's Cmd+1/2/3 are ordinary rebindable actions, and
  they (like Cmd+J when it opens the pane) leave focus on the dock's strip.
- The Settings window remembers its open tab by name (`settingsTabName`), not by position, because the Audio
  tab exists in the app and not in the plugin.
- **Tests** deliver the key through the listener-then-`keyPressed` walk with a text field as the starting
  point (`Tests/UI/Settings/SettingsWindowTabKeysTests.cpp`).

## Space on a focused button

`juce::Button` presses on Return only. Registering Space with `addShortcut` fires the click from `keyStateChanged` and
leaves `keyPressed` unconsumed, so the key also bubbled to the window's Space command (play/stop). A focusable button
that should answer Space derives from `SpaceClaimingButton<Base>` (`Layout/SpaceClaimingButton.h`): Space presses it
once and is consumed, even on a disabled button. `Tests/UI/Mixer/MixerSpaceKeyTests.cpp` walks every focusable button
of a real mixer panel, so a new one joins the check by existing. The mixer's colour dot is its one listed exception: a
click on a strip often lands on it, so it takes Return only and Space still plays (`docs/mixer/strip-focus.md`).
The AI panel's usage widget and new-chat starters also take Return and click only.
Shift+Space is never a press: it plays a preview, a clip or a Drum Sequencer from whatever control has the keys.

A mouse press on a transport button (timeline bar or status bar) never takes the keys, and a button or text field that
had them hands them to the open clip editor, else the clip lanes (with the timeline closed, the window), so the next
Space runs the song. Tab still reaches the buttons and Space presses them there.
`Tests/UI/Timeline/TransportPressFocusTests.cpp` pins it.

## Return on a focused button

A focused `juce::Button` already takes Return, so never also register it with `addShortcut(returnKey)`: a shortcut hangs
the button's key listener on the top-level window, and a Return release there clicks the last such button showing,
whatever holds focus. On the last of several, the focused button's own click and the window's second one cancelled each
other (the Starter instruments chevron in Settings > Sound packs), and any other row's Return clicked that last one too.
`SoundPacksKeysTest.NoSettingsButtonRegistersReturnAsAWindowWideShortcut` walks every button of every Settings tab.

## Space on a menu field

Opposite of the button rule: a menu-style field (`KeyField`, `FollowKeyField`, `NoteLengthBox`, the mod matrix combos,
the Sampler's instrument picker, every stock `juce::ComboBox`) opens on Return (and Enter) only. Space is not
theirs: it bubbles to the app's play/stop. `PaneKeys`, `KeyRing` and the Sound browser's key relay never open a
combo on Space either. `MenuFieldSpaceTests` walks every combo-style opener of a real main window and pins both keys.

## Focus ring on every select

A dropdown shows the shared accent focus ring (`paintFocusRing`, `FocusRing.h`) while it has keyboard focus: one call at
the end of `AppLookAndFeel::drawComboBox` covers every `juce::ComboBox`, and the routing pane's `RoutingComboButton`
paints it itself. `SelectFocusRingTests` renders focused against unfocused pixels for every focusable control in the
routing pane and every combo box of a real main window, so a new select without a ring fails.

## One ring on every control: the sweep

`FocusRingSweepTests` is the guard that the ring is one ring. It walks every open focus region of a real main window
(each main view, a piano roll and a drum machine open) and every dialog of the theme sweep registry with
`focusableDescendants`, in every built-in theme, so a new control is measured by existing. Each control is painted
at rest and with every ring shown; the difference is the ring, and its text is what disappears when the text is
blanked. It asserts the shared stroke (`focusRingThickness(theme)`), the gap (flush with the control, or the shared
`kFocusRingGap` for a stand-off ring), a ring centred on the control, and a ring that never covers the control's text.
Controls it cannot judge are counted by reason in the test's output (their ring is painted by a parent, or they hold
other stops). Every render has an 8 px margin, so a ring that stands off outside the control's bounds (the search pill's,
whose inner edge is `kFocusFillGap` clear of the pill) is measured too. A finding that is known sits in `kKnownShellGaps`, `kKnownDialogGaps` or `kKnownPlotGaps`,
which may only shrink; never add a new control to it.

Rule 5 covers a custom-painted plot (a plain component of 60 px or more on its smaller side that is not a stock control): the band along each side of its bounds, as wide as the ring's stroke plus the gap (`focusRingInset`), must be one colour at rest, so the ring frames the whole plot with the content inside it. A plot draws into `bounds.reduced(focusRingInset)` and keeps its mapping, hit tests and handles on that same rectangle (the EQ curve does: `EQCurveComponent::plotArea()`). The shared curve editor does the same through `CurveEditorComponent::plotBounds()` (the geometry, so every hit test, and the grid, labels, curve, dots and playhead are in it and clipped to it), so the envelope cards, the shape editor and the modulation curve window all frame their plot; the piano roll velocity strip draws its gutter, guides, separator and sticks inside `plotRect()` and keeps the head range clear of its edge. The module cards are swept too (`FocusRingSweepCards`, one card of every module type). No plot is a known finding now; `kKnownPlotGaps` is empty and a new one is fixed, not listed.

### A fill in the accent steps in from the ring

A control whose on or selected state is filled with the accent (a switch's chosen segment, a toggled text button, a lit
toolbar chip, the selected EQ band chip, a colour swatch) would swallow a ring painted on its edge. While it shows the
ring, its fill steps in from the edge by the ring's stroke plus `kFocusFillGap` (2 px), so the surface shows as a band
between fill and ring; the control's size, text colour and tint do not change. The helpers are in `FocusRing.h`:
`showsFocusFillStep`, `focusFillInset` and `fillHidesFocusRing` (a fill within 0.12 per channel of the accent). A
component whose fill is painted by children sets `kFocusRingOwnerIsParentProperty` on each child (the segmented
switch's segments), and a joined edge stays flush. The bottom dock's tab draws its own band with the same constant.
The sweep paints each control's at-rest image with `setFocusFillStepShownForTest(true)`, so the stepped band is part of
the rest image and only the ring is the difference.

The card header chips and the chips over a picture (the Filter's and the Parametric EQ's icon toggles; `CardChipPaint.h`) follow the same rule with the ring on the chip's own edge: no gap while unlit, the ring is the chip's box (so it never reaches the card's border or a neighbour), and a lit fill steps in from it by the stroke plus `kCardChipFillGap` (1 px, not the 2 px other filled controls use, so the lit surface of an 18 px chip stays large) through `focusSteppedFill` while the ring shows; the glyph stays centred and is drawn small enough to sit inside that fill in every theme. `CardHeaderChipSweepTest` measures the painted ring in every theme, at Soft and Rich, selected and not, by click and by key (at least 1 px clear of the card's border, the chip's own edge, the stepped fill). Every inline toolbar chip, captioned or not (the mixer bar's Inserts, Sends, EQ; the timeline's Add Track, Snap and Sizing; the pitch grid's and mod curve window's Snap and Snap mode; the dock strip's canvas chips), instead sits `kChipRingRoom` inside its button, which is `kChipRingPad` (11 px) larger than the chip both ways, so the lit fill is the same box with and without focus and a mouse click, which gives the control keyboard focus, never shrinks it (`MixerChipSweepTest`, also covering every inline site in `MixerPanelComponentTests.cpp`, whose scan fails a new `setLayout(ToolbarButtonLayout::Inline...)` call site that is not swept). Such a control does not set `kFocusFillHasOwnBandProperty`.

The toggle pill (the footer row's Sync, Poly, Run) and a lit piano key step in the same way through
one helper, `focusSteppedFill` (`FocusRing.h`): it limits a fill (and the rim drawn in the accent) to the ring's area less
the inset, scaled by how far the control has eased on, and the toolbar chip uses it too. `FocusRingSweepTests` also turns
every toggle-able focusable control ON and asserts the ring still shows at the shared thickness with a band of the surface
between it and the fill, in every theme (`...LitToggleHasTheSharedRingInEveryTheme`).

## Arrow keys in lists of controls

A Settings tab or a dialog is a list of controls, so the arrow keys walk it the way they walk the module
library's rows (`ModuleLibraryInput.cpp`). One helper, `ArrowKeyNavigation`
(`Source/UI/Layout/ArrowKeyNavigation.h`), gives a "scope" component these keys; it is a
`juce::KeyListener`, so it only sees keys the focused control did not consume:

| Key (no modifiers) | Focus on | Does |
| --- | --- | --- |
| Up / Down | any control in the scope | moves focus to the previous / next control in the order Tab walks (`juce::KeyboardFocusTraverser`), skipping controls that are hidden, disabled or have no bounds; clamped at the ends (the key is consumed, nothing wraps) |
| Right / Left | a `juce::ToggleButton` | ticks / unticks it through `setToggleState(..., sendNotification)`, the call a click makes, so the setting is saved and undo steps are recorded as on a click; idempotent; Left does nothing on a radio button |
| Left / Right | a `synth::ui::FoldableHeader` (a Preferences section header, a Keyboard Shortcuts section header) | folds / unfolds the section |

**Option+arrows** (Alt off the Mac) step like Up/Down (Left/Right too) from every stop, including one that keeps its
plain arrows, so no menu, slider or list is a trap ([keyboard rules](../control/keyboard-rules.md#optionarrows)). The
same step works in side panes (`PaneKeys`, `optionStepPane`), popovers, dialogs without this helper, alert windows
(`optionStepWithin`) and between a module card's controls. A new control that reads arrow key codes itself must return
false when Alt is down; guards: `OptionStepTests.cpp` (every dialog and card) and `PaneKeysWalk.h` (panes).

**A search list's highlight wraps too.** A list of controls stops at its ends (the table above), as tab strips do; a
[bar](#arrows-go-round-in-a-bar) and a search list go round.
The highlighted row of a search list (the picker behind Cmd+K, the Mod Matrix, Replace with, the instrument picker and
the Add list, `ModMatrixPicker::nextPickable`; the Key picker follows it) is a selection inside one control, and there
Up on the first row goes to the last and Down on the last to the first. Research (from using them, not re-measured in
a harness): macOS menus, VS Code quick-open and Raycast wrap; Spotlight is the one launcher that may stop at the top
row, and the three that wrap agree with the app's other lists. One function, so no picker re-implements it; disabled
rows are skipped across the wrap and headings are never stops. Guard: the `ModMatrixPickerWrap` tests in `ModMatrixPickerTests.cpp`.

Every other key, and an arrow with any other modifier, passes through untouched. Scrolling the newly focused
control into view is the owner's `ScrollIntoViewOnFocus`; a control pressed with the mouse stays where it is, so
the click lands (a text field still scrolls).

- **Attached to**: every Settings tab (`SettingsWindow` creates one per tab content), the Export Audio
  dialog, the Sign in dialog and the Configure I/O (macro port) dialog. The mixer, timeline, piano roll,
  module library, canvas and the card layout editor's list have their own arrow handling and do not use
  it. The layout editor's list is like the module library's: each row (a control, or a group header) is
  one focus stop that takes its own keys (Up/Down between rows; Space, Cmd+Up/Down and Enter are the
  rebindable Layout Editor actions), so the arrows walk rows and never land on a row's widget combo,
  which Tab reaches ([module-card-layout.md](../layout/module-card-layout.md#accessibility)).
- **Native controls keep their arrows.** A `ComboBox`, `Slider` or `TextEditor` consumes the arrows before
  they bubble, so a list can walk onto one but not through it: Down lands on a combo box, the next Down
  changes the combo's selection, and Option+Down or Option+Down or Tab is what moves on. The macro port rows' swatch and Delete buttons
  likewise keep their own arrows, and the Keyboard Shortcuts rebind button, while it listens, takes every
  key (arrows included) as the new binding.
- **A `juce::Viewport` is watched too.** `Viewport::keyPressed` consumes Up/Down for scrolling when its
  scrollbar shows, so the helper also listens on each plain viewport inside the scope
  (`watchViewportsInScope()`, or `watchViewport()` for a dialog that builds its viewport itself), ahead
  of the viewport's own handler.
- **Not rebindable**, same as the module library and the track header rows
  ([`shortcuts.md`](../control/shortcuts.md#settings-and-dialog-arrow-keys)): list navigation is native
  control behaviour, not an action. This is one of two exceptions to "every new key is a rebindable
  action"; the other is the Settings window's Cmd+1..9 ([Switching tabs](#switching-tabs)).
- **Headless tests** cannot hold real keyboard focus, so `ArrowKeyNavigationTests.cpp` supplies the
  "focused" component and the focus landing through the helper's test hooks and delivers keys the way the
  native window does (each ancestor's key listeners, then its `keyPressed`).

### The focus ring on a ticked check box

A ticked check box is filled with the accent colour, so a ring drawn against its edge merged into it.
While a toggle has keyboard focus `AppLookAndFeel::paintToggleButton` (behind `drawToggleButton`) strokes a
1 px separator in the page colour just outside the box and the accent ring beyond that, ticked or not.
The box gives up size only when the row is too short for the ring to fit inside the component (under
about 23 px). `FocusRing.h` is unchanged: every other ring in the app keeps its geometry.

## Origin badge

The pill saying where a library item came from (Yours, Factory, and later Pack and Marketplace) is the one `Badge`
(`UI/Chrome/Badge/Badge.h`): `paintBadge` for a painted row, the `Badge` component elsewhere. It is never the only
carrier of the origin: the row's accessible name includes the badge text ("mine, Yours"), and the badge itself is
named by its kind. Its colours are theme tokens (accent, text-muted, hue-green, hue-amber) and its text keeps 4.5:1 on
every surface in every built-in theme (`ThemeSweepGlyphs`).

## No all-caps UI text

UI text is never written in ALL CAPS: not by typing it that way and not with `toUpperCase()`. Headers and
column heads use Title Case ("Modulation Matrix", "Source"), buttons and strips sentence case ("Collapse
all"). Abbreviations that are capitals everywhere (MIDI, ADSR, JSON, NRPN) are fine. `scripts/check-ui-caps.sh`
enforces it in the Lint job (`scripts/tests/check-ui-caps.test.sh`): under `Source/UI/` it rejects any
`toUpperCase()` call and any string literal with a 4+ letter capitals word that is not in its
abbreviation list. A line that is not UI text (a hex colour code) ends with `// not-ui-text: <reason>`.
Comments are not checked. The same script also rejects a `static` `juce::Font`, `FontOptions` or `Typeface::Ptr` object (it aborts the process at exit; build it per call or use `AppLookAndFeel::uiFont()`); `// static-font-ok: <reason>` opts out.
