# Application Chrome

The app's frame — toolbar strip, library sidebar, AI panel, status bar, the timeline and mixer
docks, and the mod-matrix overlay — is carved out of `MainComponent::resized()`, the single
canonical layout method:

```
+--------------------------------------------+  <- toolbar strip  (Metrics::toolbarHeight = 44 px)
|  [Lib] [Save][Load]...        [AI][Panel]  |
+----------+---------------------+-----------+
|  Library |    Graph canvas     | AI panel  |  <- library sidebar (Metrics::librarySidebarWidth = 200 px,
| (200 px) |                     | (300 px)  |     or 0 when hidden)
|          +---------------------+           |  <- bottom panel (timeline / mixer), and the mixer's
|          |    Bottom panel     |           |     Own panel; both stop at the AI panel
+----------+---------------------+-----------+
|  [Patch Name]  CPU  RT  Voices             |  <- status bar (Metrics::statusBarHeight = 24 px)
+--------------------------------------------+
```

The AI panel (`Metrics::aiPanelWidth` = 300 px) runs from the toolbar to the status bar and is outermost on
the right; the [Undo History](undo-history.md), when open, is the same height just left of it. Both are carved
right after the status bar, then the mixer's Own panel, the bottom panel, the library and the canvas, so the
Library reaches down to the mixer or bottom panel only. Each side panel draws a 1 px `panelEdgeColour` edge
where it meets the canvas, and one along its top where it meets the toolbar.

