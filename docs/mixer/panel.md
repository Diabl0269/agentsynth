# Mixer Panel

The mixer's own surface: what it shows, where it lives, how it detaches into a window, the column
widgets it is built from, the EQ thumbnail, and keyboard navigation. What a channel *is* lives in
[`docs/mixer/mixer.md`](mixer.md).

---

## What the mixer shows

Strips, buses, Direct and Master (140 px columns, 4 px apart: `kMixerColumnWidth`, `kMixerColumnGap`). **Nothing else — never an arbitrary module's output.** To put
something in the mixer, make it a channel. A bus IS a strip
([`docs/mixer/sends-and-buses.md`](sends-and-buses.md#a-bus-is-a-channel-strip)), so "buses" here
names a badge and a header badge, not a fourth column widget.

`MixerPanelComponent` renders one `MixerColumnComponent` per strip in track order, then strips with no
track by node id, then Direct, then Master. Each column holds a `MixerFader`
([`docs/mixer/fader.md`](fader.md)), a pan control (the knob and its own value field as one centred group: "L 100", "C", "R 100", `MixerPanValueText`; [value fields](#value-fields)), M and S buttons, a peak meter
([`docs/mixer/meters.md`](meters.md)), an insert list
([`docs/mixer/mixer.md`](mixer.md#inserts-in-a-free-form-graph)) and, on a source column, a compact
send list. **Master's column has the fader, mute button, meter and an insert list, and no pan, solo or
sends** — its list is the post-fader chain between Master and the Rec Tap or Audio Output
([`docs/mixer/mixer.md`](mixer.md#master-inserts)), sized and placed under the header exactly like a
strip's, and `MixerMasterColumn::setColumn()` feeds it from the snapshot. Its column model — ordering,
kinds and queries — is headless, in `Source/Mixer/MixerModel/`.

### The sources badge

What plays into a channel is a small **sources badge** in the column header (`MixerIconButton` with
`Icon::MixerSources`, an arrow running into a bracket), at the right of the name next to the
receives badge, left of Edit on canvas ([icon columns](edit-on-canvas.md#icon-columns)). It shows only on a channel with sources (a feeding track's name, or a bus's feeding strips) that
are not just the channel's own name -- a linked channel named after its one track already says so with the link
glyph. Hovering it shows the full list, "Plays into this channel: Osc 6, Track 2"; the same words are its
screen-reader title and description, and the header's own description lists them too. **There is no row under the
header:** a column without the badge costs nothing, so no column reserves a blank line and every fader stays level on
the shared section layout alone (`MixerSectionLayout` has no source-line geometry).
The badge is a Tab stop; Return or Space selects the channel on the canvas, the same as a click anywhere else on the
header, and its keyboard focus ring is the shared one `AppLookAndFeel::drawDrawableButton` draws.

### The colour dot

Every column kind's header (track strip, bus, Master, Direct) holds the dot's slot at its left, so every name starts
at the same x and the header row reads as one line. Master and Direct have no colour: they paint a **kind mark** in
that slot instead, a speaker on Master and a cable on Direct, in the BUS tag's grey (`MixerColumnHeader::setKindMark`,
`Glyph::Speaker` / `Glyph::Cable`). The mark is a label, not a control: no click, no Tab stop, no screen-reader node
(the column's own title already names it), and no colour stripe. Direct keeps no "Edit on canvas" target, so its name
takes that space. Guard: `MixerColumnHeaderLayoutTest` (in `Tests/UI/Mixer/MixerColourDotTests.cpp`) enumerates every column kind's header height and name x.

The coloured dot at the left of a header is a real button (`MixerColourDot`), not painted swatch. Clicking it, Return
while it has focus, or **C** on the focused column ([strip focus](strip-focus.md#colour)) opens the picker of its source:

- **A channel one track feeds** opens that track's picker -- the very one its Timeline swatch opens
  (`buildTrackColourPicker`, `Source/UI/Timeline/TrackColourPicker.h`, shared by both). A live preview writes the track
  colour with no undo step; the mixer re-tints through the usual `timelineChanged` -> `refreshTrackColours()`
  path, and the track's channel macro follows through `TrackChannelLinkSurface::buildOwnedMacroColourPicker`. Closing
  with no net change restores the colour and records nothing; any other close is **one undo step** (Cmd+Z restores the
  track and the macro together).
- **A bus, a channel two tracks share, an orphan strip** have no single track, so the dot opens the macro they take
  their colour from (`GraphEditor::promptRecolourMacro`, the macro card's own picker).
- **A channel with neither** keeps the dot as a plain swatch: disabled, not a Tab stop, with a tooltip saying so.
  Direct and Master have no colour and show no dot.

The dot is part of the header's drag handle: a press on it that becomes a drag reorders the column and the release is
not a click. Its name is "<channel> colour" and its tooltip "Change this channel's colour".
`MixerPanelComponent::buildTrackColourPicker` is wired by `MainComponent` through
`BottomDockComponent::setOnBuildTrackColourPicker` and copied to the mirror view by `copyWiringFrom`. The picker opens
in a `juce::CallOutBox` anchored on the dot and fades in and out ([popup windows](../layout/animation.md#popup-windows), which
lands at once under the OS's Reduce Motion setting); every colour picker in the app does, the Timeline's included.

**Column colour.** A column's header shows a swatch and a 2px stripe across its top edge in the colour of the
one track that feeds it (the colour the Timeline shows), so a channel and its track match at a glance. A bus, a
channel shared by two tracks and an orphan strip have no single track and keep their macro's colour.
`buildMixerSnapshot` picks the colour; a track colour edit (including the picker's live preview) re-tints the
existing columns in place through `MixerPanelComponent::refreshTrackColours()`, driven from
`MainComponent::timelineChanged`, with no rebuild.

Direct only shows once the graph has an Audio Input or MIDI-in tap for it (`snapshot.hasDirect`),
and Master only shows once a `MasterModule` node exists (`snapshot.hasMaster`) — a brand-new project
has neither, and no strip either, so the panel would otherwise render nothing at all. **FRO299:**
`MixerPanelComponent` shows a muted, centred hint instead whenever `columnEntries_` ends up empty
after a rebuild — a direct child of the panel itself (never `content_`/`viewport_`, so it neither
scrolls nor takes keyboard focus or mouse clicks), naming the controls that are actually reachable
from every mixer placement: the Timeline's own "Add Track" button, and the mixer toolbar's "Add Bus".

**Every column lays out against the panel's shared sections, and the fader is protected first
(FRO298, FRO351).** The Inserts, Sends and EQ rows have one height across every column (see
[Shared sections](#shared-sections)), so faders line up whatever each channel holds. When the column
is too short for every section plus a `MixerColumnComponent::kMinFaderHeight` (56 px) fader --
showing the mixer grows its host to fit, so this happens only once the user makes it shorter
again -- `MixerSectionLayout::resolve()` keeps the fader's minimum
(so the slider itself stays draggable) and takes the shortfall lowest priority first: the EQ row,
then Sends, then Inserts, then the pan knob, identically in every column. The EQ thumbnail draws an accent outline while any band of its EQ is soloed (a 5 Hz poll of the module's solo, repainting only on a change). It only
ever gets empty bounds, never toggled invisible, since `isVisible()` means "has EQ". With plenty of
room every section gets its full shared height and the fader takes the rest.

**Solo always routes through the engine.** The S button calls
`AudioEngine::setChannelStripSoloed`, never the module directly
([`docs/mixer/mixer.md`](mixer.md#solo-is-a-render-time-gate)).

**Every fader, pan and M or S gesture is exactly one undo step.** `MixerFader` binds its slider 1:1 to
the strip's `gain` parameter via `juce::SliderParameterAttachment` and brackets the gesture through
`parameterGestureChanged` to `AppUndoManager::beginGesture`/`endGesture`.

The Mixer's tab key is its place in the tab strip (`Cmd+2` by default, `showDockTab2`): it opens the bottom dock on the
Mixer tab if it's hidden and switches to it; a second press is a no-op — see [**The tab strip**](#the-tab-strip) below for the
dock-wide toggle/show split, the tab order and detach behaviour.

### Reordering columns

A **track strip** column (a strip some track feeds) is dragged by its header, exactly as drawn (name and colour dot included). The cursor stays the arrow until the press becomes a drag, then the grab hand until release; a plain click on the header selects the column, the same shared
[reorder drag](../layout/animation.md#reorder-drag) the dock tabs use: the column follows the pointer
at the spot it was grabbed, lifted (raised wash, 1 px `accent` border, soft shadow), the other track
columns glide aside, and the columns viewport autoscrolls when the pointer nears its left or right
edge (`MixerPanelColumnDrag.cpp`). Under 4 px of travel the press is an ordinary header click
(select on canvas, the view [flying](edit-on-canvas.md) to it; double-click the name to rename); a drag's release is never also a click.

The mixer lists track strips in timeline track order, so a drop **reorders the timeline's tracks
too**: `MixerPanelComponent::onMoveTrack` moves the dragged strip's *first* feeding track to the
timeline index of the first track of the strip it takes the place of. `MainComponent` wires it to
`performTrackEdit(moveTrack)` (one undo step; undo puts both the timeline and the mixer back) and
rebuilds the mixer. Esc cancels with nothing committed. Buses and orphan strips are **not
draggable among the track strips: a **bus** or orphan strip (a strip no track feeds) is dragged the
same way but **only among the other buses**, and a track strip never passes a bus. A bus drop saves the
new order in the view document (`MixerViewDoc::setBusOrder`, the `"mixerView"` key's `"busOrder"` list
of uuids) as one undo step, and `rebuild()` applies it to the snapshot before the columns and the
side pane read it, so both agree; a bus the saved order has not seen yet sorts after the listed ones,
and a hidden bus keeps its place in the list. Without a saved order the buses fall back to `NodeID`
order. Direct and Master never move, and a dragged column is held inside its own group.

### Renaming a channel

Double-click a column's header name, or press F2 / Option+R on the focused column (`MixerPanelComponent::renameFocusedColumn`, also in a detached window), to rename it in place — `MixerColumnHeader`'s `nameLabel_` reuses
the exact `juce::Label(false, true, false)` + `onTextChange` pattern
`TimelineTrackHeaderComponent::nameLabel_` already established for track renaming, so the app's two
"double-click a name to rename it" surfaces behave alike. Direct and Master have no name to rename
(Direct has no node; Master is a `MasterModule`, not a `ChannelStripModule`) and turn the gesture off
outright (`MixerColumnHeader::setRenameEnabled(false)`).

For a strip or bus column, what a commit actually renames depends on whether the column is already
boxed in a macro:

- **Boxed in a macro** — the column's name already comes from the macro
  ([`docs/macros/macros.md`](../macros/macros.md)), so the rename goes to the macro
  (`MacroGroupController::renameMacro`), the same path a macro card's own rename uses (and which
  itself keeps a linked track's name in sync in the same undo step,
  [`docs/timeline/tracks.md`](../timeline/tracks.md#the-channel-chip)). The strip's own name (below)
  is never also written — one name per column, not two competing ones.
- **Not boxed** — the rename writes `ChannelStripModule`'s own persisted name (FRO225,
  `setStripName`/`getStripName`), serialized in the strip's trusted extra state
  (`"name"`) so it survives save/load and presets exactly like `"shape"`/`"solo"`/`"isBus"` do. Empty
  (unset, the default, and every strip created before FRO225) falls back to today's column-name rule
  — the track-walk name, or `"Channel N"`/`"Bus N"` — unchanged. A track preset's own capture
  (`TrackPresetManager::extractTrackPreset`) scrubs `"name"` the same way it scrubs `"solo"`/`"isBus"`/
  `"sends"`: the SOURCE strip's identity must never rename whatever channel the preset is applied to.

The strip's own name is also what `docs/mixer/stem-export.md#stem-naming` prefers ahead of its
track-walk rule, so renaming a channel here renames its stem file too.

## The tab strip

Four views (Canvas, Timeline, Mixer, Controllers) share two places: one sits in the main area
(`mainView`, the canvas unless one was swapped up), the others are tabs in one drag-reorderable strip. `BottomDockTabModel`
holds the order, a permutation of all four persisted as `bottomDockTabOrder` (default
`"timeline,mixer,midiRemote,canvas"`; a saved three-entry order gains `canvas`), and the main view,
whose slot stays hidden. `setMainView(B)` swaps B's and the old main view's slots, so the view coming
down takes B's place; the Timeline, Mixer (Tab placement only) or Controllers host moves into the main area
([main view](../layout/chrome.md#the-main-view)), where the Mixer never grows the panel height. The swap icon on each tab does this ([below](#the-tab-strip)); the choice is
remembered ([settings](../layout/chrome.md#panel-collapse-and-persistence)). In Own panel or Window placement the Mixer has no tab or swap icon, and a saved Mixer main view waits (Canvas stands in) until the Tab placement returns.

- **One toggle, four shows.** `Cmd+J`/the toolbar button (`toggleBottomPanel`) is the only thing
  that opens or closes the whole dock; it reopens on whichever tab (`bottomDockActiveTab`) was last
  active. `Cmd+1`/`Cmd+2`/`Cmd+3` (`showDockTab1`..`3`, the tab at that place of the strip;
  `MainComponent::showBottomDockTab`) each only show their tab — opening the dock first if it
  was hidden, otherwise just switching — and never close it; Cmd+0 focuses the view in main. `Opt+Cmd+1`-`3` swap a tab in (below).
- **Drag to reorder.** Pressing a tab button captures, once and in dock coordinates, the offered
  tabs' extents and the grab offset inside the pressed tab (`BottomDockComponent::beginTabDrag`);
  the gesture is the shared [`ReorderDragAnimator`](../layout/animation.md#reorder-drag) behaviour.
  Past a 4 px threshold the dragged tab is drawn "lifted" (`BottomDockComponent::paintOverChildren`):
  it follows the pointer at exactly `pointer.x - grab offset`, 4 px above the strip row, in the shared
  `paintReorderLift` look (`surfaceHi` fill, 1 px `accent` outline, soft shadow, 95% opacity, easing in with the
  lift); the other tabs glide aside (160 ms) and the gap shows a 1 px dashed `border` outline (its swap icon hides). **The order does not change while dragging.** On release
  it is applied and persisted in one go and the lifted tab settles into its slot (140 ms); the keys
  follow the places (Cmd+1-3 show, Opt+Cmd+1-3 swap), so the dragged tabs re-key. Esc returns the tab and commits
  nothing. A plain click (under the threshold) still fires `onClick`; a drag does not.
- **The swap icon.** Every offered tab, the Canvas tab included, ends in a 22 px `IconButton` (`Glyph::Swap`, the
  tab's height less its content inset on each side, so the focus ring never touches it) named "Show <View> in the main area" (View: Timeline, Mixer, Controllers,
  Canvas); the tooltip reads "Shift + Return or <bound key>" (modifiers are the Mac symbols on macOS) (Shift+Return on the focused strip; `Opt+Cmd+1`-`3` by default, `swapDockTab<N>ToMain`, by place). It sits in a right-aligned icon row inside the tab (the detach icon sits on its left), and the label
  ellipsises before the icon goes: the tab hands `AppLookAndFeel::kTextInsetRightProperty` the row's width plus its content inset (and `kTextInsetLeftProperty` the inset). A click is
  `swapTabToMain()`: `setMainView()`, then the view that went up is the active tab, and `onMainViewChanged` has
  `MainComponent` lay the main area out again. It is disabled ("<View> is open in its own window") while that view has
  its own window, which also takes the tab out of the strip. The icon is a button inside the tab's radio element and
  not a Tab stop (the strip stays one); Shift+Return on the strip presses the active tab's icon, which shows the
  focus ring while Shift is held on the focused strip.
- **The detach icon.** Every tab but Canvas has a `Glyph::Detach` `IconButton` left of the swap icon, named "Detach <Tab>
  to its own window"; Option+Return on the strip presses it (ring while Option is held; the tooltip names the key). A click
  runs `toggleTabDetach(tab)` for THAT tab (Mixer in "both" mode toggles its mirror). Esc or Cmd+W in the window docks the
  panel again (after app shortcuts and the panel's controls; fixed keys), Cmd+1/2/3 raise and focus it (mirror open: raise
  the mirror, focus the docked copy), and tabs glide in and out ([animation](../layout/animation.md#bottom-dock-tabs)).
- **A detached tab leaves the strip.** `BottomDockComponent::isTabOfferedInStrip` excludes the main
  view, a tab detached to its own window (the canvas has no host and never detaches) and a Mixer
  disabled by the Own-panel/Window placement; `applyTabVisibility` picks a fallback —
  the active tab if it's still offered, else the first offered tab in strip order — every time
  visibility is recomputed, so a detach (or `setMixerTabEnabled(false)`) never leaves the dock
  showing nothing. `MainComponent` hides the whole dock only once `hasAnyVisibleTab()` goes false and reopens it the
  moment a redock brings it back true (`bottomDockAutoHiddenByEmptyTabs_` marks that auto-hide, never a Cmd+J close).
  The main view's own panel detaching suspends it: the Canvas takes the main area ([main view](../layout/chrome.md#the-main-view)); the **Detach Main View** command (`detachMainView()`) does it from the main area.
- **App-wide shortcuts still reach a detached tab's own window.** `MainComponent::keyPressed` is otherwise
  unreachable from a separate top-level `DetachedPanelWindow` (see [**Per window keyboard focus**](#per-window-keyboard-focus));
  `DetachedPanelWindow::onAppShortcut`, wired through `DetachablePanelHost::onAppShortcutFallback`, retries them, with
  no global key monitor that would steal keys a hosted plugin's own window should get first.

## Placement and detachable windows

Panel placement is a **Preferences setting** with three options: **Tab beside the Timeline**
(default), **Own panel**, or **Window**.

**Why a tab as the default.** It puts the mixer where the bottom dock already is, with no second dock or window
to manage; the other two stay available as settings.

Whichever is chosen, detaching a panel into its own window is **one mechanism shared by Timeline and Mixer**, the
same code path for both. The reference is the hosted-plugin pattern, `Source/Plugin/Hosting/HostedPluginEditorWindow.{h,cpp}`,
including its `addToDesktop=false` path, **the headless-testable seam** that builds a window with no real desktop
window.

The detach control is **icon-only**, tooltip "Open in window". A detached window has **no header strip**: the panel fills it and
the window title names it. The way back is the **Dock back** button (`DockBackButton`, `Icon::ActionDockBack`, an arrow into a
window), handed to the panel only while detached through the `DockBackSlot` interface (`DetachablePanelHost::setDetached`) and
shown at the right end of that panel's own toolbar: the Mixer toolbar, the Timeline transport row, the Controllers (MIDI Remote)
toolbar. Docked toolbars lay out exactly as before, and no toolbar control overlaps the button at the panel's minimum width.
Tooltip "Dock back  (Esc)", screen-reader title "Dock back", Tab-reachable with the shared focus ring; Esc and Cmd+W close
the window the same way. The canvas opens in the same window type with no host, its tab staying in the strip: [the canvas window](../layout/chrome.md#the-canvas-window).

**In the plugin build a detached window sets its OWN `LookAndFeel` instance, never `Desktop::setDefaultLookAndFeel`**
(process-global inside the host; `Source/UI/CLAUDE.md`). Keyboard focus is scoped per window.

### The three placements

The mechanism is `Source/UI/Layout/DetachablePanelHost/` (`DetachablePanelHost` plus
`DetachedPanelWindow`): a slot that moves a panel **by reference** — never copied or rebuilt —
between its dock and a `DetachedPanelWindow`. `BottomDockComponent` owns three hosts,
`timelineHost_`/`mixerHost_`/`midiRemoteHost_`, each wrapping the SAME `TimelinePanelComponent`/
`MixerPanelComponent`/`MidiRemotePanelComponent` instance it already held, so scroll, zoom and
selection survive a detach untouched. `midiRemoteHost_` is always Tab placement (no Own-panel/Window variant, so no
row in the table below).

`synth::ui::MixerPlacementController` (the one collaborator `MainComponent.h` adds for this) moves
`mixerHost_` between its three homes:

| Placement | Mixer lives | Bottom dock | Detach state |
|---|---|---|---|
| Tab (default) | `BottomDockComponent`'s own tab strip | unaffected | tab-strip button |
| Own panel | `MixerPlacementController` itself, a second independent bottom strip below the bottom dock; slides, resizable | unaffected | its own header (embedded=false) |
| Window | a `DetachedPanelWindow`, opened on first reveal, never eagerly at launch | unaffected | `mixerHost_` stays parented and hidden inside the dock until revealed |

### Detach mode: move or both places

FRO336 adds a second, orthogonal Preferences setting: **"When a panel opens in its own window:"
Move it there** (default) or **Show it in both places** (`detachedPanelBothPlaces`, "move"/"both" —
`BottomDockComponent::usesMixerMirrorForDetach`). It only changes what the Tab placement's own
tab's detach icon (above) does for the **Mixer** tab; Timeline/Controllers, and Mixer's own
Own-panel/Window placements, always move (see `usesMixerMirrorForDetach`'s own guard).

**Why "both" needs a second instance, not a second parent.** A `juce::Component` has exactly one
parent, so the reparent-by-reference mechanism every other detach uses (above) can only ever show a
panel in ONE place. "Both" is `synth::ui::MixerMirrorController` (`Source/UI/Mixer/`): a SECOND
`MixerPanelComponent`, configured against the SAME `AudioProcessorGraph`/`TimelineDoc`/`MacroSet`/
`AppUndoManager`/`GraphEditor`/`AudioEngine` the docked `mixer_` already uses, opened lazily in its
own `DetachedPanelWindow` (built directly, not through a second `DetachablePanelHost` — there is
nothing to dock the mirror INTO). `mixerHost_` itself never detaches while this is in play: the tab
stays in the strip and active, exactly what makes this "both places" rather than "moved".

**Fader and pan positions sync for free.** Both views' `MixerFader` / pan
`juce::SliderParameterAttachment` bind to the SAME live `juce::AudioParameterFloat`, and JUCE
notifies every registered listener on a parameter change regardless of which attachment wrote it. A
drag gesture bracketed from EITHER view still produces exactly one undo step:
overlapping `beginGesture`/`endGesture` pairs share one capture, which the first opens and the last to end
records, so the other view's own parameter listener adds no step (`BottomDockMixerMirrorTests.cpp` pins this with a real synthesized drag on one
view and an edit-serial assertion). **Mute/Solo/pan-law also sync live**, through a separate,
explicit path: `MixerColumnComponent`/`MixerMasterColumn::onLiveStateChanged` fires at the end of a
real interactive toggle/pick (never a rebuild-driven state application), bubbles to
`MixerPanelComponent::onLiveMixerStateChanged`, and `BottomDockComponent`/`MixerMirrorController`
cross-wire each instance's signal to the OTHER instance's `refreshLiveMixerVisuals()` — the same
cheap per-strip/Master refresh (no rebuild) FRO253 already used for a hardware MIDI Remote solo
press, now reused and broadened rather than a bespoke mirror-to-dock ping
(`BottomDockComponent::refreshLiveMixerVisualsEverywhere()`). `BottomDockMixerMirrorTests.cpp` pins a
real click on one view's M button updating the other's, the pan-law label staying identical after a
menu pick in either view, and an undo of a mute restoring both (the undo case needed no new
mechanism — it is a graph-snapshot restore that already reaches both views through the unbind/rebuild
hooks below). Inserts/sends/renames sync the same way they always did, through the pre-existing
`onGraphMutated` -> `rebuild()` path, which `copyWiringFrom()` already carries across. Meters use
their own `MeterReader::MixerMirror` latch slot (`Source/Mixer/PeakMeterLatch.h`) so the two views'
polls never race each other's consume-on-read peaks.

Pan-law's own **undo** restore is a separate, pre-existing, single-view limitation unrelated to this
mechanism: `MixerPanLawAction` (`AppUndoManager.cpp`) has no restore-notification hook at all, so
undoing/redoing a pan-law change only reaches a view's own label the next time something else
rebuilds it (e.g. `MixerMasterColumn::setColumn()`, called on every mixer rebuild, now also re-reads
the engine's current law for exactly this reason — a rebuild must never leave the label stale either).

**Every mixer-view-wide seam reaches the mirror too, when one is open**:
`BottomDockComponent::unbindAllMixerViews()`/`rebuildIfStaleMixerViews()` (Source/UI/CLAUDE.md's
mixer-unbind invariant — MainComponent wires these, not `getMixerPanel()` directly, to
`GraphEditor::onBeforeDetachAllModuleComponents`/`onGraphStructureChanged`), `rebuildMixer()`,
`refreshMeters()`, and the theme re-skin pass (`refreshMixerMirrorWindowTheme()`). A fresh mirror
copies every callback/pointer MainComponent wires directly onto a panel instance — MIDI-learn
requests, the MIDI Remote doc, the `ShortcutManager` — via `MixerPanelComponent::copyWiringFrom()`,
so its own right-click menus resolve the same way the docked panel's already do (the MIDI-learn
"armed" glow itself still only shows on whichever panel `MidiLearnController::setMixerPanel()` was
pointed at — the docked one — a known, accepted visual-only gap).

**Live preference changes.** `BottomDockComponent::applyDetachBothPlacesPreference()` re-reads the
key on every settings-file write (`MainComponent::changeListenerCallback`, alongside
`mixerPlacement_.applyPlacementPreference()`) and transitions whatever is currently open: switching
TO "both" while the real host is detached redocks it, reactivates the Mixer tab, and opens a mirror
in its place; switching back to "move" while a mirror is open closes it and detaches the real host
instead — restoring the exact FRO333 "a detached tab leaves the strip" behaviour. Scoped to Tab
placement (`mixerTabEnabled_`): a mirror is closed outright if the placement itself changes to
Own panel/Window (`setMixerTabEnabled(false)`), since those placements have their own, unrelated
detach state.

**In Tab placement neither host draws its own header** (`setEmbeddedHeader(true)`): the dock's
33 px tab strip (`BottomDockComponent::kTabStripHeight`) carries each tab's own detach icon, and the header
(a "Dock back" button) is gone: the DETACHED window shows the panel alone, and its toolbar carries "Dock back".

**The dock resizes from every tab** (FRO231). One `synth::ui::PanelResizeHandle` lives on the
dock's own top edge, so every tab resizes the dock like the Timeline does. It overlaps the top 5 px of the tab strip (the strip stays 33 px; tab buttons are laid out below it, so a grab never lands on one) and
reports the total dock height through `BottomDockComponent::onResizeHeight` /
`onResizeHeightCommitted`. The dock carves nothing for the Mixer: `Add Bus`/Reset Meters live in the
mixer panel's own [toolbar](#the-toolbar), so the tab strip's width split never depends on the
active tab and every tab gets the full content height. The rules (clamp, persistence, live relayout) are in
[`docs/timeline/timeline.md`](../timeline/timeline.md#panel-height); Own-panel placement is a
separate strip with its own handle, below.

**"Own panel" slides, is resizable and remembers its height** (FRO231), all inside
`MixerPlacementController` so `MainComponent` holds no extra member for it:

- **Slide.** Toggling (`revealOrToggle()`) moves the strip's own `PanelSlide` fraction with the same
  190 ms ease as the dock (`docs/layout/animation.md`). It is visible for the whole slide, including
  the closing one, so `isOwnPanelShowing()` (meters, focus region) is true throughout. Choosing the
  placement in Preferences, or launching in it, snaps it open with no animation.
- **Height.** `mixerOwnPanelHeight` (absent = `kOwnPanelMinHeight` = 220, which is also the
  minimum), clamped to `[220, max(220, 3/4 of the window - what an open dock keeps)]`
  (`MixerPlacementController::clampHeight`). The stored value is the user's wish and is re-clamped
  at read time, never rewritten by a layout pass, so it comes back when the window grows or the
  dock closes. Persisted once per drag, on mouse-up, and never for a click that did not move.
- **Handle.** A `PanelResizeHandle` (`ownPanelResizeHandle`) on the strip's own top edge; the hosted
  panel with its header starts 5 px below it. Dragging calls `setOwnPanelHeight()` and asks
  `MainComponent` to lay out through `onLayoutNeeded`.
- **Sharing the window with the dock.** `MainComponent::resized()` carves the Own panel first (it owns
  the bottom edge), then gives the dock `min(its height, max(its minimum, 3/4 of the window - the Own
  panel's carve))` — local to the layout pass, the dock's stored/persisted height is untouched.

**Preference changes apply live.** `MixerPlacementController::applyPlacementPreference()` runs once at
launch (`MainComponent::wireTimelinePanel`) and again on every settings-file write
(`MainComponent::changeListenerCallback`'s existing `ChangeListener` path, the same one
`applyNaturalScrollingPreference` uses). **It is idempotent against its own current state, except its
very FIRST call**, which always runs `applyPlacement()` even when the persisted value already matches
the Tab default `placement_` starts at: `MainComponent::addCanvasAndPanels()` calls
`addAndMakeVisible(mixerPlacement_)` before `wireTimelinePanel()` ever runs, making the strip visible
unconditionally regardless of placement, so Tab/Window placement's own `hideStripAtRest()` (which
`setVisible(false)`s it) has to run at least once or the strip's `isVisible()` stays wrongly true
(zero-height, so harmless to look at, but wrong, and a stale flag `isOwnPanelShowing()` relies on).
Every later call stays idempotent, so a `DetachedPanelWindow`'s bounds-persist-on-drag — which fires
that same broadcast — never does real work.

`MainComponent::isBottomDockVisible` and the persisted `bottomDockVisible` key open and close the
whole dock, any of its tabs, while `BottomDockComponent`'s own `bottomDockActiveTab` key persists
which tab is showing (`"timeline"` default, or `"mixer"`/`"midiRemote"`) — see
[`docs/timeline/timeline.md`](../timeline/timeline.md#docking-toggle-and-the-bottom-dock).

### Per window keyboard focus

Shift+F10 (Open Context Menu, see [`control/shortcuts.md`](../control/shortcuts.md#open-context-menu)) on the
focused column opens the same menu a right-click on its header does (Pin left / Pin right / Unpin, plus Duplicate Track on a strip fed by exactly one track), placed at
the column. `MixerPanelComponent` is the provider because it is the single focusable leaf; both paths call
`showChannelMenu`.

`MainComponent::keyPressed` is the sole Tab dispatch point and is unreachable from a separate
top-level window, so **`DetachedPanelWindow` resolves Tab and Shift+Tab itself** against its OWN
one-region `FocusRegionRegistry`, via the shared `synth::ui::resolveFocusCycleKeyPress()`
(`Source/UI/Layout/FocusRegion.h`) — the same action-id-to-direction translation `MainComponent`'s own
command table uses. Two independent registries never cross-resolve.

`MainComponent`'s own registry **drops a region while its panel is detached**:
`registerFocusRegions()` is split into a one-time `addFocusChangeListener` call plus
`rebuildFocusRegions()` (clear and re-add, wrapping the `"timeline"` `addRegion` call in
`!bottomDock.getTimelineHost().isDetached()`), re-run via
`BottomDockComponent::onPanelDetachStateChanged` after every detach and redock.

### Creating the native window

`DetachablePanelHost::setCreatesNativeWindows(bool)` decides whether a detach produces a real window:
**false is the default, and every headless test's value**, leaving `setDetached(true)` a pure
reparent; **true** — set once, right after construction, by `Main.cpp`'s `MainWindow` and
`PluginEditor.cpp`'s `AgentSynthPluginEditor`, the app's and plugin's only real `MainComponent`
construction sites — makes `setDetached(true)` call `window_->addToDesktop()`, additionally gated on a
primary display existing for a genuinely headless runner, **before** `setVisible(true)`.

**Why the explicit `addToDesktop()` call is required.** JUCE creates a native peer from a
`TopLevelWindow` **only** via its own constructor's `addToDesktop=true`, via
`recreateDesktopWindow()`/`lookAndFeelChanged()` when a peer already exists, or from an explicit
`addToDesktop()` call — **never from `setVisible()` alone**. Calling only
`setVisible(true)` plus `toFront(true)` therefore removed the panel from the dock and put no window on
screen at all, while clicking again redocked correctly, because the redock path never touches the
desktop. `DetachedPanelWindow`'s already-restored or centred-default bounds survive the promotion
unchanged, since `Component::addToDesktop()` positions the peer from the component's current bounds,
never a native default.

The hosted-plugin editor window carries the identical rule:
`HostedPluginWindowManager::setCreatesNativeWindows(bool)`, false by default and in every headless
test, true from the same two real construction sites, making `openEditorFor()` call
`window->addToDesktop()` before `setVisible(true)`.

### Restored window bounds

**`DetachedPanelWindow::restoreBoundsOrDefault()` runs the parsed rect through
`isPlausibleRestoredBounds()` before trusting it**: reject, and fall back to the centred-default path,
when the rect is smaller than a plausible real window (under 320x240) or does not intersect any
currently connected display — skipped on a genuinely headless runner with zero displays, where there
is nothing to validate placement against.

**Why this guard exists.** A headless test that detached a panel against a REAL `MainComponent`, with
no `ApplicationProperties` override, wrote `persistBounds()`'s bounds straight into the real, on-disk
`Agent Synth.settings` file every shipped build reads. That let a 128x128 rect — JUCE's own
`ComponentBoundsConstrainer` default minimum, never a size a real drag produces — leak into
`mixerWindowBounds`/`timelineWindowBounds`, and the next real launch restored it verbatim: a Mixer or
Timeline window pinned to the screen edge at 128x128 instead of the centred default.

**The matching test-side rule: every test that builds a real `MainComponent` and detaches a real
panel wraps itself in a `PersistedKeysGuard` for the affected keys** — the same
snapshot-and-restore idiom `E2EWorkflowTests.cpp`/`FocusArbitrationTestFixture.h` already use for
other real-settings-file keys — so a test run can no longer change a developer's or CI's actual
persisted window geometry.

### A detached window follows the theme

`DetachedPanelWindow::lookAndFeelChanged()` calls
`setBackgroundColour(colors.bg0.overlaidWith(colors.surface))` whenever `getLookAndFeel()` resolves
to a real `synth::theme::AppLookAndFeel` (the same `dynamic_cast` idiom
`DetachablePanelHost::applyIcon()` uses) — the same `surface` token the mixer's own column and
insert-list `paint()` overrides read, laid over the opaque page colour. A "glass" theme's `surface`
is translucent, and a top-level window filled with it directly let the OS window backing show
through as flat light grey (FRO228); an opaque `surface` overlays to itself.
`setLookAndFeel()` fires this synchronously, so it applies at construction, on any later theme swap,
and once more harmlessly as the destructor clears it. Passing `juce::Colours::darkgrey` to
`juce::DocumentWindow`'s background argument unconditionally instead showed flat stock-JUCE grey in
any area the hosted panel does not paint, such as an empty Mixer.

**`Content` needs no `paint()` override of its own**, because
`ResizableWindow::setBackgroundColour` fills the whole window behind `Content`, so a hosted panel's
unpainted area already falls through to the corrected colour.

**FRO228: two confirmed null/stale-`LookAndFeel` gaps, found while chasing a manual accessibility
pass's report of a detached Mixer/Timeline rendering flat light grey.** `DetachedPanelWindow` itself
was already correct given a real, live `lookAndFeel*` argument (`DetachedPanelWindowTests.cpp`'s
pre-existing `BackgroundColourMatchesThemeSurfaceWhenLookAndFeelProvided` already covered it), so
the grey has to come from somewhere the pointer it's handed is null or stale:

1. `MainComponent`'s delegating/test constructor (the one every `MainComponent*Tests.cpp` call site
   uses) assigned `ownedLookAndFeel`/`lookAndFeel` in the constructor **body**, but `bottomDock`'s
   own in-class member initializer (`MainComponent.h`) captures `lookAndFeel`'s value while THAT
   list is still being evaluated — before the body ever runs. Every `DetachablePanelHost` (and so
   every `DetachedPanelWindow` it later builds on `setDetached(true)`) built through that ctor ended
   up holding a permanently null `lookAndFeel_`, even though `getLookAndFeelForTest()` looked correct
   immediately afterwards. Confirmed and fixed by moving `ownedThemeManager`/`ownedLookAndFeel`/
   `themeManager`/`lookAndFeel`'s initialization into that constructor's own member-initializer
   list, ahead of `bottomDock` in declaration order. The app's/plugin's own real constructors
   (`Main.cpp`, `PluginEditor.cpp`) already set `lookAndFeel(&lf)` in their own init lists, ahead of
   `bottomDock`, so this specific gap was confined to the test/delegating path — but every headless
   test detaching a panel was exercising a permanently unthemed window until now.
2. `MainComponent::changeListenerCallback`'s theme-switch re-skin pass only ever called
   `getTopLevelComponent()->sendLookAndFeelChange()` — a detached Timeline/Mixer/Controllers window
   is its OWN separate top-level `Component`, so that broadcast never reached it. A theme switch made
   while a panel was detached left its background (and header icon) on whichever theme was active
   when the window was last (re)built — a second, independently reachable way to end up staring at
   the wrong surface colour. Fixed by `DetachablePanelHost::refreshDetachedWindowTheme()`, called on
   all three hosts from the same re-skin pass, right after the existing broadcast.

**FRO967: the detached window has no header, so there is no header button to re-tint.** `DockBackButton` re-applies its
own icon (`Icon::ActionDockBack`, tinted `textMuted`, hover `textPrimary`) from its `lookAndFeelChanged()` and
`parentHierarchyChanged()`, so it is correct on whichever toolbar adopts it. The Mixer's second window (`MixerMirrorController`)
owns its own `DockBackButton` and hands it to the mirrored panel the same way.

## Unbinding before a graph change

**A UI object holding a raw pointer into one graph node must let go of it before that node's processor
is freed.** Every graph-replacing mutation funnels through
`GraphEditor::detachAllModuleComponents()`, which fires `onBeforeDetachAllModuleComponents` at its
top; `MainComponent` wires that to `MixerPanelComponent::unbindAllColumns()`, which unbinds every
strip column's and Master's fader, pan, mute, solo, meter and EQ thumbnail and clears their raw
pointers **without destroying anything** (`MixerColumnComponent::unbindFromGraph()` /
`MixerMasterColumn::unbindFromGraph()`, both idempotent and null-safe, like `MixerFader::unbind()`).
An undo or redo that frees only some nodes goes through `GraphEditor::detachModuleComponentsFor()`
instead, which fires `onBeforeDetachModuleComponentsFor(doomed)`; `MainComponent` wires that to
`MixerPanelComponent::unbindColumnsFor()`, which unbinds only the strip columns bound to a doomed node
(`MixerColumnComponent::bindsAnyOf`: the strip and its inserts) plus Master, so the rest stay bound.
`~MainComponent()`'s own `detachAllModuleComponents()` call, already ordered before
`audioEngine.shutdown()`, covers the same teardown hazard for free.

### A rebuild keeps the columns that did not change

A hidden panel (its tab not showing) does no rebuild work: `rebuildIfStale()` and `rebuildWhenShown()` (what
`BottomDockComponent::rebuildMixer()` calls) only record that a stale check or a rebuild is due, and
`visibilityChanged()` runs the one that is due when the panel shows again. A detached panel stays visible, so it is never
held back. `rebuildIfStale()` hands the snapshot it compared to the rebuild instead of building it twice.

`MixerPanelComponent::rebuild()` builds a fresh snapshot but re-creates only the strip columns it has to
(`MixerPanelColumnReuse.cpp`): a column is **kept** when it is still bound and everything it was built from is equal
-- its `synth::MixerColumn` and sources line (`MixerColumnComponent::showsColumn`, every field compared) and what the
panel decided for it (colour dot editable, zone). Re-creating every column made a knob undo, a duplicate and its undo
grow with the number of channels. Rules that keep a kept column right:

- **Everything `setColumn()` shows comes from the column and the sources line.** A new field drawn from the graph or
  the doc goes into `MixerColumn` (so a change to it rebuilds the column), never read on the side in `setColumn()`.
- A kept column's controls follow parameter changes through their own listeners; mute and solo are module state with
  no listener, so a kept column re-reads them (`refreshMuteSoloVisual()`). Meter ballistics, the clip readout and an armed MIDI Learn outline carry on.
- `refreshTrackColours()` re-tints in place and records the colour as shown, so the next rebuild keeps the column.
- An unbound column is never kept: `unbindAllColumns()` makes the next rebuild re-create every column.

`MixerPanelIncrementalRebuildTests.cpp` counts the columns built (`getStripColumnsBuiltForTest()`): none for a knob
undo, one for a duplicate, none for its undo.

**Canvas edits refresh the mixer at once (FRO737).** A cable patched on the canvas rebuilds no components, and a module
added or deleted reaches only `GraphEditor::onGraphStructureChanged`, whose catch-all never ran a full mixer rebuild, so
an insert patched between an oscillator and a VCA used to show only after an unrelated mixer action. Both now call
`rebuildIfStale()` (through `BottomDockComponent::rebuildIfStaleMixerViews()`, so the mirror follows): from
`onGraphStructureChanged` and from the undo manager's broadcast, which every recorded edit, undo and redo sends. It
rebuilds when the columns are unbound or a fresh snapshot differs from the one the last `rebuild()` laid out
(`snapshotShown_`), and otherwise costs one snapshot build and compare.

A column that arrives with an added or duplicated track grows in the same way, forward (`armColumnInsertMotion`, set by
`MainComponent::TrackGrowInScope`). A column that leaves the scrolling group (the undo of Add Track or Duplicate Track) also shrinks away toward its centre
and the columns after it close up, and the redo that brings it back makes room, grows it back and fades an outline around
it: `MixerPanelColumnMotion.cpp` pictures the scrolling group before the change (`noteColumnsLeaving`) and plays the
picture over the finished rebuild (`finishColumnChange`). A deleted track's own channel leaves the same way, in step
with its row, and comes back with Cmd+Z; a column that only moves (a pinned one, a drag) lands at once
([delete and undo](../layout/animation.md#delete-and-undo-animation)).

**FRO133 (right-click MIDI Learn on the mixer, [`docs/control/midi-remote-ui.md`](../control/midi-remote-ui.md#right-click-midi-learn--coverage))
adds one more thing to this list.** Both `unbindFromGraph()` methods above also clear a small MIDI
Learn registry (`MixerColumnComponent`'s own `midiLearnableEntries_`, `MixerMasterColumn`'s own
`midiLearnableFaderParam_`) — each entry's `param` is the exact same kind of raw
`juce::RangedAudioParameter*` into a graph node that the fader/pan/mute bindings above exist to
protect, just read by the right-click menu and the mapped-badge paint instead of a
`SliderParameterAttachment`. Rebuilt by the next `rebindControls()`/`setNodeId()`, same lifecycle as
everything else this section covers.

**FRO292: the same right-click menu leads with "Automate '<Param>'"** on the fader, pan and send
knobs (Mute and Solo are not automatable lanes). It fires `GraphEditor::onAutomateParameterRequested`
— the route a canvas knob's own right-click uses — so `MainComponent::automateParameter` creates the
lane and shows it under its track in the timeline. **FRO350:** it also switches the bottom dock to the Timeline
tab (`showBottomDockTab`, so a detached Timeline window is brought forward instead) and selects the new
lane. It is offered even when no Controllers host is wired.

### Automation markers

A fader, pan or send knob whose parameter has a lane on the timeline shows the same small marker as a module card
([`layout/module-card.md#automated-marker`](../layout/module-card.md#automated-marker)): a short slanted line with a dot
at each end, at the control's **top-left**, where the violet MIDI-mapped dot keeps the top-right. A column asks
`GraphEditor::onQueryAutomatedParamsForNode` (which `MainComponent` answers from the timeline doc) on its existing
10 Hz meter tick (`MixerColumnAutomationMarker.cpp`, `MixerMasterColumnAutomationMarker.cpp`); the master fader does
the same. The marker fades in over 160 ms and out over 110 ms, the control's tooltip gains an "Automated: <parameter>"
line, and its screen-reader description says "Automated" for as long as the lane exists. Tests:
`MixerAutomationMarkerTests.cpp`.

**Why a pre-restore hook rather than relying on the rebuild.** A graph-structural undo or redo, New
Patch, Open, or an AI patch apply freezes the affected `ChannelStripModule`/`MasterModule` nodes'
parameters, and `MixerPanelComponent::rebuild()` is reached from the AFTER-restore hook
(`reconcileTimelineAfterGraphChange()`) — so the stale column was destroyed *after* the restore had
already freed what it pointed at, and `~MixerFader` to `unbind()` to
`AudioProcessorParameter::removeListener()` ran on freed memory. That surfaced as a Linux CI hang:
exit 124 plus SIGABRT, a deadlock inside `CriticalSection::enter` on freed memory, with macOS and
Windows passing only by luck.

**Every single-node removal path needs the same seam, or a liveness check.**
`GraphEditor::deleteSelection()` (a canvas Delete, `deleteMacroAndMembers`),
`requestDeleteModule()` (a card's own delete button and its "Delete Module" item) and
`replaceModule()` (the "Replace with..." picker, offered for every module except the singleton Audio
Input and Output — so it reaches a `ChannelStripModule`, and a `MasterModule`, which is deliberately
kept out of every collapsed macro and is therefore always individually addressable) all fire
`onBeforeDetachAllModuleComponents` immediately before their `graph.removeNode()`.

**A live single-insert removal from the mixer's own row menu is a different path.**
`MixerInsertList::removeRow()` calls `graph.removeNode()` directly — synchronous, freeing the
processor immediately — and only *afterwards* does that mutation's `onMutated` bubble into
`MixerPanelComponent::rebuild()`, which is what would destroy the column's thumbnail: too late to
save it from a stale pointer, and `onBeforeDetachAllModuleComponents` never fires for this path at
all. `MixerInsertList::onBeforeNodeRemoved` (fired from `removeRow()`, with the node about to be
freed, before `graph.removeNode()`) is the caller-side hook, and `MixerColumnComponent` wires it to
unbind the thumbnail whenever the node being removed is the one it is bound to.

**Belt and braces, because chasing every present and future call site is not a strategy.**
`setEqModule()` also takes the owning graph and `NodeID` (`MixerColumnComponent` always has both), and
`detachListeners()` checks the node is still actually in the graph before touching the module at all —
if it is already gone, its parameters died with it and there is nothing left to call
`removeListener()` on. That check is what keeps the thumbnail safe on a call site nobody has hooked
yet.

**`MixerFader::parameterValueChanged` must not capture a raw `this` in a
`MessageManager::callAsync` lambda** — a queued callback can fire after the fader is destroyed by a
graph rebuild or a panel rebuild. It uses a `juce::Component::SafePointer`, this codebase's standing
convention for the pattern.

## The toolbar

`MixerPanelComponent` owns a 32 px `MixerPanelToolbar` (`MixerPanelComponent/MixerPanelToolbar.{h,cpp}`)
along its top edge, so the row belongs to the panel and follows it into every placement: the docked
tab, the Own panel and a detached window (the columns get `panel height - 32`, see
`requiredPanelHeight()`). It sits outside the horizontally scrolling viewport, so it stays put while
columns scroll, and it is shown even with no columns -- `Add Bus` is how an empty mixer gets its first
bus.

- **Far left: the side-pane button.** Shows and hides the panel's [side pane](#side-pane-zones-and-visibility)
  (a sidebar glyph, on the accent while the pane is open); Cmd+Shift+B does the same.
- **Left, after it: Inserts / Sends / EQ toggles.** Compact [neutral chips](../layout/chrome.md#neutral-chips), 20 px
  high in the 32 px bar: icon and name in one chip, the accent while on, the focus ring inside the chip. On means the section is shown. A click calls `MixerSectionLayout::toggleHidden` -- the same commit and
  persist path a hidden section's strip uses. The layout stays the source of truth: the toggles are re-read
  from it after every layout change (`MixerPanelToolbar::refresh()`), so clicking a column's
  collapsed strip flips the toggle back on. Their accessible names are "Inserts", "Sends" and "EQ"
  with the toggle state; the tooltip says "Hide Sends" / "Show Sends" plus the current binding. With the
  mixer focused, **Ctrl+I / Ctrl+S / Ctrl+E** (Ctrl+Alt+letter on Windows/Linux) do the same, rebindable
  in the Mixer shortcut category ([shortcuts](../control/shortcuts.md#mixer)).
- **Right: All EQs, Reset Meters and Add Bus.** "All EQs" opens [the All EQs window](../layout/visualizers.md#opening-the-window) on the selected channel. Inline `ToolbarButton`s too, all [neutral chips](../layout/chrome.md#neutral-chips); every icon in this bar sits centred in its chip, lit or unlit, ring or none ([centred glyph](../layout/chrome.md#toolbar-buttons)). "Reset Meters" calls
  `resetAllMeterReadouts()`; "Add Bus" calls `createBus()` then `rebuild()`, so the new bus's column is there at once.
- **Labels.** "Show button labels" applies here: off, each chip slides to its icon alone (name in the tooltip, bar
  still 32 px, accessible names unchanged), live in a detached window too (`setToolbarLabelsShown`).
- **Tab stops.** The three toggles, All EQs, Reset Meters and Add Bus are each their own Tab stop, with a name and a tooltip;
  see [Header controls and names](#header-controls-and-names). Tab on the mixer enters them as one group and the arrows move inside it ([top bar keys](top-bar-keys.md#tab-the-top-bar-is-one-stop)).

While a section divider is dragged, the panel paints a mono "5 rows" bubble beside the dragged
divider at the left edge of the first column (`paintDragBubble`).

## Side pane: zones and visibility

The Mixer has a left [side pane](../layout/side-pane.md) (200 px, resizable 160-320 px, open the first
time the Mixer is opened and then remembered per tab) holding one list of the mixer's channels. The
pane is a child of `MixerPanelComponent`, so it travels with the panel into a detached window and the
Own-panel strip. Its content is `MixerZonesPane` (`Source/UI/Mixer/MixerZonesPane/`); the panel edits
the project's `MixerViewDoc` on its behalf (`MixerPanelViewEdits.cpp`).

**Zones.** The list has three groups: "Left zone", "Scrolling" and "Right zone". A channel is pinned by
dragging its row from one group to another (the shared vertical `ReorderDragAnimator`: the dragged row
follows the pointer, neighbours and group headings make room, Esc cancels, the drop only assigns the
group; a row can't be dropped above the "Left zone" heading, which always stays first) or by right-clicking its column header: **Pin left / Pin right / Unpin** (the current zone is
ticked; Unpin is offered only for a pinned column). A strip fed by exactly one track also gets **Duplicate Track** there, the same
action as the timeline row's menu and Cmd+D (the menu opens from the keyboard with the focused column's context-menu key). Order inside the **scrolling** group is the mixer's own
(track order); a **pinned** group has its own order, saved in the view document (`MixerViewDoc::setZoneOrder`, `"pinnedOrder"`; a channel with no saved place sorts last), and a row dropped elsewhere in it takes the target's place there. A row dropped into another group lands in the slot the drag showed (`MixerPanelComponent::dropChannelInZone`, one undo step; into the scrolling group a track or bus also moves in the tracks' or buses' order). Dropping a **track** row elsewhere in the scrolling group reorders the channel exactly like
dragging its column header: its track moves in the timeline (`MixerPanelComponent::moveChannelWithinZone`,
through `onMoveTrack`, one undo step). A **bus** row (or a track-less strip) dropped among the buses
moves in the saved bus order, like a bus column drag (one view edit). Direct, Master, a hidden track and a
track dropped among buses keep their order and glide back. Pinned columns render **outside** the
horizontal scroll area: the left zone at the left, the right zone at the right, each set off from the
scrolling middle by a 2 px divider. Every zone has its own `juce::Viewport` and the scrolling middle
keeps `viewport_`, so the horizontal scrollbar covers only the middle. Zones take **at most half of the
columns' width** between them; when both need more than their share the cap is split evenly (a zone
that needs less gives the rest to the other) and a capped zone scrolls inside itself. The three
viewports scroll vertically as one. Column drag-to-reorder ([above](#reordering-columns)) keeps working
inside the scrolling group only (tracks among tracks, buses among buses); a pinned column has no reorder
hooks. A new project starts with Master
pinned right.

**Colour.** A row's swatch follows its channel's colour live, like the strip's dot: it eases on a picked colour, an
undo and a redo, and follows a colour dragged in the picker ([colours glide](../layout/undo-glide.md)).

**Show/hide.** Every row has an eye toggle. A hidden channel gets no column at all
(`MixerPanelComponent::rebuild()` skips it) and disappears from the mixer entirely; its Timeline track is
untouched. The pane shows "N hidden · Show all". **Alt-click** an eye shows only that channel (Master
stays, it cannot be hidden), and an Alt-click on the same eye again restores the hidden set from before;
any other visibility edit forgets that memory. **Master's eye is disabled**; Direct can be hidden.
Hiding a pinned channel keeps its zone, so showing it puts it back where it was. A filter box and the
All / Tracks / Buses chips narrow the **list**, never the mixer. Keyboard column navigation
(Left/Right) walks only the columns that exist, so it skips hidden ones; `revealColumn` for a hidden
channel returns false and the caller falls back to the canvas.

**Where it is saved.** The state (zones, hidden channels, the bus order `"busOrder"` and the order of each pinned group `"pinnedOrder"`) is per project, in the project file's `"mixerView"` key
([project bundle](../architecture/project-bundle.md)), keyed by a stable channel id: a strip's or
bus's node `uuid` (a `NodeID` is not stable across a load), or the fixed `"master"` / `"direct"`. A
pin, hide or bus-order edit is one **undo step** (`AppUndoManager::recordMixerViewChange`), following the pan law
and macro collapse: it is project-saved state, and the undo manager's edit serial is the one thing that
marks a document unsaved, so an edit that skipped it would be lost on quit without a prompt. The
docked panel and the "both places" mirror share one `MixerViewDoc` and rebuild together through
`onMixerViewChanged`. Accessibility: the pane button, the filter, the chips, every row, eye and the
"Show all" link have titles and descriptions. The group headings are drawn in sentence case, as written.

**Keyboard.** The list is focusable (`MixerZonesPane`, `MixerZonesPaneKeyboard.cpp`): Cmd+Shift+B opening
the pane puts focus in it, a click on a row does too, and **Left on the first strip** goes on into it when the pane shows (`MixerPanelComponent::moveFocus`; the strip's ring goes while the list has the keys). **Up / Down** move a row cursor over the listed
rows (clamped, an accent outline, and the screen reader's cursor moves with it), **Space** shows or hides
the cursor's channel (not Master), **Alt+Up / Alt+Down** move it to the previous or next group (the
keyboard twin of dragging it across one heading), and **Esc** or **Right** hands focus back to the mixer (to the strip it came from). Tab stays the region cycle: the pane is not a region of its own. Keys the list
does not use (M/S/R, the section toggles) fall through to the mixer panel, so they still act on the
focused column. Closing the pane with Cmd+Shift+B while it has focus returns focus to the mixer, on the strip it came from. The key works the same in every placement ([which pane it acts on](../layout/side-pane.md#the-shortcut)).

## Shared sections

A column's Inserts, Sends and EQ are **rows that run across the whole mixer at one shared height**,
so every fader starts on the same line whatever each channel holds. The heights and hidden flags
live in one `MixerSectionLayout` (`Source/UI/Mixer/MixerSections/`) that `MixerPanelComponent`
owns; every strip column and Master resolve their geometry from it with
`MixerSectionLayout::resolve(columnHeight)`, which depends only on the layout and the column height.
**A column never sizes a section to its own content.** A column with fewer rows leaves the rest of
the section empty; Master (no sends, EQ or pan) leaves the first two blank and shows its
[loudness readouts](loudness.md) in the pan row, so its Inserts row and fader still line up; Direct has none of the rows and stays as it was. A standalone column
(no panel, e.g. a test) falls back to its own private layout.

- **Defaults.** Inserts 4 rows plus "+ Insert" (5 x 18 = 90 px), Sends 2 rows plus "+ Send"
  (3 x 20 = 60 px), EQ shown (28 px).
- **Show/hide.** The [toolbar](#the-toolbar)'s Inserts / Sends / EQ toggles hide or show the section
  in every column.
- **Hidden section.** Shrinks to a 14 px `MixerCollapsedSection` strip in every column saying what
  it holds ("2 sends", "No inserts", "EQ" / "No EQ") in 9 px `textDisabled`; clicking the strip in
  any column, or its toolbar toggle, shows it again. The strip is an accessibility button titled
  "Show Sends" etc. **The EQ curve's show/hide is this same control** (see
  [the EQ curve thumbnail](#the-eq-curve-thumbnail)).
- **Empty EQ row.** A strip with no EQ, or an EQ whose curve is flat, keeps its EQ row and paints a muted "No EQ" note in it
  (`MixerEmptySectionNote`, the strip's 10.5 px `textDisabled` text), never an empty block.
- **Closing and opening slide.** A section's height does not jump. The layout keeps an open amount per
  section (`getShownAmount`, 1 = its height, 0 = the strip) that `resolve()` reads, and the panel writes it from one
  `FadeVisibility` per section (an empty probe component, 160 ms in, 110 ms out, plain 80 ms under Reduce Motion), so
  every column, Master included, slides its rows and fader through the same heights. The section's rows
  (`MixerSectionSwap`) cross-fade with the strip while it slides; the EQ curve dims with its height. A reversal
  mid-slide starts from the current height; a divider drag, a load and a standalone column land at once; off
  screen and under Animations Off the change lands before `setHidden` returns.
- **Dividers.** A 6 px `MixerSectionDivider` under each section in every column: a 1 px `border` line, or a 2 px `accent` line while hovered or
  dragged -- the hover state lives on the shared layout, so the whole row lights up together. The
  Inserts and Sends dividers show the vertical-resize cursor; dragging one resizes that section in
  every column, snapping to whole rows (18 px inserts, 20 px sends, 1 to 16 rows), with a mono
  "5 rows" bubble beside the divider while dragging; a double-click resets it to its default. The drag is
  measured in screen pixels from the press, never as a running delta, because growing the dock
  moves the whole panel up under the pointer (the same reason `PanelResizeHandle` measures from its
  owner's fixed bottom edge). Dragging a hidden section's divider down shows it again. The EQ curve
  has one fixed height, so its divider is a plain line.
- **Scrolling inside a section.** Each column wraps its insert and send list in a
  `MixerSectionViewport` (a `juce::Viewport` with no scrollbar components, wheel scrolling only,
  `ScrollOnDragMode::never` so the send list's row drag-reorder stays the list's own gesture, and
  **no keyboard focus**: the panel stays the mixer's single focusable leaf). A list longer than its
  section scrolls with the wheel; a 3 px `textDisabled` thumb on the right and a 10 px fade to
  `surface` at the bottom mark it. A wheel over a list that fits falls through to the panel's
  horizontal scroll, as before. The panel's viewports and every section list are a `SmoothWheelViewport` (a trackpad swipe moves it once per display frame, [animation](../layout/animation.md#motion-rules)). The list is never shorter than its section, so a right-click on the
  empty space below the last insert still reaches the list's "Add...".
- **Growing past the fader.** Making a section taller takes space from the fader first. Once the
  fader is at `MixerColumnComponent::kMinFaderHeight` (56 px), the drag keeps going by growing the
  strip that hosts the mixer through that strip's own resize path: the bottom dock's height
  (`MainComponent::setTimelinePanelHeight`, clamped to 3/4 of the window) in the Tab placement, or
  `MixerPlacementController::setOwnPanelHeight` in the Own-panel placement -- wired by
  `MainComponent` onto the panel's `canGrowHost`/`growHost`, and persisted on release only. In a
  detached Mixer window (and the "both places" mirror window) the host cannot grow, so the columns
  take `requiredColumnHeight()` and the panel's viewport scrolls vertically under the toolbar. Shrinking a section never shrinks the host: the space goes back to the fader.
- **Showing the mixer fits it.** Whenever the mixer is shown -- the dock opens on (or switches to)
  the Mixer tab, the Own panel opens, or the app starts with either -- and the panel is shorter than
  `requiredPanelHeight()` (the toolbar, plus the header, every section at its set height or its 14 px
  strip, the dividers, pan, readout, a 56 px fader and the M/S row), `MainComponent::
  fitMixerHostToSections()` (or `MixerPlacementController` for the Own panel) calls
  `MixerPanelComponent::growHostToFitSections()`, which grows the host through the same
  `growHost` path a divider drag uses, clamped to what the window allows (the dock keeps the
  canvas the same minimum its own resize handle does). It only grows, never shrinks, and runs
  once per show, not on every resize: a user who then drags the dock shorter keeps that height and
  the squeeze rule below applies. Re-showing a hidden section (its toolbar toggle or its strip) fits the
  host the same way. In the Own-panel placement `BottomDockComponent::resized()` leaves the Mixer
  host alone (it is parented in `MixerPlacementController`'s strip then), so opening the dock can
  no longer resize the host to the dock's height and make this fit misread the panel.
- **Too short for everything.** When the user makes the host shorter than that (or the window
  cannot give it the room), the sections cannot all fit alongside a 56 px fader. `resolve()` keeps the fader's minimum and takes the shortfall
  lowest priority first -- the EQ row, then Sends, then Inserts, then the pan knob -- identically
  in every column (see the paragraph under [What the mixer shows](#what-the-mixer-shows)); a
  clipped list scrolls inside what is left.
- **Persistence.** App-wide, next to the dock height, not per project: `mixerSectionInsertsHeight`,
  `mixerSectionSendsHeight`, `mixerSectionInsertsHidden`, `mixerSectionSendsHidden`,
  `mixerSectionEqHidden` in the user settings file, written when a gesture ends (drag release,
  show/hide, reset). `MainComponent` hands the settings file to the docked panel at startup
  (`setSettingsStore`); the mirror copies it through `copyWiringFrom`, so it opens with the same
  sections. The two live views do not sync section changes with each other while both are open.
- **Separation.** Sections are separated by the divider lines only: no card or fill change.

## The EQ curve thumbnail

A strip with a Parametric EQ shows a small response curve of it, with a bypass button beside it:
[the EQ curve thumbnail](eq-thumbnail.md), including [bypassing the EQ from the strip](eq-thumbnail.md#bypassing-the-eq-from-the-strip).

## Keyboard navigation and accessibility

The mixer panel is its own keyboard focus region, registered as the app's seventh region and sharing
the bottom dock with `"timeline"`. `MixerPanelComponent` is the region's focusable leaf
(`setWantsKeyboardFocus(true)`) and **the controls that act on keys the panel owns give focus back up** (the fader,
pan, M and S) — the same focus-trap avoidance `TimelineTrackHeaderComponent` uses, one level higher, since a column hosts
several controls. The deliberate exceptions are small icon buttons that take no key beyond Return and Space, so every
other key still bubbles to the panel: the toolbar's buttons, the header's colour dot (Return only: Space still plays) and sources badge, and the
bypass button and delete cross on every insert and send row, hidden at rest ([icons at rest](edit-on-canvas.md#icons-at-rest)), and the bypass beside the EQ curve (each a Tab stop with a name, a tooltip and the accent focus ring). The one other focusable element is the side pane's channel list, which has keys of its own ([side pane](#side-pane-zones-and-visibility)) and passes every other key up to the panel.

`MixerPanelKeyboard.cpp` (`Source/UI/Mixer/MixerPanelComponent/`) owns `keyPressed()`:

- **Left and Right** walk `focusedColumnIndex_` across the columns in the order they are laid out (left
  zone, scrolling, right zone), clamped, never wrapping; a hidden channel has no column, so it is skipped.
- **Shift+Up and Shift+Down** (`mixerNudgeFaderUp` / `mixerNudgeFaderDown`, rebindable; Alt added: 0.1 dB) nudge the focused fader 1.0 dB as one undo step via
  `MixerFader::nudge()` (a change gesture around one `setValueNotifyingHost`, like a drag); the fader's tooltip names the keys. Plain Up on a column goes to the [top bar](top-bar-keys.md).
- **Enter** selects the focused column's macro or node on canvas.
- **A click in a column** focuses it, and **Cmd+D** copies the focused strip's track: [strip focus](strip-focus.md).
- **M, S and R** resolve the SAME rebindable `timelineMuteFocusedTrack`,
  `timelineSoloFocusedTrack` and `timelineArmFocusedTrack` action ids the Timeline track-header row
  binds — **deliberately, because a new id would not inherit an existing rebind** — through
  `MixerColumnComponent::toggleMuted()`/`toggleSoloed()`/`MixerMasterColumn::toggleMuted()`,
  extracted from the M and S buttons' own `onClick` so a keypress and a real click can never diverge,
  plus an `onArmTrack` callback routed through `MainComponent::performTrackEdit`. On a selected strip all three act on
  [every selected strip](strip-focus.md#select-delete-and-move-strips).
- **Shift+B** (`mixerToggleEqBypass`, rebindable) [bypasses the focused strip's EQ](eq-thumbnail.md#bypassing-the-eq-from-the-strip).
- **C**, **Option+Shift+Left/Right** and **H** (rebindable) open the colour picker, pan and hide: [strip focus](strip-focus.md#colour).
- **Down** (`mixerEnterRows`, rebindable, Mixer category) moves into the focused column's rows --
  [below](#keyboard-walk-through-the-send-and-insert-rows). With no column focused, or no rows to
  enter, `keyPressed()` returns false. Tab is never claimed: it stays the app-wide region cycle.
- **Cmd+Up** (`mixerFocusTopBar`, rebindable) puts a key ring on the top bar: [top bar keys](top-bar-keys.md).
- **E** (`mixerOpenEq`, rebindable) opens the focused strip's EQ window while the EQ section is shown. It
  is E rather than Return because Return already selects the focused column on the canvas. The window is the
  [All EQs window](../layout/visualizers.md#the-all-eqs-window) the card opens too, reached through
  `MixerPanelComponent::onOpenEqWindow`, which tests replace.

### Keyboard walk through the send and insert rows

Row focus is panel state (`MixerPanelComponent::rowFocus_`, a `MixerRowRef` of kind and index, in
`MixerRowFocus.h`), not real focus on a child, so the panel stays the single focusable leaf.
`MixerPanelRowKeyboard.cpp` owns it. Rows walk in layout order -- inserts, sends, then the EQ curve (one `MixerRowKind::Eq` row while the strip has an EQ: its ring is the curve, its text the curve's title, Return selects the EQ on the canvas as a click does, B bypasses the EQ, and Delete and Alt+arrows do nothing there), then the strip's Output chip (one `MixerRowKind::Output` row in the app, never the plugin: its ring is the chip, its text "Bass output, 3/4" plus the fallback when the pair is not playing, Return opens the Output menu beside the chip; B, Delete and Alt+arrows do nothing there; [output-pairs](output-pairs.md)) -- and only for sections that are shown: hiding
a section moves the focus to a row of another, or back to column mode when none is left. Master has its insert rows, then its two [loudness readouts](loudness.md#keyboard) (`MixerRowKind::Loudness`); Direct has none. A user's pick of an insert or a send puts the row focus on the row just made (the lists report it through `onModuleAdded`/`onSendAdded` while the edit applies, since the edit's own graph change can free the list; the panel applies it after the rebuild, `pendingAddedRow_`), so Alt+Up and Delete act on it at once.


- **Up and Down** step rows, clamped at the bottom; Up on the first row returns to the column. **Left and Right** lower and raise the focused
  send's level by 1.0 dB (Shift: 0.1 dB) through `MixerSendList::nudgeLevel()`, one undo step per press:
  `captureBeforeState`, then the parameter's begin-gesture, set and end-gesture (what a knob drag produces),
  then `pushSnapshotFromCapture`. On an insert split row Right opens its paths and Left folds them; Left on a
  row inside a split's paths steps up to that split row ([parallel paths](mixer.md#parallel-paths)). Otherwise
  the arrows do nothing on an insert row, and never walk columns.
- **B** (`mixerToggleRowBypass`, rebindable, Mixer category, default bare B) bypasses the focused row -- see
  [Bypassing a row](#bypassing-a-row). **Shift+Up / Shift+Down** select [several rows](row-selection.md).
- **Return** on an insert selects its module on the canvas, the same `selectOnCanvas` the EQ thumbnail's
  click and the header's "Edit on canvas" button use; on a split row it opens or folds the paths, and on the
  last insert row, "+ Insert", it opens the effect picker ([adding an insert](mixer.md#adding-an-insert)). A mouse press (either button) on an insert or send row, or on one of its controls, puts the same ring there and the keys on the panel before any menu or picker opens; the ring stays while that pop-up holds the keys and goes when they leave for something else (a press on the canvas). The lists and row buttons never take the keys from a mouse press, so JUCE cannot hand them on to the column's first child, the colour dot; Escape from the effect picker gives the keys back to the panel. **Delete** or **Backspace** removes the send or
  insert through `MixerSendList::removeRow()` / `MixerInsertList::removeRow()` -- the paths their menus
  use, undoable -- and a branching insert chain (read-only) keeps its rows. **Esc** returns to column mode.
- Removing a row rebuilds the mixer and destroys the list that did it, so the panel touches nothing of
  the old column afterwards: `reconcileRowFocus()` re-derives the row from the new lists, clamping the
  index, falling to the other section, or leaving row mode. It runs after every `rebuild()` and every
  section toggle, and `focusLost()` ends row mode.
- The focused row is outlined with `synth::ui::paintFocusRing` (the panel is the component that holds focus,
  so the ring is painted by the panel over its children, clipped to the section's frame) and scrolled into view
  with `MixerSectionViewport::revealRange()`. The panel's accessibility **description** carries the row text --
  `"Send to Reverb Bus, -6.0 dB"` (plus `", muted"`), `"Insert 2, Compressor"` (plus `", bypassed"`),
  `"Insert 3, split into 2 paths, folded"`, `"Insert 4, Delay 1, path 1"`, `"Add an insert"` -- and announces a
  change.

### Bypassing a row

Every insert row and every send row ends in a bypass icon button (`MixerIconButton` with `Icon::ModuleBypass`; its
accent wash and glyph show the on state). It is the mouse twin of the **B** key, and both land in the same
`toggleBypassForRow()` on the row's list, so a click and a key cannot diverge:

- **An insert** toggles its module's own bypass parameter (`ModuleBase::setBypassed`, the one the canvas card's bypass
  button flips), bracketed by `captureBeforeState`/`pushSnapshotFromCapture` as one undo step. A split row bypasses
  every module under it in that one step. A branching (read-only) chain bypasses too: bypass changes no topology. The Master column's insert rows have the button and the key too.
- **A send** toggles its persisted bypass bit (`ChannelStripModule::isSendBypassed`, serialised as `"bypass"` in
  the send's extra state and carried through a reorder swap), through `synth::setSendBypassed` in one
  `recordGraphAndMacroChange`, like the send's mute. How the audio path treats it is in
  [`sends-and-buses.md`](sends-and-buses.md#bypassing-a-send).

A bypassed row reads dimmed: an insert's name paints in `textDisabled`; a send's name, level knob, pan knob and M
button paint at the shared dimmed alpha (`kDimmedProperty`) but stay enabled. The button's screen-reader title carries
the state in words ("Compressor bypass, on", "Bypass send to Reverb Bus, off"), the row's panel-level description
gains ", bypassed" (and is announced when B changes it), and the tooltip names the key through
`MixerIconButton::tooltipProvider` ("Bypass Compressor  (B)", "Turn Compressor back on  (B)"), computed each time it
is shown so a rebind needs no rebuild. The key is read only while a row has the panel's row focus; in column mode B
is not claimed (the strip's EQ has its own key, [Shift+B](eq-thumbnail.md#bypassing-the-eq-from-the-strip)). These per-row buttons act on the focused row, so, like the timeline's M, S and R buttons, they are not
labelled by the Cmd-hold [shortcut hints](../control/shortcuts.md#shortcut-hints).

### Header controls and names

The toolbar's Inserts, Sends and EQ toggles, All EQs, Reset Meters and Add Bus, the side pane's Filter channels field and
its All / Tracks / Buses chips are each their own Tab stop, with a `setTitle` name and a tooltip. A key that
one of them does not use bubbles to the panel, so the column keys still work after a click on one. Return
triggers a button (`juce::Button::keyPressed`); Space presses it and is consumed (`SpaceClaimingButton`, see
[accessibility](../development/accessibility.md#space-on-a-focused-button)), so it never also plays. The toggles' tooltips name their
shortcut (`"Hide Sends  (Ctrl+S)"`) and follow a rebind. `AppLookAndFeel::drawDrawableButton` paints the focus
ring for the toggles.

Every control in every strip carries a name and a tooltip: the fader and pan sliders, M and S, the meter and its
peak readout, the EQ thumbnail, the channel name, colour dot and sources badge, the per-row bypass buttons and delete crosses, the chip, the send knobs and mute buttons, and the send and
insert lists (their tooltip follows the part of a row under the pointer). `AccessibilityCoverageTests.cpp` audits a
mixer with two tracks, a bus, a send, an insert and all three sections shown as the **Mixer** surface of the
accessibility ratchet ([`docs/development/accessibility.md`](../development/accessibility.md)).

**FRO227: the mixer is its own `MainComponent::EditSurface` (`Mixer`)** — real focus inside
`MixerPanelComponent` (the panel itself or a column control, since every column control gives focus
back up) makes `resolveEditSurface()` report `Mixer` while the panel is actually showing. Cmd+C/V/D
/X/R and their zoom siblings all report **inactive** on this surface and no-op rather than falling
through to the graph's own clipboard/selection — the mixer's own keyboard verbs above are the
complete set. Cmd+Shift+A (Select All) stays reachable everywhere but is a deliberate no-op here too
(a strip's track selection is the timeline's, [strip focus](strip-focus.md#select-delete-and-move-strips)). See
[`docs/timeline/focus.md`](../timeline/focus.md#the-one-resolver) for the resolver itself.

**Focus re-resolves after every `rebuild()` by the column's own identity** — a strip's uuid, Direct and
Master by kind — rather than by raw index, so an unrelated strip insert or removal elsewhere in the
column order never silently reattaches focus to the wrong column; a deleted focused strip clears focus
instead.

**The region registration is a free helper, not an inlined lambda.**
`registerMixerFocusRegion(FocusRegionRegistry&, BottomDockComponent&, std::function<bool()> dockOpen)`
(`MixerFocusRegion.h`, beside `MixerPanelComponent.h`) is called by
`MainComponent::registerFocusRegions()` with `dockOpen` reading `isBottomDockVisible`, so a detached
mixer window can call the SAME helper against its own registry with a different `dockOpen` — for
example always-open — instead of re-deriving the logic. A null `dockOpen` is treated as always open.

**`AccessibilityHandler` support.** `MixerFader`'s `textFromValueFunction` speaks "-3.0 dB"; the pan
slider's speaks "50% left", "Center" or "50% right"; `MixerMeter::createAccessibilityHandler()`
reports a read-only `staticText` value (the displayed level as a percentage);
`MixerColumnComponent::createAccessibilityHandler()` returns a `group` role titled with the channel
name. **The M and S buttons are built with `setClickingTogglesState(false)` and mirror
`isMuted()`/`isSoloed()` into `setToggleState()`**, so both their own paint and the stock
toggle-button accessibility role track reality.

**The Left and Right walk moves REAL accessibility focus, not just the visual outline.** Each column
kind exposes `grabAccessibilityFocus()` — a strip's or Master's own fader slider; Direct has no fader,
so it targets the column itself with `setTitle("Direct")` — and
`MixerPanelComponent::setFocusedColumnIndex()` calls it via `AccessibilityHandler::grabFocus()`, on
**real user navigation only, never on `rebuild()`'s focus-preserving path**. That call only asks the
underlying `Component` for real keyboard focus when the component itself wants it, which every mixer
child deliberately does not, so a screen reader's cursor moves without stealing the panel's own real
keyboard focus.

The full key table, the region's open predicate and the accessibility handler details live in
[`docs/control/shortcuts.md#mixer-column-navigation`](../control/shortcuts.md#mixer-column-navigation).

**FRO228: the header's rename tooltip is gated on `setRenameEnabled()`, not always-on.** Direct and
Master both disable rename (`setRenameEnabled(false)`); `MixerColumnHeader` clears its name label's
tooltip in step, since a `TooltipClient`'s tooltip is what VoiceOver reads as that label's AX help
text — a column that can't be renamed must never still offer "Double-click to rename this channel".
Master's own column also gets `setTitle("Master")` in its ctor, the same "own component" title
Direct's ctor already set (its own comment above), so its group `AccessibilityHandler` isn't left
with an empty title the way it was before.

**The pan knob's AX value must stay the "Center"/"50% left"/"50% right" text, not the raw param
float.** `juce::SliderParameterAttachment`'s own constructor unconditionally overwrites
`slider.textFromValueFunction` with one built from the bound parameter's own `getText()` (no unit
label for pan, so a raw `"0.0000000"`) — `MixerColumnComponent::rebindControls()` reapplies the pan
formatting immediately after constructing `panAttachment_`, the identical fix `MixerFader::bind()`
already applies for the fader's own "-3.0 dB" text (see that class's `applyDbAccessibilityText`).
`applyPanAccessibilityText` itself lives in the shared `Source/UI/Mixer/MixerPanAccessibilityText.h`
(FRO294) so `MixerSendList`'s own per-send pan knobs reapply the identical text after their own
`SliderParameterAttachment`, rather than a second copy of the formatting.

**The column's section controls never take keyboard focus.** The section viewports (a
`juce::Viewport` wants focus by default), dividers and hidden-section strips all set
`setWantsKeyboardFocus(false)`, so the panel stays the single focusable leaf (the toolbar's buttons are
the deliberate exception). The
toolbar's section toggles are toggle buttons named "Inserts"/"Sends"/"EQ", and a hidden section's
strip is a button titled "Show Sends", so both are reachable from a screen reader; a hidden section's insert
or send rows leave the accessibility tree with it.

**Insert rows, "+ Send" and "Make channel" are real, named, reachable AX children, not just painted
text.** `MixerInsertList`/`MixerSendList` draw most of a row themselves in `paint()` rather than as
child components (the level knob, FRO294's pan knob, and, FRO295, the M mute button are the
exceptions — real `juce::Slider`/`juce::TextButton` children with their own `AccessibilityHandler`;
FRO294's own mono marker is the opposite case, a painted dot with no component (the pan knob's title says "(mono)"), since it is a
read-only decoration on the target-name area, not something to click), so before FRO228
a screen reader had nothing to land on for the rest of a row at all (an unnamed `AXGroup`, or
nothing). Each now gets a small transparent proxy `Component`
(`MixerInsertList::RowAccessibilityProxy`, `MixerSendList::AddSendAccessibilityProxy`) sized over its
row in `resized()`, `setInterceptsMouseClicks(false, false)` so the existing `mouseDown()`/hit-testing
stays the only path for a real click, titled `"<insert name>, bypassed"`/`"<insert name>"` or `"Add
send"` and rebuilt on every `setEntries()` (same idiom as `MixerSendList::rebuildKnobs()`). Direct's
"Make channel" button gets an explicit `setTitle("Make channel")` for the same reason
`MixerMasterColumn`'s mute button already does: `ButtonAccessibilityHandler::getTitle()` falls back
to the button text only when no title is set, and that fallback is one rename from leaking an
internal string (`BottomDockComponent`'s detach icons and `StatusBarComponent`'s buttons too).

## Related

- [`docs/mixer/mixer.md`](mixer.md) — what a channel is and how one is built.
- [`docs/mixer/meters.md`](meters.md) — the meters this panel polls.
- [`docs/mixer/fader.md`](fader.md) — the fader's taper and drag conventions.
- [`docs/mixer/sends-and-buses.md`](sends-and-buses.md) — the send list and bus columns.
- [`docs/timeline/timeline.md`](../timeline/timeline.md#docking-toggle-and-the-bottom-dock) — the
  bottom dock the Mixer tab shares.
- [`docs/control/midi-remote-ui.md#the-controllers-panel`](../control/midi-remote-ui.md#the-controllers-panel)
  — the dock's third tab (FRO131), same Tab-only placement as Mixer's own Tab row above.
- [`docs/layout/rendering.md`](../layout/rendering.md) — the no-unconditional-repaint rule.
- [`docs/layout/theming.md`](../layout/theming.md) — the theme tokens a detached window reads.
