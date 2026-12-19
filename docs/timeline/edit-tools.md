# Timeline Edit Tools

`Source/UI/Timeline/EditTool.h` declares the Cubase-style tool row shared by the clip lanes
([clips](clips.md#edit-tools)) and the piano roll ([piano-roll](piano-roll.md#edit-tools)):

```cpp
enum class EditTool { Select, Range, Split, Glue, Erase, Mute, Draw };
```

plus `kAllEditTools` (an `std::array<EditTool, 7>` in that order), `editToolKeyDigit(tool)` and
`editToolName(tool)`. It is deliberately JUCE-free — gesture routing in both editors and the
strip's button wiring all switch on it, and `editToolForKeyChar(int keyChar)` is what
`TimelinePanelComponent::keyPressed()` consults for the number-key mapping, so tool switching is
testable with no UI at all.

## One active tool, owned by the panel

The clip lanes and the piano roll share the same lanes rect and only one is ever visible, so a tool
row that changed meaning depending on which editor happened to be showing would be a trap.

`TimelinePanelComponent::setActiveTool(EditTool)` pushes the tool into **both**
`TimelineClipLaneArea::setActiveTool` and `PianoRollComponent::setActiveTool` unconditionally, and
lights the matching strip button. Strip buttons are set with `dontSendNotification` explicitly
rather than via the radio group, since this method is also reached from a number key or from a test
— no button was necessarily clicked. Number keys and clicking a button are the only two ways a user
reaches it.

## The "tool selected" hint

When the tool actually changes, `setActiveTool` calls `announceTool`, which sends a short line such as
`Range tool (2)` through `TimelinePanelComponent::onToolHint`; `MainComponent` wires that to
`StatusBarComponent::showMessage`, so it fades in and out like every status message (a plain fade under Reduce
Motion, gone after the chosen duration). The key text is the live binding (`shortcutHintFor`), so a rebound tool quotes its new
key. A click, a number key and a draw-shape pick take the same path and give the same line. Picking the tool that is
already active, the panel's construction and a restore say nothing. The Settings switch **Timeline: show the tool name
in the status bar when a tool is picked** (key `timelineToolHint`, default on, read at use time) turns it off.
**Timeline: tool hint duration** (key `timelineToolHintDuration`, also read at use time) sets how long it stays:
Short (0.8 s), Normal (1.2 s, the default) or Long (2.5 s); the choices are in `UI/Timeline/ToolHintDuration.h`.
Other status messages keep their 2.5 s.

Switching tools **cancels** whatever gesture or preview is already in flight in either editor
rather than trying to reinterpret it under the new tool: a half-finished drag has no meaning under
a different tool.

## Numbering

Numbering follows Cubase, so the muscle memory transfers: **1** Select, **2** Range, **3** Split,
**4** Glue, **5** Erase, **7** Mute, **8** Draw.

**6** (Zoom) and **9** (Play/Scrub) are Cubase tools this app does not ship, and the gaps are
reserved **on purpose**: `editToolForKeyChar` returns `std::nullopt` for them rather than clamping
to a shipped tool, so `TimelinePanelComponent::keyPressed()` leaves those two digits unconsumed and
whatever they mean elsewhere is untouched. Shipping one later costs no rebind — the digit is already
reserved for exactly that tool, which is how **Range** took its **2** without moving any other key.
The enumerator order is the strip's order and indexes per-tool arrays; nothing persists it, so
inserting `Range` after `Select` renumbered nothing on disk.

**The piano roll takes Range as Select.** A range is a beat span across tracks and the roll edits
one clip, so `PianoRollComponent::setActiveTool` maps `Range` to `Select` (its `getActiveTool()`
then reports `Select` while the panel's says `Range`) — opening a clip with Range active leaves its
notes editable rather than silently inert. What Range does in the lanes is in
[clips](clips.md#range-tool).

## Rebinding

**All seven tool digits are rebindable**, unlike the reserved 6/9 gaps above, which are not
bindings at all. Each digit is a `ShortcutManager` action (`timelineToolSelect`,
`timelineToolSplit`, …, Timeline category) resolved directly by
`TimelinePanelComponent::keyPressed()` — a *surface* action, never dispatched through
`ApplicationCommandManager`.

So with a manager installed, an unbound tool digit has no key at all, and a rebind takes effect
immediately with no risk of colliding with the Ctrl+Shift+digit grid-set commands
([view](view.md#keyboard-zoom-and-grid-commands)): the two live in the same category, but modifier
equality is exact, so a bare digit can never match a Ctrl+Shift one. Only a build with NO manager
installed — headless tests, an embedding with no settings store — falls back to the hardcoded
digits above via `editToolForKeyChar`. See
[`shortcuts.md`](../control/shortcuts.md#command-vs-surface-actions) for the full command-vs-surface split
and the tripwire test that guards it.

The piano roll deliberately does not handle the digits at all: that binding belongs to the panel,
so the roll and the panel can never disagree about which tool is active.

## The strip

Seven `juce::DrawableButton`s (`ImageOnButtonBackground`), built unconditionally in
`TimelinePanelComponent`'s constructor — a headless build simply has no icon to draw in them, and
`getToolButton(tool)` is never null once the panel exists. One shared radio group id means clicking
one un-toggles the rest, and each carries a tooltip with the digit (`"Split (3)"`, from
`editToolName(tool) + " (" + editToolKeyDigit(tool) + ")"`). `kEditToolButtonWidth` is 28 px.

Laid out left-to-right in `kAllEditTools` order (1, 2, 3, 4, 5, 7, 8) immediately left of the snap
combo and toggle in the transport bar: both are "how the next edit behaves" chrome, so they read as
one group without pushing the transport controls off their left-aligned home. While Draw is the active
tool, the Draw shape buttons slide out between the Draw button and the follow-playhead toggle
([automation](automation.md#draw-shapes-and-the-lane-range)).

`applyToolStripTheme()` (constructor plus `lookAndFeelChanged()`) re-applies each icon from
`AppLookAndFeel::getIcon`. The active-tool highlight is a **background**, not a different icon tint: the look-and-feel's
`drawButtonBackground` paints the lit fill (the button-on colour, the theme accent) at paint time, so it follows the theme
with no per-button colour to refresh — the glyph reads the same lit or not; see
[`layout/icons.md`](../layout/icons.md). Null-guarded on both a headless LnF and a headless icon
library.
The Draw button is the exception that paints its own glyph (the current shape's icon in the theme's primary ink, or the best-contrasting theme ink while lit, then the shared [menu notch](#the-side-menu-notch)). Its background is the same `drawButtonBackground` call (button / button-on colours) the other
tool buttons go through, so its lit and unlit fills equal theirs in every built-in theme. (It used to fill from
`colors.toolActive`, a literal the built-in themes do not override, which is why it stayed blue after a theme switch.)

## The Sizing field

`ClipSizingButton` (`Source/UI/Timeline/ClipSizingButton.h`), right of the tool buttons: a `ToolbarButton` (Edit group,
`ToolbarButtonLayout::Inline`) like Add Track and Snap, so it has their chip, caption, hover tween and focus ring. Its
icon is the mode: `Icon::ClipSizingTrim` (a clip edge cutting a note, the part past it faded), `ClipSizingCarry` (one
arrow over the notes and the edge: they travel together) and `ClipSizingStretch` (a spring pulled between two edges),
the way Cubase badges its sizing modes on the selection tool. With "Show button labels" on (`setToolbarLabelsShown`) the
caption is the short mode name ("Trim", "Carry", "Stretch"); off, the button is the chip alone. Either way its width is
`getFixedWidth()`: the widest caption's width (just the chip with labels off), so choosing a mode never resizes it or moves its
neighbours. The icon is the state: the chip is the same in every mode (it is never lit), so Trim never looks switched off. A small notch in the chip's lower-right corner marks the menu ([the notch](#the-side-menu-notch)); it never touches the glyph, which keeps its full size and centred place, and it is the same with labels off.
A click (or Enter while it has focus; Space stays transport play/stop), a right-click, a press in the corner notch or a press held for 400 ms opens a menu (the last three never change the mode) of the three modes, each its full name and one short
clause on what it does to the clip ("Stretch to fit: notes and audio scale"), and a closing tip about Option. The menu is as wide as its longest row,
so every row stays short: `TimelineClipSizingFieldTest.TheMenuStaysNarrowAndTheModesKeepTheirFullNames` caps each row
at 40 characters and the widest at 340 px, measured with `getIdealPopupMenuItemSize` as JUCE sizes the menu. The Select
key pressed again while Select is the tool steps Trim -> Carry contents -> Stretch to fit -> Trim, as in Cubase; it
follows a rebind of `timelineToolSelect`. The choice is the user setting `timelineClipSizingMode` and is pushed into the
clip lanes ([clips](clips.md#edge-sizing)). Like the snap toggle it is a Tab stop that a click never focuses; its
screen-reader title is "Clip sizing" and its description the full mode name (VoiceOver reads "Clip sizing, Carry contents"),
and its tooltip (the only name with labels off) starts "Clip sizing: <full mode name>", explains Option and ends with the Select key that steps it (`(1)` by default,
`setStepKeyHint`). Test mode reads `sizingMode`, `glyph`, `caption` and `fieldWidth` from its 1x1 child `timelineClipSizingState` (scenario
`clip-sizing-field.yaml`); `ThemeSweepGlyphs` checks the icons in every theme.

Both bars are built of `ToolbarButton`s: `TimelineTopBarRingTests` walks the Timeline transport row and the
Mixer toolbar and fails on any visible `juce::TextButton` outside a short allow-list of controls that are not toolbar
buttons. The follow-playhead button and the edit tools are icon-only `DrawableButton`s with their own painting (the
follow button's right-click mode menu, the tools' lit fill), left as they are.

## Range menu

Right-clicking inside a Range tool selection opens its menu: **Split at range edges**, **Delete range**, **Delete range and close gap**, **Make section** (Shift+Cmd+J, `timelineMakeSection`; see [sections](sections.md)) and **Render to audio track** (Shift+Cmd+R, `timelineRenderToAudioTrack`, rebindable; greyed with "(no mixer channel)" in its text when no covered track reaches a mixer channel). The render is described in [`render-to-audio.md`](render-to-audio.md).

## Tool cursors

`Source/UI/Timeline/ToolCursors.h`'s `makeToolCursor(EditTool, const juce::Drawable*)` renders the
SAME already-tinted `Icon::Tool*` drawable the strip button paints into a 24×24 `juce::Image` and
wraps it in a `juce::MouseCursor`, so the cursor can never drift out of sync with whatever theme is
active — there is no separate cursor-only asset or tint step to go stale.

Hotspots are not uniform. **Select** hotspots at the arrow's tip `(4, 2)` and **Draw** at the
pencil's tip `(3, 21)`, because both icons have an obvious off-centre working point, the way every
DAW places a click point there. **Range/Split/Glue/Erase/Mute** hotspot at the icon's geometric
centre `(12, 12)`: a scissors' cut happens where the blades cross, a range starts, and glue, erase
and mute act, at whatever is directly under the pointer, so there is no other candidate point.

Headless-safe by construction: a null icon (asset library not linked in) falls back to a stock
cursor per tool — `NormalCursor` for Select, `IBeamCursor` for Range (a span select, like selecting
text), `CrosshairCursor` for Draw and for the remaining four,
since no single stock cursor reads as "split" or "mute" and the crosshair at least telegraphs "a
non-Select tool is active".

Both `TimelineClipLaneArea` and `PianoRollComponent` cache one cursor per tool
(`rebuildToolCursors()`), rebuilt only on a theme change — never per mouse-move, since building one
renders an icon into an `Image`.

Under Draw the piano roll's velocity strip shows that same pen cursor over its own area, because a child
does not inherit its parent's cursor.

The automation lane block follows the clip lanes for the tools that act on a lane: Draw (the pen), Range (the
range cursor) and Erase (the eraser, which deletes points). Every lane editor (`AutomationLaneEditor::getMouseCursor()`)
and every modulator amount band (`ModulatorBand::getMouseCursor()`, which takes the press itself while the
modulator has no amount lane) show it over their own area, built lazily from the themed icon by
`LaneToolCursors` (`UI/Timeline/AutomationLanes/LaneToolCursors.h`) and dropped on a theme change. Select keeps
the arrow, and Split, Glue and Mute keep it too since they do nothing on a lane. The lane header and the modulator row
header are not tool surfaces and keep their own cursors. A new tool or lane surface is one more row in
`AutomationLanesCursorTest` (the guard for this gap).

Under Draw with a periodic shape (Sine, Triangle, Saw, Square) the pointer over the drawing area carries that
shape's own icon (`drawShapeIconPath`, the same glyph as the Draw button and the flyout rows) instead of the pen; Free
and Line keep the pen. `LaneToolCursors::get(owner, tool, shape)` keys the cursor by tool and shape, builds it through
`registerToolCursor` (the one place a tool cursor is made, so test mode can draw it) and puts the hot spot on the point
where the stroke starts, so the first drawn point lands under the pointer. The shape window's curve
(`CurveEditorComponent::getMouseCursor()`) uses the same helper, so both surfaces share one implementation and re-tint
on a theme change (`lookAndFeelChanged` invalidates). A change of shape calls `updateMouseCursor()` at once, no mouse
move needed. Test mode reports it as `cursor: "tool:sine"` (the lane's state probe and `curveEditorCursor` inside the
shape window's curve). Tests: `Tests/UI/Timeline/AutomationLanes/DrawShapeCursorTests.cpp`.

Tests: `Tests/UI/Timeline/TimelinePanel/TimelinePanelToolStripTests.cpp`.

## The side menu notch

An icon button with a side menu (the Clip sizing chip, the Snap mode picker, the Draw pen and the transport bar's metronome, [transport](transport.md#metronome-and-count-in)) paints the shared notch from `Source/UI/Chrome/ToolbarButton/SideMenuMark.h`: a right triangle in the lower-right corner, `kSideMenuNotchLeg` (12 px) a leg, painted under the button's border and clipped inside it (the pen's outline, a Rich chip's 1 px ring; `SideMenuMarked`, `SideMenuNotchBorder` in `SideMenuMarkSweepTests.cpp`), following the chip's press squash. Its ink is the theme token `menuNotch` (`sideMenuNotchInk(theme)`), the same at rest, hovered, pressed and lit, so lighting a chip never changes it. The notch's two legs lie on the chip's edge, so the colour beside them is the toolbar: the token is set against the toolbar first, a mid ink agreed on the design board, a step softer than the lightest theme ink on the dark themes and a dark ink on Daylight, 4.5:1 or more against both bar colours and the hover ground. Earlier inks were tones of the chip pushed away from it (FRO2370 pushed a lit notch toward the lit glyph's ink); on a bright lit chip that put a dark notch next to the dark bar, so the chip read as having a cut corner (FRO2501). Against a bright lit chip (the accent) the light notch is a hue step more than a light step (about 1.4:1 on Obsidian's cyan): no single colour reaches 3:1 against both the lit chip and the dark bar in Warm, so the toolbar side, where the shape was being lost, wins. `SideMenuMarkSweepTests` (`SideMenuNotchInkSweep`) paints all three controls on both bar colours, lit and unlit, rest, hover and pressed, in every theme at Soft and Rich depth, and holds at least 85% of the notch's painted points to 4.5:1 against the toolbar outside both legs and 1.25:1 against the chip beside it; a second test checks the notch is the token at 12 px on all three in every state; `ToolbarLitInkSweepTests` checks the token against both bar colours, the hover ground and every group's unlit (3:1) and lit chip, and that a theme file without it takes `textPrimary` mixed 10% toward `bg0`. The notch dims with a disabled button. It sits outside the glyph's box, so the glyph stays centred.

The menu opens through one `SideMenuGesture` that the button owns and forwards `mouseDown` / `mouseDrag` / `mouseUp` / `mouseExit` to: a right-click or a left press in the corner (`kSideMenuCornerSize`, 12 px, `isInSideMenuCorner`; on a chip under 26 px it stops short of the chip's centre) opens it at once and picks nothing; a left press held `kHoldMs` (400 ms) opens it and swallows the release (the pen's owner can pick the flyout row the release ends on); a drag past 4 px or leaving the button cancels the hold. Tests stand in for the timer with `holdElapsedForTest()`. The metronome is the one button that keeps right-clicks from its gesture: the transport buttons share one context menu (MIDI Learn, Ask, and for the metronome Metronome Options...), so a right-click there opens that menu only, never the options popover as well.

`SideMenuMarkSweepTests` lists every control in `Source/` that paints a menu mark: an icon button with a side menu is adopted (and driven through right-click, corner and hold), anything else is an `exempt: <reason>` entry (a text dropdown with a combo chevron is not an icon chip). A new control that paints a mark and is in neither list fails the test by name.