Every dimension above is a `Metrics` field; the full table, including which fields a user theme may
override, is in [theming](theming.md#metrics).

**The three dockable panels are carved at their open fraction times their full size**, not at a
binary read of a visible/hidden flag. "Or 0 when hidden" is the fraction resting at 0, and any value
between is a frame of the panel's slide. That is what makes this method safe to call at any moment —
a window resize, a theme change or a timeline height drag *during* a slide re-derives the same
proportions — and it is the whole animation mechanism: a toggle moves the fraction and calls back in
here. See [animation](animation.md#panelslide).

## Toolbar

`ToolbarComponent::layoutButtons(bounds)` runs a single `juce::FlexBox` (row, align-center):

- Left group: Library, New, Save, Load, Settings, Feedback, Undo, Redo
- Flex spacer (`withFlex(1.0f)`) filling the gap
- Right group: Search, ToggleAiPanel, ToggleBottomPanel, ToggleTheme

Auto Arrange, Minimap and Matrix are not here: they sit on the [canvas toolbar](#canvas-toolbar).

`paint()` fills the toolbar background with `theme.colors.bg0` via a
`dynamic_cast<AppLookAndFeel*>`; a null cast (headless tests, non-themed context) falls back to the
hardcoded colour `0xff0B0D10`.

**Narrow mode** fires when `bounds.getWidth() <= Metrics::minWindowWidth` (480 px): every button's
`prefWidth` becomes 32 (icon-only). In wide mode each button has a labelled preferred width —
Library 96, New 88, Save 112, Load 116, Settings 96, Undo 72, Redo 72, Search 88, ToggleAiPanel 92, ToggleBottomPanel 100,
ToggleTheme 110. Feedback sits in the same sub-group as Settings (`groupOf()` returns the same id
for both, so no separator is drawn between them; its tooltip and Cmd-hold key-cap name Cmd+Shift+F, `openFeedback`) and is 84 px wide, enough for its "Feedback" caption
at full size. **Search** opens the [command palette](command-palette.md): a magnifier (`Icon::ToolbarSearch`, view
group, the handle nudges out on hover) captioned "Search", a sub-group of its own at the start of the right section; its
tooltip reads "Search everything (type + to add)" with the `openCommandPalette` key (Cmd+K), which its Cmd-hold
key-cap shows too. Pressed while the palette is open, it closes it.

**Sub-group visual grouping.** `ToolbarComponent`'s local `groupOf(slot)` helper maps each `Slot`
to its sub-group, `layoutButtons()` inserts a 12 px spacer `FlexItem` at every sub-group boundary
within the left and right loops, and `paint()` draws a 1 px border-token hairline at the midpoint of
each intra-section sub-group gap, using the buttons' own post-layout bounds and guarded on non-null
plus `isVisible()`. The left/right section boundary is excluded — that is the existing flex spacer.
It no-ops when the `LookAndFeel` is not the themed `AppLookAndFeel`.

**Toggle state.** `applyToolbarIcons()` and `MainComponent::setLibraryVisible()` both call
`setToggleState(..., juce::dontSendNotification)` on their panel-toggle button (Library, Minimap,
Matrix, AiPanel, Panel) so the button's toggle state always matches panel visibility. Always
`dontSendNotification`, never `setClickingTogglesState`, so a button's own `onClick` never
double-fires.

### Toolbar buttons

Every button is a `synth::ui::ToolbarButton` (`Source/UI/Chrome/ToolbarButton/`), a
`juce::DrawableButton` subclass that never uses DrawableButton's image children: it carries the
state and `AppLookAndFeel::drawToolbarButton` (`AppLookAndFeelToolbarButton.cpp`) paints it. The
other `DrawableButton`s in the app (the mixer's icon buttons, detach buttons) keep
`drawDrawableButton`, unchanged.

- **Groups and colours.** `applyToolbarIcons()` gives each button its icon and colour group
  (`ToolbarButton::setIcon(icon, group)`; `toolbarGroupHue()` resolves the token): **file** (New,
  Save, Load) `hueGreen`; **edit** (Undo, Redo, Auto Arrange) `hueAmber`; **view** (Library, Search,
  Minimap, Matrix, Panel) `accent`; **AI** `hueRose`; **housekeeping** (Settings, Light mode)
  `hueViolet`; **Feedback** sits beside Settings but has its own group, `hueGreen`.
- **Chip.** The icon sits on a 30 x 24 chip, radius 7, 4 px from the top of the button: the group
  colour at 16 percent at rest and 26 percent on hover (10 and 16 percent on a light theme, any
  theme with `isDark` false). A lit toggle fills the chip solid with the colour (`toolbarLitFill`: the group colour; for Edit the theme's `hueAmberFill`, a clear amber on Daylight). In narrow mode
  (no caption) the chip is centred vertically in the button.
- **Glyph.** 19 px, drawn from the icon's 24-unit SVG grid in four colour roles (see
  [icons](icons.md#multi-role-icons)). On a lit chip the roles invert (colour turns the best-contrast theme ink, `toolbarLitInk`; paper turns the shade between that ink and the chip fill that holds the most contrast against both, `toolbarLitDetail`, so the Snap magnet's pole tips keep their edge; soft turns ink at 40 percent; ink takes the chip fill), cross-fading with the chip.
  Hide/Show panel has its own glyph (`Icon::TogglePanel`). Save is the exception: a floppy in its
  own fixed colours (black body, silver shutter, white label with a tiny "Agent / Synth" in outlines
  that only reads at large sizes), identical on every theme. Feedback is a speech bubble (paper) with
  group-colour lines inside a group-colour ring over a soft tint of it.
- **Centred glyph.** The glyph's ink is centred on its chip (within 1 px in x and y), lit and unlit, in every theme and
  layout: each icon's art is drawn centred in its 24-unit grid, and while the keyboard ring shows, a lit chip steps in
  from it evenly on both sides (`focusSteppedFill` trims the side the ring does not reach too), so the fill stays
  centred on the glyph. `ToolbarButtonTest.EveryGlyphInAToolbarChipIsCentredOnTheChipLitAndUnlitInEveryTheme` (`ToolbarLitInkSweepTests.cpp`) holds every chip glyph to it; its exception list (art that is
  deliberately off-centre, with the reason) is empty and only shrinks.
- **Caption.** Inter semi-bold 10.5 px (`AppLookAndFeel::uiSemiBoldFont`), 2 px under the chip:
  `textMuted` at rest, `textPrimary` on hover, press and when lit, `textDisabled` when disabled.
  Captions are never coloured.
- **Ground.** Nothing at rest, `surfaceHi` at 60 percent on hover and 85 percent pressed (radius
  `pillRadius`).
- **Body box.** The ground, a lit inline button's pill and the focus ring share one rounded box (the bounds less 1 px,
  at `pillRadius`; a captioned inline button takes a radius inside its chip's, so its chip's left corners are not cut), and everything the button paints is clipped to it, so no chip corner, glow or pill shows outside the
  ring. `ToolbarFocusRingBoxTests` holds every layout, state, theme and depth to it.
- **Disabled.** No chip; the glyph at 40 percent.
- **Motion.** Hover, press and lit each ease (see
  [animation](animation.md#what-moves-and-how)); on hover the glyph lifts 1 px and does
  one small per-icon motion (Undo and Redo swing their arrow about its elbow and bounce past the
  swing before settling). Under Reduce Motion nothing moves; only the colours change.
- **The AI button's loop.** Its glyph is a patch cable with a spark at the plug, and instead of a
  hover motion a pulse runs along the cable and the spark blooms, 2.8 s a cycle, while the assistant
  is working (`AIChatComponent::onWaitingChanged` drives `toggleAiPanelButton.setBusy`) and while the
  button is hovered ([icons](icons.md#the-ai-button)). While busy the button's AX description and help
  text read "Assistant is working"; nothing repaints when it is idle, and Reduce Motion keeps it
  still.

The art is rebuilt from the icon library's untinted originals on every `setIcon`/`refreshArt` (and
on a look-and-feel change), so a theme switch re-colours the whole bar with no accumulated tint. A button given
its icon before it has a parent (in a constructor) first resolves the default look and feel, so it also rebuilds its
art when it enters the hierarchy or is shown under a different look and feel (`MixerIconButton` does the same);
hosts never need their own refresh call. The app re-skins its one look and feel in place, so the art also remembers
the theme colours it was built from: a button that was out of the window during a switch (the Mixer bar before the
Mixer first shows) finds them changed when it enters, shows or paints, and rebuilds then. Guard:
`ToolbarButtonTest.AnInPlaceReskinTheButtonDidNotHearStillRecoloursItsGlyph`.
`applyToolbarIcons()` runs once at the end of `initialiseCommon()`, after every theme switch via
`changeListenerCallback`, and from `MainComponent::resized()` only when the narrow mode actually
flips (which changes the captions):

```cpp
bool prevNarrow = toolbarNarrowMode_;
toolbar.layoutButtons(toolbarBounds);       // updates toolbar.isNarrowMode()
toolbarNarrowMode_ = toolbar.isNarrowMode();
if (toolbarNarrowMode_ != prevNarrow)
    applyToolbarIcons();                    // rebuild only on mode flip
```

Tests: `Tests/UI/Chrome/ToolbarButton/ToolbarButtonPaintTests.cpp` (group colours on a dark and
the Daylight theme, lit, disabled, captions, theme switch, body/part split, the Feedback slot) and
`ToolbarButtonMotionTests.cpp` (hover, press and Reduce Motion through real mouse events) and
`ToolbarAiSparkTests.cpp` (the AI icon at rest, the keyframes, busy, hover and Reduce Motion).

### Toolbar keyboard access

The toolbar is one Tab stop (the "toolbar" focus region) with a roving ring inside it. The buttons stay
direct children of `MainComponent`, but `ToolbarComponent::setButtons` turns off their own keyboard focus,
so the toolbar is the only thing that holds focus and the ring is the only focus indicator.

| Key | Action |
|---|---|
| Left / Right | Move the ring to the previous / next button. Hidden and disabled buttons are skipped (Undo and Redo while there is nothing to undo); Left on the first goes to the last and Right on the last to the first ([bars](../development/accessibility.md#arrows-go-round-in-a-bar)) |
| Home / End | First / last button |
| Space / Return | Press the ringed button (its `onClick`) |
| Down / Escape | Leave the toolbar: focus goes to the view in the main area (`ToolbarComponent::onLeave`). An armed MIDI Learn keeps Escape |

Only plain keys are handled; any modified chord bubbles up to the app shortcuts. The ring starts on the
first button and afterwards returns to the last one used when the region regains focus. If the ringed
button stops being navigable (Undo after its last step), the ring passes to the nearest navigable
neighbour rather than jumping back to the start.

The focused button wears `paintFocusRing` (the solid accent ring), drawn by the toolbar in the margin
around the button, since the buttons are siblings that paint above the strip. A button spans the strip's full
height, so above and below it the ring is kept inside the strip (drawn past it, its top and bottom were clipped off);
`ToolbarKeyboardTest.TheRingShowsAllFourSidesOnEveryButton` holds every slot to all four sides. The region outline on the
strip stays as before.

**Names.** `MainComponent::applyToolbarLabels` gives every button (the canvas toolbar's too) a screen-reader title and,
unless the toolbar is in narrow mode or Show button labels is off, the same visible text. A toggle's title is the action a press does ("Hide
Library" / "Show Library", likewise Minimap, Matrix, AI and Panel; "Light Mode" / "Dark Mode"), in both
widths, because these buttons expose no checked state to a screen reader. The toolbar's accessibility value is the name of the ringed button, so Left/Right announce it.
Tooltips name each button's shortcut where it has one.

### Show button labels

The Preferences switch **Show button labels** (Panels & Windows; `showToolbarLabels` in the user settings, on by
default; `Source/UI/Chrome/CanvasToolbar/ToolbarLabelsPreference.h`) takes the caption off every top-bar button and
every [canvas toolbar](#canvas-toolbar) button, leaving the icon chip. It also covers the Timeline panel's Add Track
and Snap buttons and the Mixer panel's Inserts, Sends, EQ, Reset Meters and Add Bus buttons
([inline buttons](#inline-buttons)). `applyToolbarLabels(iconOnly)` ORs it with the
narrow-width answer, so a narrow window is icon-only whatever the switch says, and a settings write
(`MainComponent::changeListenerCallback`) re-applies the labels at once through `applyToolbarLabelPreference()`,
which does work only when the value flipped. Titles and tooltips (with the key) are unchanged in both modes, so a
screen reader and a hover still name each button. Tests: `Tests/UI/Chrome/CanvasToolbarTests.cpp`,
`PreferencesSettingsTabToolbarLabelsTests.cpp`.

### Inline buttons

The Timeline and Mixer toolbars have no room for a caption under the chip, so their buttons are `ToolbarButton`s in an
inline layout. The buttons of the bar above the timeline, the Mixer's bar and the curve windows' grid rows also wear the
[neutral look](#neutral-chips), which has its own sizes and colours; the rest of this section is the group-coloured one
(Add Track, Tempo, the canvas strip). Layouts (`ToolbarButtonLayout`, `toolbarChipSpec()`): the chip, then the caption to its right, in one row, so
no bar grows. The chip is the top bar's 30 x 24 with a 19 px glyph (`Inline`: the Timeline's Add Track
strip) or a 24 x 20 chip with a 15 px glyph (`InlineCompact`). Every inline chip, captioned or not, stands in a button `kChipRingPad` (11 px) larger than it both ways, so its focus ring has permanent room (`kChipRingRoom` 4.5 px plus the ring's 1 px inset on every side) and a lit chip's fill is the same box focused after a click, focused by key and unfocused. The look-and-feel paints them
with the same chip, glyph roles, hover, press and lit tweens as the top bar; a lit toggle with a caption also sits on a
faint pill of its group colour. A captioned inline button's pill and hover ground are exactly as tall as its chip, with the
chip's corners, from the chip to the end of the caption (`toolbarBackdrop`); only its focus ring takes the body box, with corners no rounder than the chip's. `ToolbarButton::setLabel(name, captionShown)` sets the screen-reader title (always the
full name) and the caption (the name, or empty when labels are off); `getPreferredWidth()` is the width the caption
needs, and `setContentCentred(true)` (Add Track) centres chip and caption in a wider button.

| Button | Glyph (`Icon`) | Look | Lit |
|---|---|---|---|
| Timeline "Add Track" | `ToolbarAddTrack` | amber | no |
| Timeline "Snap" | `ToolbarSnap` | neutral | while snapping is on |
| Mixer "Inserts" / "Sends" / "EQ" | `MixerInserts` / `MixerSends` / `MixerEq` | neutral | while the section is shown |
| Mixer "Reset Meters" | `MixerResetMeters` | neutral | no |
| Mixer "Add Bus" | `MixerAddBus` | neutral | no |

The glyphs are multi-role SVGs ([icons](icons.md#multi-role-icons)). `MainComponent::applyToolbarLabels` pushes the
preference to `TimelinePanelComponent::setToolbarLabelsShown` and `MixerPanelComponent::setToolbarLabelsShown`; the
mixer is one panel in the dock, the Own panel and a detached window, so all three follow. Narrow mode does not touch
them. With labels off the tooltip still names the button ("Add Track: ...", "Snap on/off (J)"). Tests:
`Tests/UI/Chrome/ToolbarButton/ToolbarButtonPaintTests.cpp`, `TimelinePanelResizeTests.cpp`,
`MixerSectionPanelTests.cpp`.

### Neutral chips

`ToolbarButton::setLook(ToolbarButtonLook::Neutral)` is the look of the bar above the timeline and its siblings: the
Mixer's bar, the audio clip editor's selection strip, the Snap button and picker of the curve windows, the side-pane toggles and the Dock back buttons. The main
toolbar keeps its group colours. State and metrics are in `ToolbarButtonNeutral.cpp`, the painter is
`AppLookAndFeelNeutralButton.cpp`.

- **One chip** holds glyph and caption (`neutralChipSpec`): 24 px high with 7 px corners, 28 px wide with no caption
  (`Inline`), or 20 px high, 6 px corners and 24 px wide (`InlineCompact`, the Mixer's bar). Icons draw at 18 px (14
  compact), which keeps their ink under 15 px. A button may be taller than its chip; the chip sits in the middle.
- **Spacing**: 4 px between two chips of a group, 12 px between groups.
- **Narrow**: the timeline's bar drops its captions, with the same slide, when it has no room for every control with
  them (`TimelinePanelComponent::barCaptionsFit`), then narrows the snap value's field (never below what its longest
  value needs), then [folds controls into a More button](../timeline/transport.md#a-narrow-bar-folds): none is ever cut
  or out of reach.
- **Colours**: the ground is the theme's text colour at 10% (9% on a light theme), hovered 19% (17%), pressed 26%
  (24%). Lit is the accent with the ink that reads best on it (`bestInkOn`), whatever the button's group; hovering a lit
  chip leans its fill towards that ink. Only Record has a lit colour of its own (`setLitColour`).
- **The focus ring runs inside the chip**, along its edge, and a lit fill steps in from it (`focusSteppedFill`), so
  nothing is ever painted outside the chip. A [key ring](../development/accessibility.md#key-rings) marks the button
  (`KeyRingStop`) and the button draws the ring.
- **Motion**: colours only, no lift or squash. Hover 110 ms in, 90 ms out; press 80 ms; lit 160 ms in, 110 ms out; the
  ring fades like a hover. Turning Show button labels off or on slides each chip's width over 160 ms while the caption
  fades (`getEasedWidth`, `onWidthChanged`); under Reduce Motion the width changes at once and only the colours fade.
- **A joined strip** (the [edit tools](../timeline/edit-tools.md#the-tool-strip)) sets `setStripCell` on its buttons and
  paints the ground and dividers itself.
- **Own glyphs**: a button whose glyph is a `Path` (play, record, the side-pane window, the Draw pen's shape) overrides
  `paintsOwnGlyph` and `paintOwnGlyph`.

Tests: `TimelineBarPaintTests.cpp` (every control and its ring inside the bar, sizes, gaps, the strip), the mixer's in
`MixerTopBarRingTests.cpp`.

### Snap mode picker

`SnapModeButton` (`Source/UI/Chrome/ToolbarButton/SnapModeButton.h`) sits immediately right of the Snap button in the
modulation curve window (`modCurveSnapMode`) and the Filter shape editor's grid row (`shapeSnapMode`). It is a
menu button in the Sizing field's pattern: an icon-only [neutral](#neutral-chips) chip whose glyph is the mode
(`Icon::SnapModeBoth`, `SnapModeTime` with vertical lines, `SnapModeLevel` with horizontal lines), the corner notch that
marks a menu (`paintToolbarMenuNotch`, the 12 px side-menu notch shared with `ClipSizingButton`, in the theme's `menuNotch` ink, set against the toolbar, no chevron), never lit. A click, a right-click, a press in the corner or a held press, or Enter while
it has focus, opens a menu of **Time and level** (the default), **Time only** and **Level only** with the current one
ticked. The mode (`SnapMode`, `SnapMode.h`; `snapsTime` / `snapsLevel`) sets `CurveGrid::snapX` / `snapY` for drags and
keys: Time only leaves the level completely free, Level only the time. The Snap button stays the on/off switch (J flips
only it and keeps the mode); the picker works while Snap is off and is disabled only when Snap is (the shape editor with
Grid and Level both Off). Tab order: Snap, then the picker. Screen reader: "Snap mode", described by the mode name. The
mode is a user setting: the curve window saves it under `modCurveSnapMode`, the shape editor per kind under
`shapeWindowSnapMode_<kind>`; a missing or unknown value reads as Time and level. The timeline's Snap has no picker.
Tests: `SnapModeTests.cpp`, `ShapeWindowSnapModeTests.cpp`, `ModCurveBoxTests.cpp`.

## Canvas toolbar

Add, Auto Arrange, Minimap and Matrix live in `synth::ui::CanvasToolbar` (`Source/UI/Chrome/CanvasToolbar/`), a strip on
the canvas's own top row, wherever the canvas is. **Add** is the first button (the Timeline's new-track icon, amber): it
opens the [Add list](../timeline/add-track.md#the-add-list) with module groups first. It owns the four `ToolbarButton`s (same icons, groups, captions,
tooltips and keys as before; `MainComponent` wires their `onClick`, titles and tooltips in `applyToolbarIcons()`),
is a `MainComponent` child like the canvas, and is laid out by `MainComponent::layoutCanvas()`: the top
`CanvasToolbar::kHeight` (44 px, the top bar's height, so a captioned button gets the same room as on the top bar) of the main area when the
canvas is the main view. In a rectangle so short that 44 px would be over half of it, the strip takes half, so the canvas never vanishes.
**When the canvas is a panel tab there is one header, not two:** the three buttons shrink to caption-less
`ToolbarButtonLayout::InlineStrip` chips (35 px each, names and shortcuts in the tooltips and screen-reader titles) and sit at the right end of the dock's tab
strip, as 35 x 28 px buttons (a 24 x 17 chip and its ring room) filling the 28 px row under the resize handle (`CanvasToolbar::setInStrip`, `stripWidth()`). The dock reserves that end
(`BottomDockComponent::setStripAccessoryWidth`, `getStripAccessoryBounds`: the tabs share what is left) and the canvas takes the
whole tab body. The strip is raised directly above the dock in the child order (`raiseAboveBottomDock`) so the tab strip does not paint over it, and the strip draws no ground or rule of its own there.
Swapping the canvas into the main area gives the captions and the 44 px row back (`applyToolbarLabels`). It is
visible exactly when the canvas is, so it moves with it in a swap and has no animation of its own. Guard:
`MainViewSwapLayoutTest.*` (`Tests/UI/Layout/BottomDockCanvasTabTests.cpp`) walks every main view x dock tab x window size and fails on any overlap between the canvas, its buttons, the tab buttons and the main-view holder. The strip is the
same height with or without captions, so toggling Show button labels never moves the canvas. Buttons are left
aligned, 84 px wide with captions and 32 px without.

The canvas keys reveal a hidden canvas first: Cmd+L, Opt+Cmd+K and Cmd+M call `ensureCanvasShowing()` before acting
(`MainComponentCommandTable.cpp`), and adding a module, plugin or snippet from the Library with a click or Return
does the same (drags land on the canvas, so they already show it). The greyed-out Minimap keeps its
"Needs a taller canvas" tooltip, now only for a canvas under 240x160
([minimap](minimap.md#placement-sizing-and-auto-hide)).

**Keyboard.** The strip is one Tab stop, the "canvasToolbar" focus region (right before Canvas, wherever the canvas is: the main
area or the bottom panel's Canvas tab; open while the strip is visible), with the same roving ring as the top bar: Left/Right/Home/End move across the visible, enabled
buttons (the greyed Minimap is skipped; Left and Right go round at the ends), Space/Return press the ringed one, Down and
Escape go to the canvas, modified chords bubble up. The buttons give
up their own focus, the ring is drawn with `paintFocusRing`, and the strip's accessibility value is the ringed button's
name.

## Minimum window size

`Main.cpp`'s `MainWindow` constructor calls `setResizeLimits(480, 400, 8192, 8192)` — a hard
platform floor on the `DocumentWindow` — before `centreWithSize(1600, 900)`. This stops the window
shrinking below the point where toolbar buttons could clip to zero width.
`Metrics::minWindowWidth` / `minWindowHeight` carry the same values as layout constants, for
`ToolbarComponent`'s narrow threshold and for tests.

## Status bar

`Source/UI/Chrome/StatusBarComponent.h/.cpp` is a 24 px strip at the bottom of `MainComponent`.

- Patch name: left-aligned, padded 6 px from the left edge.
- CPU %: centre section, drawn in `theme.colors.warning` above 80%, otherwise `textMuted`.
- **Round trip**: `RT <n> ms`, immediately after the CPU figure (`x = 236`, 90 px wide),
  `textMuted`. Drawn only while it *fits* before the voice-count slot — a cramped window drops the
  segment rather than overlapping two readings — and only once a first reading has arrived.
- **Transport cluster**: Play, Record, Loop and Metronome buttons (the timeline bar's order), 20 px at a 22 px pitch,
  followed by a 118 px wide `"bar.beat.ticks   BPM"` readout; it rests after the round-trip segment (`x = 332`).
  **The four buttons are visible at every width and whether or not the timeline is open.** When the window narrows,
  the round-trip reading leaves first and the cluster takes its place (`x = 236`), then the readout leaves too;
  `StatusBarComponent::geometryFor()` is the one place that decides, read by layout, paint, tooltips and the
  screen-reader text. Crossing a threshold fades the reading and slides the buttons (160 ms, turning round from where
  they are if it is crossed back); Reduce Motion fades without the slide, Animations Off and an off-screen bar land at
  once, and a resize that stays on one side places things with no motion. Each button is the shared
  `synth::ui::IconButton` (Bare): Play (Stop while playing), Record (filled, in the timeline's record red,
  `UI/Theme/IconGlyphs.h`, while recording, and outlined in it while a recording waits to start), Loop and Metronome
  ([`theming.md`](theming.md#themed-widgets)).
  - **One state.** A click runs the same command as the key, menu and MIDI control (`transportRecord`,
    `transportToggleLoop`, `transportToggleMetronome`), so the record gate and a held display apply. The buttons never
    set their own state: `updateTransportSwitches()` is fed on every 10 Hz tick and right after a command or an undo
    (`MainComponentStatusBarTransport.cpp`), Record and Metronome from the timeline bar's buttons, Loop from the
    transport itself. Switching Loop on while the locators span no range leaves it off and the bar says how to set one.
  - **Right-click** shows the same menu as the timeline's button (MIDI Learn and, on the metronome, its options, whose
    popover then grows from this button); it never presses the button. MIDI-mapped dots and the armed outline show
    here as on the timeline, and the tooltips carry the bound key and the mapping.
  - **Keys.** The bar is the last Tab stop (`statusBar`, [focus-regions](../control/focus-regions.md)): Tab, Shift+Tab,
    Left and Right walk Play, Record, Loop, Metronome and mute; Space or Return presses the focused one. A mouse click
    leaves the keys where they were, so Space after it still plays.
  - **Messages** run left of the buttons when they fit there, else after them, never under them.
- Voice count: right-aligned before the mute button slot. Every sound source counts (Sampler in all modes,
  Oscillator, Wavetable, Pluck, Mallet, Drum Kit, Poly MIDI), and a count holds its peak for about 200 ms
  (`synth::VoiceCountLatch`) so a note shorter than the 5 Hz poll still shows.
- **Messages** (`showMessage`, `showStickyMessage`) replace the readings for about 2.5 s (the tool hint has its own duration) with a cross-fade and move
  none of the other fields. The timeline's tool hint (`Range tool (2)` when a tool is picked, switch in Settings,
  Preferences, Timeline; [edit-tools](../timeline/edit-tools.md#the-tool-selected-hint)) is one of them. The bar answers
  test-mode `getState` at id `statusBar` (`message`).
- `masterMuteButton_` (a bare `IconButton`, a crossed loudspeaker): positioned in `resized()` at `(w-28, 2, 20, h-4)`.
  It is lit in the warning colour while the engine's master is muted, and its tooltip then reads "Unmute master".

**Each reading has its own gated setter**, so a moving CPU figure never repaints on account of an
unchanged latency, or vice versa:

- `update(float cpuPct, int voices, const juce::String& patch)` repaints only when a value changes
  by a visible amount (CPU delta above 0.5%, voice count changed, or patch name changed). It
  contains **zero `writeToLog` calls**.
- `updateRoundTripLatency(double milliseconds, bool available)` diffs the **rendered string**, so a
  latency drifting below the printed resolution costs no repaint at all. It shows
  `AudioEngine::getRecordingLatencySamples()` — input device plus graph plus output device, the
  amount a recorded take is shifted back by (see
  [architecture/app-wiring.md#latency-alignment](../architecture/app-wiring.md#latency-alignment)) —
  fed from the same 5 Hz poll. `available == false`, which is Hosted mode where the host owns both
  ends, draws `RT --` rather than a made-up number.
- `updateTransport(bool playing, const juce::String& positionText, double bpm)` is gated
  independently on `(playing, positionText, bpm)`: it builds `positionText + "   " + bpm (1 dp) + "
  BPM"` and repaints, and calls `transportButton_.setToggleState(playing, dontSendNotification)`,
  only when that diff changes. `positionText` arrives **pre-formatted** by the caller — normally
  `synth::ui::TimelineTransportBar::formatBarBeat(ppq, tsNumerator, tsDenominator)` — because
  `StatusBarComponent` is compiled into `Core`, which cannot depend on `AppUI`; `MainComponent`, in
  `AppUI`, is the one call site that formats. It is fed from `MainComponent::timerCallback`'s 5 Hz
  status-bar sub-tick, using the `PositionSnapshot` already read **unconditionally** every 10 Hz
  tick, before the `timelinePanel.isVisible()` guard — see
  [architecture/app-wiring.md](../architecture/app-wiring.md)'s `timerCallback` inventory. The play/stop button's click is
  wired by `MainComponent` to the same `TransportService::play()` / `stop()` calls
  `TimelineTransportBar`'s button uses; the button never flips its own toggle state
  (`setClickingTogglesState(false)` — the transport is the truth, and `updateTransport()` is the
  only setter).

The status bar polls at 5 Hz, driven by `MainComponent`'s 10 Hz timer through an every-other-tick
guard (`statusBarTickCount_`), and repaints only itself.

**Static format helpers** (headless-testable, no JUCE GUI dependency):

- `formatCpu(float fraction)` — fraction is 0..1; `0.756f` becomes `"75.6%"`
- `formatVoices(int n)` — `0` becomes `"0 voices"`, `1` becomes `"1 voice"`, `8` becomes `"8 voices"`
  The count (`AudioEngine::getDisplayVoiceCount`) sums Poly MIDI voices plus every module implementing `synth::VoiceCountSource` (Sampler Instrument mode, Pluck, Mallet), each reading a count its audio thread published per block. The Sampler, Pluck and Mallet publish notes held (a note fading out after its key came up is not counted); the Drum Kit counts a recorded hit until it ends.
  Only voices that can be heard count (`synth::findHeardVoiceNodes`): the module needs an audio path to Audio Output, through any effects, macro ports, sends, buses and Master. A cable into a CV, Pitch, Gate or sidechain Key input, or a MIDI cable, is not an audio path. A Poly MIDI module counts when its Pitch or Gate cables lead to a module that has one. Only cables decide it: bypass, mute, solo and faders do not change the count. The walk is redone on the first poll after a graph change.
- `formatPatch(const juce::String& s)` — empty or whitespace-only becomes `"Untitled"`
- `formatRoundTrip(double ms, bool available)` — `(12.34, true)` becomes `"RT 12.3 ms"`;
  `(anything, false)` becomes `"RT --"`; negative input clamps to `0.0`

**Tooltips come from the component itself, not from child widgets.** The patch name, CPU,
round-trip and transport-readout segments are painted text, not child components, so there is
nothing for `juce::TooltipWindow` (the single instance `MainComponent` owns — see
[theming](theming.md#themed-widgets)) to hit-test individually. `StatusBarComponent` is instead
itself a `juce::TooltipClient`: `getTooltip()` delegates to
`getTooltipForPosition(juce::Point<int>)`, a pure const helper mapping a LOCAL point to tooltip text
using the exact x-ranges `paint()` draws into (`isRoundTripSegmentVisible()` is shared by both, so
the two can never disagree about whether a segment is on screen).
`juce::TooltipWindow::getTipFor()` checks only the exact component the mouse is over and does not
walk up parents, so hovering the mute or a transport button — real child components,
already `SettableTooltipClient` via `juce::Button` — reaches THEIR OWN tooltip text, and
`getTooltip()` is never invoked for them.

The text, verified against what each value actually reads:

- **CPU %**: "Audio-engine DSP load: percentage of the audio callback's time budget spent rendering
  this block." The value is `audioEngine.isHosted() ? 0.0f : deviceManager.getCpuUsage() * 100.0` —
  JUCE's own callback-time-budget figure; hosted mode has no device of its own, so it shows 0 rather
  than a misleading reading.
- **Round trip**: "Round-trip latency: input device + audio graph + output device delay - the amount
  a recorded take is shifted back to line it up." Answered only while
  `isRoundTripSegmentVisible()` is true — a hidden segment has no tooltip.
- **Transport readout**: "Playback position (bar.beat.ticks) and tempo (BPM)."
- **Transport buttons**: each names itself with its bound key (the metronome's also says to right-click for
  options), plus a "MIDI: ..." line when mapped; refreshed on a rebind.

A transient message (`showMessage()`) cross-fades over the normal text (160 ms in, 110 ms out; see
[animation](animation.md#fading-things-in-and-out)) and suppresses every tooltip on the row —
`getTooltipForPosition` returns `""` immediately — since it visually covers the segments it would
otherwise explain.

**Screen-reader text.** The painted segments have no components of their own, so the bar exposes one
accessibility value, `getAccessibilityText()`: the items currently drawn, in drawn order, for example
`Project clips, CPU 13%, RT 12.5 ms, position 001.1.000, 120 BPM, 0 voices`. It follows `paint()`'s own
visibility rules: the round-trip and position/tempo items are left out when the bar is too narrow to draw
them, an unavailable round trip reads "RT unavailable", and while a transient or sticky message covers the
bar the message alone is read. The mute and transport buttons stay separate named children. The value is
read when a screen reader reaches the bar; the 5 Hz updates do not announce themselves.

### The mod drop hint

`GraphEditor::beginConnectionDrag()` shows one status-bar message, ONCE per install: the first time
a cable drag starts from a modulation source's OUTPUT (`ModuleBase::getJackTargets(channel,
false)`'s role is `PortRole::ModCV`), it fires `onStatusMessage("Drop it on any knob to modulate
that parameter")` — reaching the status bar through the same `onStatusMessage` callback
[`docs/modules/modulation.md#drag-to-knob-modulation`](../modules/modulation.md#drag-to-knob-modulation)
routes every other macro/mod refusal through, MainComponent wires it to `statusBar.showMessage()`.
An INPUT drag (re-aiming an existing cable) and a plain audio/MIDI output drag never qualify.

Shown-once state is `synth::kModDropHintShownSettingKey` (`UserSettings.h`), persisted through
`GraphEditor::propertiesFile_` — the same `juce::PropertiesFile*` the macro recolour favourites
shelf and the piano roll's scale-assist panel persist through (see those members' own doc
comments) — set via `GraphEditor::setPropertiesFile()`, wired by `MainComponent` to
`appProperties.getUserSettings()`. A `nullptr` (e.g. a headless test that never calls the setter)
means the hint never fires and the flag never gets written, rather than crashing.

## Inline label editors and accessibility

An inline-editable label (the BPM and time-signature fields, a mixer channel name, a track name, the MIDI Remote
control name) is a `synth::ui::NonModalLabel` (`Source/UI/Layout/NonModalLabel.h/.cpp`), never a plain `juce::Label`.
`juce::Label::showEditor()` calls `enterModalState()`, and on macOS a modal component is reported as
`isAccessibilityModal`: the window's accessibility tree collapses to the title bar for as long as the editor is open.
`NonModalLabel::editorShown` schedules `exitModalState()` one message-loop turn later (the call cannot happen
inside the hook, because `showEditor()` enters modal state right after it returns). Nothing the modal state did is lost:
the editor is a child holding keyboard focus, and losing that focus commits (or discards, per `setEditable`) through
`Label::textEditorFocusLost`, as a click outside did via `inputAttemptWhenModal`. Escape is deferred too: JUCE 9.0.3's
`TextEditor::handleCommandMessage` dispatches it under the listener list's lock, and the base
`Label::textEditorEscapeKeyPressed` deletes the editor there (the unlock then writes freed memory), so
`NonModalLabel` restores the text at once and calls `hideEditor(true)` from a `callAsync`. The card-title rename is a raw
`juce::TextEditor` child and was never modal. `NonModalLabelTests.cpp` asserts that no component is modal and no
sibling is `isCurrentlyBlockedByAnotherModalComponent()` (the condition JUCE's accessibility code keys on) while an
editor is open; the native tree itself needs a window peer, which the headless suite never creates.

## Panel collapse and persistence

The library sidebar and the AI panel can each be fully hidden (width 0). State persists across
launches via `ApplicationProperties`:

| Key | Default | Component |
|---|---|---|
| `librarySidebarVisible` | `"1"` (true) | `moduleLibrary` left panel |
| `aiPanelVisible` | `"0"` (false) | `aiChatComponent` right panel |
| `mixerOwnPanelHeight` | absent (`220`, also the minimum) | the Mixer's "Own panel" strip — written once per resize drag, on mouse-up (FRO231) |
| `detachedPanelBothPlaces` | `"move"` | FRO336: "move"/"both" — Tab placement's Mixer detach button either moves the panel into its window (default) or keeps it docked and opens a second live view too, see [`docs/mixer/panel.md`](../mixer/panel.md#detach-mode-move-or-both-places) |
| `sidePaneOpen.<tab>` / `sidePaneWidth.<tab>` | absent (`mixer` open, `timeline` closed; `200`) | a bottom-panel tab's side pane (`sidePaneOpen.mixer`, `sidePaneOpen.timeline`): open state, and its width clamped to 160-320 px; the width is written when a resize drag ends, see [side pane](side-pane.md) |
| `mixerMirrorWindowBounds` | absent (centred default) | the "both places" mirror window's own position/size — same `DetachedPanelWindow` bounds-persist mechanism as `mixerWindowBounds` |
| `bottomDockActiveTab` | `"timeline"` | the bottom dock's active tab (`timeline`/`mixer`/`midiRemote`/`canvas`); a saved tab that is not offered falls back to the first offered one |
| `bottomDockTabOrder` | `"timeline,mixer,midiRemote,canvas"` | the dock's strip order, all four views; a saved three-entry order (older builds) gains `canvas` at the end, anything malformed falls back to the default, and an older build reading four entries falls back to its own default. See [the tab strip](../mixer/panel.md#the-tab-strip) |
| `mainView` | `"canvas"` | which view sits in the main area (`canvas`/`timeline`/`mixer`/`midiRemote`, see [the main view](#the-main-view)); its tab is not offered in the strip. Written on every swap and applied at launch. A saved view whose panel is in its own window, or a Mixer outside the Tab placement, is suspended for the session (the Canvas fills the main area) and the saved value is kept |

Both keys are read at the top of `initialiseCommon()`, before any `setVisible()` or
`addAndMakeVisible()` call. Cmd+B toggles the library sidebar, wired through `ShortcutManager`.

The Timeline and Mixer panels are a separate mechanism: each can additionally DETACH into its own
top-level window (`Source/UI/Layout/DetachablePanelHost/`) rather than only hide and show in place,
and the Mixer's dock-vs-own-panel-vs-window placement is itself a Preferences setting. See
[`docs/mixer/mixer.md`](../mixer/mixer.md).

### Bottom dock height

The bottom dock (Timeline / Mixer / Controllers tabs) is resizable from ONE top-edge grab strip,
`synth::ui::PanelResizeHandle`, owned by `BottomDockComponent` and therefore live on every tab
(FRO231). Dragging reports the desired total dock height through `BottomDockComponent::onResizeHeight`
(live) and `onResizeHeightCommitted` (mouse-up, only after a real drag); `MainComponent` clamps it
(`[Metrics::timelinePanelHeight, max(metric, 75% of the window)]`), lays out live and persists the
`timelinePanelHeight` key once per gesture. The height is the dock's, not a tab's, so it holds when
switching tabs. Full rules: [`docs/timeline/timeline.md`](../timeline/timeline.md#panel-height).

The dock's tab strip is drag-reorderable through the shared reorder drag (the lifted tab follows the
grab point, the others glide aside, the order is applied and persisted on release, Esc cancels):
[`docs/mixer/panel.md#the-tab-strip`](../mixer/panel.md#the-tab-strip) and
[`docs/layout/animation.md#reorder-drag`](animation.md#reorder-drag).

### The main view

The rect the canvas gets in the carve above is the **main area**, and one of four views fills it (`mainView`;
the canvas unless `BottomDockComponent::setMainView()` moved another one up). With the Timeline, the Mixer or the MIDI Remote
panel there, the dock moves that view's whole `DetachablePanelHost` (not the bare panel, so its side pane and
detach state travel with it) into `MainComponent`'s `MainViewHolder` (`Source/UI/Layout/MainViewHolder.h`), which
`MainComponent::layoutMainView()` places at the main rect; the canvas goes to the dock as a tab (below). A JUCE
child is clipped to its parent, so the dock could not show the view over the main area itself; the move is the
Mixer's Own-panel move generalised, and the dock lays out only the hosts still parented to it. When the view
leaves main its host returns to the dock as a tab that is not active (it fades in if it becomes the active one).
The Library and the AI panel keep their places beside the main area.

A view in the main area is on screen whether or not the panel is open: hiding the panel (Cmd+J) never hides it,
a dock tab switch never fades it, and every "is it showing" gate counts it:
`BottomDockComponent::isTimelineShowing()` / `isMidiRemoteShowing()` / `isMixerShowing()` (the playhead poll,
the activity tick, the meters, and the Timeline's edit commands through `resolveEditSurface()`),
`MainComponent::isTimelineReachable()` (snap grid, track step, timeline zoom and the locator keys) and the
`timeline`, `timelineRouting`, `scaleAssist` and `midiRemote` focus regions. Revealing it (Cmd+1/3, a focus
region's `open`, "Edit MIDI assignment...", adding a plugin automation lane) never opens the panel
(`ensureDockOpenFor()`), and `setActiveTab()` ignores the main view. A project load's edit block covers the holder
as well as the dock. `setMainView()` refuses a view that is open in its own window; while in main the host shows
no header of its own, so it cannot be detached from there. The Mixer goes to main only in the Tab placement
(Own panel and Window leave its host to `MixerPlacementController`, so `setMainView(Mixer)` is refused). In main the Mixer fills the area (`canGrowHost` is false,
`growHost` and `fitMixerHostToSections()` do nothing, so the shared panel height never changes), its `mixer` focus
region is open, and the "both places" mirror is not reachable from it (a tab's detach icon is not reachable from it;
a mirror already open closes without detaching the host). The user puts a view there with the swap icon on its tab
([the tab strip](../mixer/panel.md#the-tab-strip)); the icon on the Canvas tab puts the canvas back. The view in the main area has no tab, so it detaches through the **Detach Main View** command
(`BottomDockComponent::detachMainView()`; View menu, command palette, rebindable). With the Canvas in the main area it
opens [the canvas window](#the-canvas-window); it is enabled only while another view could then fill the main area. The panels
carry no extra toolbar button for it. A swap
relays the main area out through `BottomDockComponent::onMainViewChanged`, which also rebuilds the focus regions
so Tab follows the new layout. The same swap has a key per strip place, Opt+Cmd+1..3 (`swapDockTab<N>ToMain`, [shortcuts](../control/shortcuts.md)); a successful swap, by icon or key, is announced to screen
readers once ("Timeline in the main area"), and a refused one is silent.

**The main area is never empty.** The stored view (`getStoredMainView()`, the saved `mainView`) and the view in the
main area now (`getMainView()`) are separate in `BottomDockTabModel`. While the stored view's panel is open in its
own window, or the Mixer leaves the Tab placement, the model suspends it: the Canvas fills the main area for the
session, `refreshMainViewAvailability()` returns the host to the dock, and the setting on disk is not touched. When
the panel docks again (or the Mixer returns to the Tab placement) the stored view goes back to the main area;
choosing any view meanwhile, the Canvas included, replaces the stored choice. A tab detached while another view is
in main changes nothing in the main area (the Canvas tab keeps the panel usable), and a tab in its own window is not
in the strip, so its disabled swap icon is never on screen. The "both places" mirror is a second view of the docked
Mixer and never suspends anything. Each change fires `onMainViewChanged`. A swap with the panel open on screen is
animated, not a jump: the two views trade places in 240 ms ([swap motion](animation.md#what-moves-and-how)).

### The canvas as a tab

When another view is the main view the canvas is the dock's Canvas tab (the tab button is hidden while the
canvas is main; its swap icon puts the canvas back and its detach icon opens [the canvas window](#the-canvas-window)). `GraphEditor` stays a `MainComponent` child: the dock only
reports the tab body (`BottomDockComponent::getCanvasBodyBounds()`, everything under the tab strip) and lets
mouse events through it (`hitTest`); `MainComponent::layoutCanvas()` sets the editor's bounds to that rect on every
layout pass, so it follows the panel as it slides (no cross-fade; the relayout is the work a window drag already
does per frame). The editor is hidden, not zero-sized, while another tab shows or the panel is closed. When it
first lands in the panel its view is fitted once, after the slide ends. The zoom and pan it had in the main area are remembered meanwhile (this session only) and put back in the
layout pass where it returns there, before a swap takes its arriving picture, so it looks exactly as it was left; if
no module would be visible in that view any more, it is fitted to its modules instead.

`MainComponent::ensureCanvasShowing()` is the one reveal seam: a no-op while the canvas is main, else it opens
the panel and selects the Canvas tab. It runs before a channel chip click's canvas fallback, Locate (Go to
Output), the mixer's "Edit on canvas" (`MixerPanelComponent::onRevealCanvas`), a modulator's "show on canvas",
every project or patch load, and an accepted AI patch. Cmd+J closing the panel around the canvas hands keyboard
focus to the view in the main area, not the canvas ([focus regions](../control/focus-regions.md)).

### The canvas window

The canvas can open in a window of its own, titled "Canvas", like the Timeline's and the Mixer's: the Canvas tab's
detach icon (Opt+Return on the focused tab), **Detach Main View** while the Canvas is in the main area, and back with
the **Dock back** button at the right end of the canvas toolbar, Esc or Cmd+W. `synth::ui::CanvasWindowController`
(`Source/UI/Layout/CanvasWindow/`) reparents the canvas toolbar (on top, captions on, never in the strip) and the
`GraphEditor` under it into a `DetachedPanelWindow`; both are borrowed, so the view, the selection and every card stay
the same instances, and docking back puts them back in `MainComponent` at their old z-order (canvas at the bottom,
toolbar above it). The window's bounds persist (`canvasWindowBounds`); whether it was open does not, so the app always
starts with the canvas docked. The window has its own focus registry ("canvas", then "canvasToolbar"), relays the app
shortcuts it does not handle (Cmd+Z, Space, Cmd+J, Cmd+digits) to `MainComponent::keyPressed`, blocks edits during a
project load like the panel windows, follows the theme, and takes drags from the Library and the Sounds view (both
start their drags with `allowDraggingToOtherJuceWindows`). JUCE finds a drop target in desktop-window order and the press
in the main window raises it over the canvas window, so `MainComponent::dragOperationStarted` raises the canvas window
(`CanvasWindowController::raiseForDrop`, no focus change) as every drag begins.

**The fill rule.** The main area is never empty. While the canvas is in its window and the main area would show the
Canvas, `BottomDockTabModel` shows a stand-in instead: the active tab if it can fill the main area (docked, and the Mixer
only in the Tab placement), else the first such view in the tab order. The stand-in is for the session only: the stored
main view stays the Canvas, nothing is written, and docking back returns the canvas to the main area. A canvas detached
from its tab leaves the main area alone and returns to the tab, which is then the one showing. A detach that would leave the main area empty is refused
(the canvas when no panel view could fill it, the stand-in when no other could), the Canvas cannot be swapped into the
main area while it is away, and if a later change still takes the last stand-in (its panel opened in its own window
directly, a Mixer placement change) the canvas docks back.

The Canvas tab stays in the strip while the window is open, with no body: clicking it or pressing its Cmd+digit raises
the window, its detach icon reads "Dock the Canvas back", and the arrow keys and the fallback after a tab change pass
over it. `ensureCanvasShowing()` raises the window too, and a project loaded meanwhile applies its saved view in the
window with no panel fit queued for the canvas's return.

### Tab strip keyboard and screen-reader access

The tab strip is one Tab stop of its own, the "dockTabs" focus region, registered between Canvas and the
panel regions; it is open whenever the dock is showing with at least one docked tab. Its focus holder is
`BottomDockComponent::getTabStripFocus()`, a transparent leaf behind the tab buttons that never takes the
mouse; the tab buttons give up keyboard focus themselves. A panel's own region is separate, so Tab goes
Canvas, tab strip, then the panel.

| Key | Action |
|---|---|
| Left / Right | Select the previous / next tab in the strip's current order, which switches the panel as a click does. Tabs that are not offered (detached, or the Mixer in another placement) are skipped; it stops at the ends |
| Home / End | First / last tab |
| Return | Move keyboard focus into the selected tab's panel (its region root) |
| Shift+Return | Press the selected tab's swap icon (below); consumed even while the icon is disabled |
| Option+Return | Press the selected tab's detach icon (below); consumed on the Canvas tab, which has none |

Otherwise plain keys only: Cmd+1/2/3 and Tab are not touched, and Up/Down are left unhandled. The shared key rule
is `tabStripKeyTarget` (`Source/UI/Layout/TabStripKeys.h`), the same one the Settings window's tab strip
uses ([accessibility](../development/accessibility.md#tab-strips)). Cmd+J (when it opens the pane) and
Cmd+1/2/3 (for a docked tab) leave keyboard focus on the strip; Cmd+J closing the pane around the focus
hands focus to the view in the main area ([shortcuts](../control/shortcuts.md#switching-tabs)). The selected tab wears
`paintFocusRing` while the strip has focus (not during a reorder drag), drawn by the dock over the tab.
Clicking a tab does not give the strip focus.

**Screen reader.** JUCE has no tab role, so each tab is exposed as a radio button, its closest selectable
and mutually exclusive item, named "Timeline", "Mixer", "Controllers" or "Canvas", with the selected state
following the active tab and a press that selects it (`BottomDockComponent::describeTab` is the data both the
handler and the tests use). Inside it is the swap icon, a button named "Show Mixer in the main
area" (its tooltip names Shift+Return, which works on the focused tab strip, and the key bound to the tab, Opt+Cmd+1-3 by default); it is not a Tab stop, and it shows the focus ring while Shift is held on the focused strip (the moment
Return presses it). Left of it every tab but Canvas has a detach icon named "Detach Mixer to its own window" (its tooltip names Option+Return, which works on the focused tab strip); a click detaches that tab's panel, and its ring shows while Option is held. In its own window Esc or Cmd+W returns the panel to the dock, and Cmd+1/2/3 raise and focus that window. The strip itself is a group named "Panel tabs" whose value is the selected tab. Its focus ring sits on the active tab's own edge on all four sides, full height, with the tab's own rounded shape (the theme's `pillRadius`, what the look-and-feel draws every tab with, so it lines up with the resting tabs beside it), then a 2 px band of the strip's background colour drawn as a stroke concentric to the ring (even all round, the fill's corners never outside it), then the tab's fill; the label (13 px) and both icons sit inside the band (`BottomDockComponent::tabContentInset`: ring thickness plus band, rounded up), so the ring never touches them. The strip is 28 px tall to make that room, and the ring lies inside the tab's own bounds, so a tab switch (Cmd+1/2/3) repaints the whole ring on the old and new tab.

## Welcome screen overlay

`Source/UI/WelcomeScreenComponent` is a full-window overlay, not a docked panel — it covers the
toolbar and canvas alike while shown, rather than carving a strip out of either. Two rules keep it
correctly positioned and stacked:

- **Added last.** `MainComponent::initialiseCommon()` calls `addAndMakeVisible(*welcomeScreen_)`
  after every other `addAndMakeVisible()` call. JUCE paints and z-orders children in add order, so
  this is what makes it sit on top of the toolbar buttons and canvas rather than underneath them.
- **Resized on every layout pass, visible or not.** `MainComponent::resized()`'s last line is
  `if (welcomeScreen_) welcomeScreen_->setBounds(getLocalBounds());` — the FULL window bounds, not
  whatever is left after the toolbar, status bar and panels have carved their strips out of the
  local `bounds` variable. Running it unconditionally rather than gated on `isVisible()` means a
  stale rect from before the last window resize can never show through the instant
  `showWelcomeScreen()` makes it visible again.

**Logo.** The cat mark (`assets/brand/agentsynth-logo-256.png`, embedded through `cmake/Assets.cmake`, so
`BinaryData::agentsynthlogo256_png`) is drawn above the title, 96 pt square as a transparent cut-out (neon outline kept,
no tile or border) so it reads on both themes; 256 px is sharp at 2x. `getCardBounds()` and `resized()` both reserve its 96 pt plus a 12 pt
gap. Each time the overlay is shown it fades in and rises 10 px (320 ms, `easeOutCubic`, paint-only); Reduced Motion
lands it at once. Tests: `Tests/UI/Chrome/WelcomeScreenLogoTests.cpp`.

**Usage statistics card.** While `usageStatsAsked` and `shareUsageStats` are both false, an inset panel
(`UsageStatsPromptComponent`, accent border and fill from the theme) sits between the subtitle and the three start
buttons: heading, a plain-words body, Share and No thanks as equal buttons, and a "What we collect" link. All
three are Tab-reachable inside the overlay's focus container and show the shared focus ring. The card height
(`getCardBounds()`) and `resized()` both add `usageStatsSlot_.slotHeight()`, the panel plus its 14 px gap scaled by the
open fraction, so after an answer the panel collapses (180 ms, `easeInCubic`, height and fade) and the card
re-forms with it instead of jumping; Share shows a one-line thanks first, and Reduced Motion lands at once. The
panel, its thanks and its collapse live in `UsageStatsCardSlot` (`Source/UI/Chrome/UsageStatsCardSlot.h`), which
Settings > Preferences uses too.
Details: [usage statistics](../development/usage-statistics.md#the-welcome-screen-card).

App-only, gated on `ownedAudioEngine != nullptr` — see [architecture/audio-engine.md](../architecture/audio-engine.md)'s
Welcome screen subsection for the gating rationale and the guard-before-hide ordering that keeps a
Cancel answer from dismissing it. It fades out when a choice dismisses it and back in when Help > Show Welcome Screen
reopens it (hidden only after the fade, deaf to clicks while it leaves; [animation](animation.md#fading-things-in-and-out)).
It always shows at launch in the standalone app (never in the
plugin) and there is no opt-out; a legacy `showWelcomeScreenAtLaunch` value in an old settings file
is ignored. Help > Show Welcome Screen reopens it.

**Reopened over a project.** Help > Show Welcome Screen while the launch screen is gone puts the overlay back in its
*dismissible* mode (`WelcomeScreenComponent::setDismissible(true)`, set by `MainComponent::showWelcomeScreen()`): it is no
longer opaque, so the open project shows through a dimmed scrim (black at 60%) around the card, and a close button (the
shared `IconButton`, `Glyph::Close`, named "Close welcome screen", tooltip "Close (Esc)") sits in the card's top-right
corner. Escape, that button (a Tab stop; Space/Return press it, accent focus ring from the look-and-feel) or a click on the
scrim outside the card calls `onDismissRequested`, which `MainComponent` answers with `hideWelcomeScreen()`: the usual fade
out, and the project, its dirty state and its undo history are untouched. The launch screen (nothing to return to) stays
opaque with no close button and no Escape or click-outside action. Tests: `Tests/UI/Chrome/WelcomeScreenDismissTests.cpp`.

Keyboard: the overlay is a keyboard focus container, so Tab and Shift+Tab cycle through its buttons
(the close button when dismissible, New, Open default, Open existing, the recents, Contribute, the five social links, What's New) instead of escaping to the
toolbar and canvas hidden underneath. Reopening it from the Help menu focuses the first button. It has
Escape action only in the dismissible mode above; the launch screen has no cancel, only a choice of how to start.

Between the Recent Projects list and the footer the card carries the Help build strip (`HelpBuildStrip`, FRO2227): a
76 px panel with an accent-to-rose wash, a synth waveform running behind the message that morphs sine, triangle, saw,
square and back to sine (about 3 s each), the message (up to three lines, full-strength text) and `HelpBuildButton`, a
custom-drawn 40 px button (not a `TextButton`) sized to its text plus the heart (`HelpBuildButton::preferredWidth`).
The button is the one loud thing: a fill that slides between the theme's accent and its rose, a light that runs round
its border, a shimmer that crosses it every 4 s (resting for the first 55 percent of each loop), a beating heart after
the text and a glow behind it. The text and heart take the dark or light ink that reads on the fill
(`HelpBuildButton::inkColour`; `TheButtonTextReadsOnTheFillInEveryBuiltInTheme` holds 3:1 in every built-in theme).
There is no mascot in the strip: the logo already sits at the top of the card. Everything reads one phase over a 12 s
cycle that the strip pushes to the button, so there is one clock and one repaint of the strip's own bounds; the loop
runs only while the strip is on screen and the Animations setting allows motion (see the exception table in
[animation](animation.md#what-moves-and-how)). Under Reduce Motion or Animations: Off nothing moves: a sine, the fill
at rest, no shimmer. The focus ring is the shared accent ring on the button.
`kContributeRowHeight` feeds both `resized()` and `getCardBounds()`, so the card grows with it. Tests:
`Tests/UI/Chrome/HelpBuildStripTests.cpp`, `WelcomeScreenTests.cpp`.
The button fires `onContributeRequested`, which `MainComponent` wires to
`openContributePage()` (the same `kContributeUrl` page as `AppCommands::contribute`) without hiding
the overlay, and it shows whenever the overlay is shown.

Help menu hints: on macOS each Help item with a command description (Help build Agent Synth..., Join the
Discord..., Check for Updates...) shows it as the system menu's hover hint after about a second. JUCE's
`PopupMenu::Item` has no tooltip and its macOS menu never sets `NSMenuItem.toolTip`, so `UI/Layout/MainMenuTooltips.h`
(`MainMenuTooltipsMac.mm`) sets it from `collectCommandTooltips()` after `setMacMainMenu`, and on every item macOS
reports added afterwards (`NSMenuDidAddItemNotification`): JUCE refills a menu when it opens, and when the app's menu
model changes it swaps in a new menu with no refresh delegate, so hooking the delegate alone left the live Help menu
bare. The same text goes on the item's accessibility help, so VoiceOver reads it and the live menu's `AXHelp` shows it
(macOS does not expose `toolTip` itself, so `AXHelp` is empty without that). The Windows menu is a JUCE popup and cannot carry a hint: there the
text stays on the Welcome button and the Cmd+K row. Test: `MainComponentTest.HelpMenuItemsCarryTheirCommandDescriptionAsAMacMenuHint`.

The footer row carries five social icon buttons between the version label and What's New (28 px, 4 px apart,
right-aligned against What's New): Discord, YouTube, GitHub, TikTok, Instagram, in that visual and Tab order. They are
`synth::ui::IconButton`s (Bare) drawn with the `Glyph::Social*` glyphs, the same drawings as the website, each with a
title, tooltip, description, pointing-hand cursor and a keyboard stop. A click calls `onSocialLinkRequested(url)` with the
`branding::k*Url` address, which `MainComponent` opens through `urlOpener_`; the overlay stays up. The footer height does
not change, so neither does the card. The Discord address is the site redirect `agentsynth.app/discord`, not an invite.
The same page opens from Help > Join the Discord... (`AppCommands::joinDiscord`).

## Toast

`ToastComponent` (`Source/UI/Chrome/Toast/`) is a small message pill with one optional action, for a change that is
bigger than what the user clicked ("Made 4 modules poly" with **Undo**). `MainComponent` owns one, a plain child laid
out by `resized()` (centred, 20 px above the bottom edge of its surface) and raised when shown; a second `show()` replaces the
first: while the first is on screen the pill glides to the new width and the old icon, text, bar and action cross-fade
into the new (140 ms `easeOutCubic`, no second slide-in; a plain 80 ms cross-fade without the width glide under Reduce
Motion, at once under Animations Off), and an action that goes is not pressable while it fades. It slides up 10 px while fading in (170 ms, `easeOutCubic`) and fades out in 130 ms; under Reduce Motion it only
fades (80 ms), under Animations Off or while its parent is not on screen it lands at once. It hides itself 4 s after
the last `show()` unless the pointer is over it or its action holds the keyboard focus; Esc dismisses it. The action
is a real `TextLinkButton` in its primary role (an accent pill, so it reads as a button before the pointer reaches it),
focusable, titled "Undo", with a tooltip ("Undo this change"); it dismisses the toast, then
runs. A toast never takes focus by itself. While one with an action shows, Tab or Shift+Tab from any region puts the
focus ring on its button (the toast stays up while it holds focus), Return presses it, Esc dismisses the toast, and
pressing, dismissing or replacing it with an action-less toast hands focus back to the component that had it; Tab from
the button goes on to the region after the one it came from. The button is a transient stop of the region cycle
(`FocusRegionRegistry::setTransientStop`, registered once where `MainComponent` creates the toast, so rebuilding the regions
keeps it; `ToastComponent::hasFocusableAction` and `focusAction`). This follows the toast guidance of WAI-ARIA, Red Hat,
eBay and Primer (non-modal, no focus steal, actions reachable by Tab, focus restored on dismiss, no auto-dismiss while
focused); no better key than Tab was found. The Poly pill's Undo only undoes while its step is still the last edit (`AppUndoManager::getEditSerial()`).
Colours are theme tokens only.

A toast has a severity (`ToastComponent::Severity`: `info` by default, `warning`, `error`). Info keeps the plain pill. A
warning or an error paints its border and a 4 px bar down its left edge in the theme's `warning` or `error` token, so
it reads in every theme; the text stays `textPrimary`. Every severity also leads with an icon (`paintSeverityDisc`,
`Layout/ActionGlyphs.h`, the lit disc alert boxes draw at 64 px (an alert icon follows the Depth level through `AlertIconPainter`, [theming](theming.md#depth-levels); the toast's disc follows it through `IconTileDepth`, Soft's disc plus shadow and rim at Rich); 22 px and an 8 px gap, so the toast is that much wider and the text starts after it): a disc in the accent colour holding a rounded "i" for info, one in `warning` holding a triangle with "!", one in `error` holding an "x". The screen reader hears
"Warning: <message>" or "Error: <message>"; an info toast reads as the bare message. A cable dropped on a jack that cannot take it shows its reason
as an error toast ([cables](cables.md#a-refused-drop-says-why)); a refused freeze, unfreeze, render or MIDI import, and an edit of a frozen track, show a warning toast over the timeline ([freeze](../timeline/freeze.md#locking)); other status messages stay on the status bar.

A second use is a plain message with no action: a timeline hotkey that changes a setting says what it did ("Follow
playhead on", "Follow: Smooth", "Snap off"). `TimelinePanelComponent::onShowMessage` is wired to
`MainComponent::showTimelineMessage`: plain over the timeline while it is on screen (docked, in the main area or popped
out; while the audio clip editor is open it sits higher, above the place of the editor's selection strip), else through the closed-timeline toast below. Only key presses call it (a click on the button already shows the new
state). One key shows one toast.

**A key on a closed timeline says so.** With the timeline closed (and not in the main area) the transport bar is off
screen, so a key that changes it would leave no trace. Loop, Record and Metronome show on the status bar's buttons ([status bar](#status-bar)) and toast nothing, undo and redo of a loop switch included;
a key that changes only what the timeline shows (the snap
grid values and cycle, Select Next / Previous Track, a tool, a locator jump, a draw shape, snap, follow, Make Section) acts and shows what it did ("Grid: 1/8", "Track: Bass", "Tool: Range", "Cursor: locator 1"). All carry the action "Show timeline",
which opens the dock on the Timeline tab. The toast sits over the canvas. With the timeline showing (a popped-out window counts), no such toast appears, because the control
already shows the state. One helper owns it, `MainComponent::toastHiddenTimeline`
(`MainComponentTransportCommandRows.cpp`; the surface keys' toasts come from `forwardGlobalSurfaceKey`); `HiddenTimelineToast` walks every Transport and Timeline command and every global surface key.

**Where it sits.** `MainComponent` owns a `ToastHost` (`Source/MainComponent/ToastHost.{h,cpp}`), and every source calls
`toast_->show(ToastSurface, ...)`, naming the surface where its action happened: a timeline hotkey, and a sound loaded as a
clip on a track, show over the **timeline** panel; the Poly pill, a refused cable, removed mod cables, a stamped shape, a
loaded Sampler and the real-instrument swap show over the **canvas**, above the dock so the dock never covers them. With the
timeline closed, a timeline toast falls back to the canvas. A new source must pick a surface (the `ToastHost::show` call
has no default); `MainComponentToastSurfaceTests` sweeps the callbacks MainComponent wires.

**Look.** The pill has an opaque body (the theme's canvas colour under its raised surface, so Neon's translucent surface
never shows the canvas through it), 13 px text, 40 px height and a border blended 55 % toward the accent (warning and error
keep their own colour).

## Shortcut hint overlay

`Source/UI/Chrome/ShortcutHint/ShortcutHintOverlay` is a second full-window overlay: a child of
`MainComponent` that stays invisible except while Cmd is held, painting key-cap bubbles over the
toolbar, dock tabs and transport buttons. It is created at the end of `assembleToolbar()`, tracks the
window size through a `ComponentListener` (no line in `resized()`), raises itself to the front only
when it appears, and takes no clicks, so its z-order never matters at rest. Rules and placement:
[control/shortcuts.md](../control/shortcuts.md#shortcut-hints).

## Shared search

Every search or filter box is the same pill ([search-field](search-field.md)) and matches and highlights the same way, through `Source/UI/Layout/SearchMatch.h`
(namespace `synth::ui`): the module library, the Mod Matrix / add-automation / add-modulator pickers
(`ModMatrixPicker`, which the [command palette](command-palette.md) also hosts), the Preferences and Keyboard Shortcuts filters, the MIDI Remote action picker, the
Mixer zones channel filter, the MIDI destination picker, the card layout editor's control search and the port
connections panel's Add destination page (`PortTargetSearchPage`: jacks, knobs and "New <module>" rows).

- `searchMatches(text, query)`: the query is split on whitespace, and a run of letters typed against a run of digits
  splits too (`"lfo6"` is `"lfo 6"`); every word must appear in the text, ignoring case, in any order (`"osc 8"`
  finds `"Oscillator 8"`). A blank query matches everything, so a box
  that must treat a blank query differently (the library hides no section for it) guards at its call site.
- `searchScore(text, query)`: `-1` no match, else lower is better. Per word the best occurrence counts: `0`
  the text starts with it, `1` it starts a word, `2` it sits inside a word; the worst word sets the score.
  Pickers use it to pre-highlight the best row.
- `searchHighlightSpans` + `drawSearchHighlightedText`: every hit of every word, sorted and overlap-merged,
  drawn bold in the accent colour with nothing behind them. A text too long for its bounds ends in an
  ellipsis and never paints outside them. Static, so Reduce Motion needs nothing. A
  box that paints its own rows (library, pickers, action picker, mixer rows) uses the painter; one that only
  hides components (Preferences, Shortcuts) shares just the matcher.

- `moduleSearchAliases(moduleName)`: the other names a module type goes by, appended to its name when a
  module/source search matches (`env`, `envelope`, `eg`, `contour` find the ADSR, `vco` the Oscillator, `vcf`
  the Filter, `amp` the VCA). It is keyed on the module's own name (a number suffix is ignored), so a renamed
  card still matches. The module library, the mod dot's Add source page (`ModSourceItem::searchText`) and the
  Mod Matrix source picker (`Item::searchText`) match on name plus aliases; the painter still highlights only
  the visible name, so an alias-only hit shows the row without a highlight. The port panel's Add destination page
  does the same: a grouped row paints only its port, the module's name is searched but not painted.

A new search box must use these; do not call `containsIgnoreCase` on the query.

## Mod matrix panel

`Source/UI/Graph/ModMatrixComponent.h/.cpp` is an untransformed sibling overlay on `GraphEditor`,
occupying the right-hand 600 px of the editor
(`modMatrix.setBounds(getWidth() - 600, 0, 600, getHeight())` in `GraphEditorCanvas.cpp`). Showing
and hiding is a 220 ms `easeOutCubic` bounds tween on an `AnimationDriver`.

A 1 px edge runs down the panel's exposed left side and along its top, drawn in `paintOverChildren` so no header or row
covers it, and slides with the panel. Its colour is `synth::theme::panelEdgeColour` (`UI/Theme/PanelEdge.h`): `border` mixed half way
to `textMuted`, because `border` alone is too faint against the canvas. **Every panel floating over the canvas uses it**
(the minimap's frame too) and keeps 2:1 or more against `bg1` in every theme; `PanelEdgeContrastTests` sweeps them and
fails when a new canvas overlay is added without joining.

Its rows paint under these rules:

- **Row height**: `static constexpr int kRowHeight = 48`.
- **Zebra striping**: odd rows (`isZebraRow(rowIndex)`, `rowIndex % 2 == 1`) are tinted with
  `theme.colors.surfaceHi.withAlpha(0.45f)`; even rows are transparent, so the parent background
  shows through. `isZebraRow` is a public static helper, exposed for unit tests.
- **Hover highlight**: the hovered row is tinted `theme.colors.accent.withAlpha(0.10f)`, overriding
  the zebra base. `ModRow::mouseEnter` calls `owner.setHoveredRow(rowIndex)`; `ModRow::mouseExit`
  calls `owner.setHoveredRow(-1)` only while that row still owns the hover, avoiding races when the
  cursor moves between rows. `hoveredRow_` defaults to `-1`.
- **Column alignment**: header labels and `ModRow`'s combo columns share the `kRowNumColW` (30),
  `kSourceColFrac` (0.30f), `kDestColFrac` (0.35f) and `kGutter` (8) constants on
  `ModMatrixComponent`, so they cannot drift apart.
- **Row separator**: a 1 px `theme.colors.border` hairline at the bottom of every row, in addition
  to zebra and hover, and above the footer band.
- **Grouped-menu labels bake in the module name.** A closed `ComboBox`'s label resolves ONLY from
  the matching leaf item's own text — JUCE never concatenates ancestor submenu titles — so a
  multi-output or multi-target module's nested source/dest submenu leaves read `"<Module> - <jack>"`
  / `"<Module> - <target>"`, not a bare jack name. `updateRowsFromGraph()` re-populates every row's
  combos (`populateCombos()`) BEFORE re-applying its selection (`refresh()`), because
  `populateCombos()` clears the combo box as a side effect of rebuilding it.
- **Sources are the jacks the card draws.** The source list offers one entry per visible output jack
  (`synth::ui::modSourceOutputs`, `Source/UI/Graph/ModMatrixEndpoints.h/.cpp`), not one per raw output
  channel: an LFO, whose card shows one CV jack over three raw channels (two are silent pass-throughs),
  is one entry named just "LFO 1". A jack that fronts two poly heads (Poly MIDI's Pitch and Gate) is
  listed once per head, named by role. A routing saved from a channel the list no longer offers keeps
  an entry of its own (`"<Module> - Out N"`), so its box never goes blank.
- **Searchable source and destination picker.** Clicking either combo (or Return/Space with it focused)
  opens `synth::ui::ModMatrixPicker` (`Source/UI/Graph/ModMatrixPicker.h/.cpp`) in a `juce::CallOutBox`
  instead of the stock menu; `PickerComboBox` overrides `showPopup()` and stays the closed display.
  `ComboBox::showPopupIfNotActive()` raises the combo's private "menu active" flag before calling
  `showPopup()`, and only the stock menu lowers it, so `PickerComboBox::showPopup()` lowers it itself
  (`hidePopup()`) before opening the picker: left raised, the combo ignores every later click and the
  panel stops refreshing. The list starts 8 px under the search field (`kSearchGap`, the same in every picker), and a
  row that carries a tick or a plus keeps a lead gutter: the mark sits `kMarkGap` (8 px) from the left border of the row's highlight and the name starts `kMarkGap` after the mark, so the space on both sides of a tick is the same (`ModMatrixPickerSpacing.ATickIsAsFarFromTheHighlightBorderAsFromTheName`). A row may also carry its module family's icon before the name (`familyIcon`) and the warning colour (`warning`), as the [MIDI input list](../timeline/tracks.md) does for canvas modules and a deleted one. A search field at the top takes focus and filters word by word
  (the shared `synth::ui::searchMatches`, [below](#shared-search)): every space-separated word of the query must appear in the row
  text (module title plus output or target label, e.g. "Filter - Cutoff"), ignoring case and order, so
  "osc 8" finds "Oscillator 8", and the matched letters are highlighted in the row text and detail line; rows sit under the same category headers the menu
  had (Envelopes, LFOs, Oscillators, Sequencers, Filters, Effects, Other), and a header hides when none
  of its rows match. "Flat Sources" drops the headers. The popup's height comes from the full list, so it
  does not resize while typing. Only the rows in view, plus a few past each edge, exist as components: scrolling
  recycles them, a filter pass reads precomputed search text and steers only that screenful (a list of thousands stays
  instant), and an Up/Down move is announced to screen readers since most rows are not in the tree. Up/Down move the highlight, Return picks the highlighted row (the best match
  by `searchScore`, the first among equals, until moved), Escape closes, a click picks. A source search (not the
  destination's, and only with a canvas behind the panel) also offers **Create rows**: while the typed text names a
  source type, a "Create new LFO" / "Create new envelope" row (`Item::createsOnMatch`, the green plus and "New" tag) per
  matching type, under a "Create" header; an empty search shows none. The types are `newModuleSources()` (the list the
  timeline's "Add modulator..." and the mod dot's "New" rows read), built by `createSourceItems()`
  (`ModMatrixPickerCreate.cpp`); a test fails when the timeline offers a type the matrix does not. A pick calls
  `ModRow::pickNewSource`: the module is added by `createSourceModule` in the middle of the canvas the panel does not cover (growing in like any new card) and the row is
  re-pointed at it, both inside one `AppUndoManager::ScopedUndoGroup`, so Cmd+Z removes the module and restores the row. A pick selects the combo's id with a synchronous
  notification, so it goes through `ModRow::comboBoxChanged` and the macro-port routing like any other
  choice. The picker paints its own opaque themed panel (a parentless call-out is a new window that does
  not inherit the LookAndFeel), outlines itself with `paintFocusRegionOutline` while it holds focus, and
  every control carries a title and tooltip: the combos, amount slider and bypass button are named with
  their row ("Routing 2 source", "Routing 2 amount"), the delete button "Remove routing 2", plus the
  search field, each picker row, and the Add Modulation and Flat Sources buttons.
- **Keyboard.** The matrix is one focus region (Tab lands on it and leaves it). Inside it the arrow
  keys walk its controls (`Source/UI/Graph/ModMatrixKeyboard.h/.cpp`, a stateless key listener on the
  panel and its row container): Left/Right step through every control in reading order (Add
  Modulation, Flat Sources, then each row's source, destination, amount, bypass, delete), Up/Down move
  to the same column on the row above or below, and the amount slider keeps Up/Down to nudge the
  amount, as a mixer fader does. A combo never re-points its routing on an arrow key (the stock combo
  would, one undo step per press); Return opens its picker (Space stays play/stop). Every control draws the accent
  focus ring through `AppLookAndFeel`. `AccessibilityCoverageTests` audits the open matrix and the
  picker (`ModMatrix`, `ModMatrixPicker` at 0/0).
  The picker is also the timeline's "Add automation..." list ([automation](../timeline/automation.md#adding-a-lane-from-the-timeline)):
  an item's `searchText` adds words the row does not show.
  Test seams: `ModMatrixComponent::setPickerLauncherForTest` (capture the picker instead of launching a
  window) and `ModMatrixPicker::setSearchTextForTest`.
  Every picker opens at the top of its list (the highlight only scrolls once the view has a height); `ModMatrixPickerFirstRowTests` builds every producer and a new producer joins that list.
- **Labels follow the card title.** Every module in the source and destination combos is listed under
  `synth::moduleTitle` (`Source/AudioEngine/ModuleTitle.h`): the custom title the user gave the card,
  else the auto-numbered name ("LFO 3"). The 10 Hz tick compares a hash of every module title
  (`moduleTitlesSignature`) as well as the node count, so a rename (which changes no node count)
  refreshes the panel's lists; a picker that is open is never refreshed underneath the
  user, the change lands on the first tick after it closes.
- **One set of lists for all rows.** `ModMatrixLists` builds what the pickers list once, when something first
  asks, and each closed combo holds only its selected row. A tick builds one cable index and refreshes each
  row once, touching a combo only when its selection or label changed.
- **Re-pointing a row goes through macro ports**, exactly like a dragged mod cable, as one undo step
  (the row's "Add Modulation" and delete buttons are undo steps too). See
  [`macros/auto-ports.md`](../macros/auto-ports.md#the-mod-matrix-re-points-like-a-drag).
- **Bypass and delete are `DrawableButton`s** (`Icon::ModuleBypass` / `Icon::ModuleDelete`,
  `ImageFitted`), not `TextButton`s — retinted via `ModRow::applyButtonIcons()`, called from the
  constructor and from `ModRow::lookAndFeelChanged()`, mirroring
  `ModuleComponent::applyHeaderButtonIcons()`. The bypass-active state uses
  `juce::DrawableButton::backgroundOnColourId`; a `TextButton`-only id would be ignored by
  `DrawableButton`'s look-and-feel path.
- **Amount readout**: a small `amountValueLabel` beside the amount slider shows the value to 2
  decimals, updated from the slider's `onValueChange` plus one explicit push right after
  `SliderParameterAttachment` construction, whose constructor does not itself fire `onValueChange`.
- The empty-state message ("No modulations active...") draws inside the post-header/footer `area`
  rect, not `getLocalBounds()`, so it does not overlap the title and header bands.

## Quit and Hide inside a dialog

Cmd+Q and Cmd+H belong to the macOS menu. While any modal component is up, JUCE's macOS peer reports every key-down no
component used as used, so a dialog opened through `PopupMotion::launchDialog` (Settings, Export Audio ...)
kept the menu from ever seeing them: Quit did nothing. The dialog's key listener (`DialogMenuKeys.{h,cpp}`, run from
`DialogCloseKeys`) now does the menu's job for the keys that bubble up unused: Cmd+Q is the app's own quit request
(`systemRequestedQuit`, so unsaved changes are asked about first, on top of the dialog) and Cmd+H hides the application.
Cmd+M is not one of them: the app binds it (Toggle Mod Matrix). Guard: `ShortcutRelayTests.cpp` (each key from every
dialog's focused children runs its action once) and `QuitRequestTests.cpp` (the quit request with every dialog open).
Test mode's `requestQuit` runs the same request without the key.
