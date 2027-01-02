# Timeline Automation Lanes

Automation lanes fold out **under the track that owns them** (`Track::lanes`), Cubase style: one
row per lane, its header in the track-header column and its curve editor across the lanes region,
both at the same y. There is no separate automation strip.

## Lane rows

Every track shows a fold arrow in its header (the Patch section only while it holds lanes) ([tracks](tracks.md#the-automation-fold-arrow));
pressing it (or Return/Space on it, or the rebindable "Show/Hide Track Automation" key on the
focused header) folds the track's lanes open or closed. Fold state is runtime-only, per `TrackId`,
owned by the panel and never saved: a track starts folded, except that `showAutomationLane()`
opens the track of the lane it shows, and the Patch section starts open.

Each open lane is a row of `Metrics::timelineAutomationLaneRowHeight` (40 px) times the same
vertical-zoom scale the clip rows use. The rows enter the one row layout as the track's extra area
([tracks](tracks.md#row-layout)), so the track headers, the clip lanes, hit testing, the reorder
drag and the scroll limit all move them together. The clip lanes paint only a bg-1 backdrop there
and refuse clicks there (`TimelineClipLaneArea::hitTest`). A lane row and each mod lane row can also be resized on its own ([lane-controls](lane-controls.md#resizing-a-lane)).

`TimelineAutomationLanes` (`Source/UI/Timeline/AutomationLanes/TimelineAutomationLanes/`) is the
panel's collaborator for all of it: the fold sets, the geometry it hands the layout
(`extraHeights()`, `rowHeightOverrides()`), and one lane header plus one `AutomationLaneEditor` per
visible lane, **pooled by `LaneId`**. A doc change that keeps a lane keeps its header and editor (an
in-flight gesture and keyboard focus survive the notification); only a lane that leaves the screen
loses them. The editors live in one click-through container over the lanes region (above the clip
lanes and the piano roll, below the playhead), placed at their row's y minus the vertical scroll and
clipped by it; the container hides while the piano roll is open.
The header column's "Add Track" strip is exactly as tall as what sits above the clip rows (the ruler, plus the roll's
toolbar while it is open), so a track header, its lane headers and their rows all start at the same y and have the same
height as the rows they label.

An open track with no lanes shows a 24 px "+ Add automation..." row, zoom-scaled like a lane row; once it has a
lane, that button shrinks to a small "+" in the empty gutter left of the last lane header's colour stripe, so no
empty row is left under the lanes ([below](#adding-a-lane-from-the-timeline)).

### The lane header

`AutomationLaneHeaderComponent` (`Source/UI/Timeline/AutomationLanes/AutomationLaneHeader/`), indented
16 px under the track with the track's colour as a 4 px stripe at 45% alpha:

- a 14 px **marker icon** (`LaneMarkerIcon`, `Source/UI/Timeline/AutomationLanes/LaneHeaderParts/`): points on a line in
  the accent colour (`Glyph::LaneAutomation`), tooltip "Automation lane: drawn changes over time". It is display only
  (not a Tab stop, hidden from screen readers; the header's name "Cutoff automation lane" carries the meaning) and its
  tooltip is an ordinary info tooltip, so Preferences > "Show info tooltips" off silences it. It hands its mouse events
  to the header, so a press on it still drags the lane;
- the parameter name (11 px semibold, a real button, below) over the module name (9.5 px, muted, indented to sit under
  the name), from `TrackHeaderHost::getParameterDisplayName` / `getNodeDisplayName` with the old picker's fallbacks
  (the raw `paramId`; the uuid's first 8 characters);
- a value readout (mono 10 px, muted): the lane's curve at the playhead beat, evaluated on the
  message thread with `AutomationKernel::evaluate` over the doc's breakpoints (never through
  `AutomationUiFeed`, which has a single reader), shown as the parameter's own text when
  `TrackHeaderHost::getParameterValueText` can give it, else the number. It refreshes from the
  panel's existing transport poll (`updateFromTransport`), only when the beat changed, only for
  headers on screen, and repaints only when the text changed.
  The slot is `LaneValueReadout`, and it is the only readout: while the lane has a selected point it
  shows that point's value (read from the doc, so a drag shows it on release) in the theme accent colour,
  and goes back to the playhead value in muted when the selection clears (click on empty space, Escape,
  the point deleted). With several points selected it reads how many ("3 points"). While it shows a
  selection the slot is a button ([typing a point's value](#typing-a-points-value)); on the playhead value it is
  not, and its tooltip says "Select a point to type its value". `TimelineAutomationLanes::updateSelectedReadout` feeds it from
  each editor's `onSelectionChanged` and after every doc refresh; a selection that empties and refills
  inside one doc notification (a move) changes nothing. The colour cross-fades in 130 ms with an
  `AnimationDriver` and lands at once under Reduce Motion or off screen; nothing repaints once settled.
  Its accessible name says which value it is ("Cutoff value at playhead" / "Cutoff selected point value"),
  with the text as its description, and its tooltip likewise. While a hand has the knob it shows [the hand's value](hand-on-a-lane.md);
- a strip of **control chips** on the bottom line, ending in a "+" button ([below](#the-control-chips)). The record mode
  is its Read / Write chip: a menu of Off/Read/Touch/Latch/Write (ids = `LaneRecordMode` + 1, Write's chip in the error
  colour) writing `TimelineDoc::setLaneRecordMode` as one undo step — a pick IS a user gesture, unlike
  `AutomationRecorder`'s own Write-drops-to-Touch-on-stop call. In Touch, Latch or Write, moves made while playing are recorded;
- a lane menu: **Add modulator...** ([below](modulators.md#modulators)), **Change parameter...** and **Duplicate**
  ([below](#change-parameter-and-duplicate)), **Move to track** (every other MIDI/Audio
  track, `TimelineDoc::moveLaneToTrack`; the [amount lanes](modulators.md#amount-lane) of the lane's modulators move with it) and
  **Delete lane** (`TimelineDoc::removeLane`), each one undo step, its block growing in or shrinking away ([lane motion](lane-motion.md)). There is no "..." button: a
  right-click anywhere on the lane ([below](#right-click-anywhere-on-a-lane)), Shift+F10 and Return on the focused
  row open it, and the header's tooltip says so (the space the button took goes to the value readout);
- **A click on the header** anywhere that is not a control (the marker and the value readout count as the header) gives
  the row keyboard focus on release (accent ring; Up/Down, Return and Alt+Up/Down then work as for any focused
  header) and opens no picker or menu; a press that became a reorder drag focuses nothing.
- the **name button** (`LaneNameButton`, a `juce::Button`): a Tab stop with the shared accent ring, a border in the accent
  colour while the pointer is over it, named "Change parameter of Cutoff", tooltip "Pick a different parameter". A click
  on it (on release, so a press may still become a drag) and Return or Space on it open the Change parameter picker, with
  its search field. The button takes no mouse events of its own: the header handles the press (so the drag still starts
  on the name) and tells the button when it is hovered; the header's `getTooltip` answers the button's tip over the
  name. The pointing-hand cursor stays. The button is as wide as its name, so the owning header (an automation lane's
  header, a modulator row) wires `onPreferredWidthChanged` to its `resized()`: a name set under an existing layout
  (a custom LFO's new row, a rename, its undo) widens the button at once and never shows "L.." until a resize. A new
  owner wires it too; `AutomationLanesNameWidthTests` checks every owner.

The edits live in `AutomationLaneActions` as free functions: a Delete or Move destroys the header
that asked for it during the doc notification, so the header copies what it needs and makes the
edit its last statement. Every control is a Tab stop with a title and tooltip ("Read / Write: Read or write automation
(Read)") and the shared focus ring; the row itself is named "Cutoff automation lane".

### The control chips

The bottom line of a lane header (and the title line of a mod lane row) carries a strip of small icon buttons, each one
an action of the lane menu (Read / Write, Add mod, Change parameter, Mute, Duplicate, Move to track, Create custom LFO,
Remove lane; on a mod lane Change source, Show on canvas, Remove modulator), then a "+" button. The set shown is the
user's, one per lane kind, kept in the user settings; the rest are listed in the "+" row, and Edit controls opens a tray
under the header to show, hide and reorder them. Everything about them is in
[`lane-controls.md`](lane-controls.md); the right-click menu is unchanged.

### The Patch section

The `TrackKind::Automation` track holds the lanes of modules no track plays
([below](#which-track-a-lane-lands-on)), shown as the "Patch" section with one heading per voice:
[`patch-section.md`](patch-section.md) covers the section, its headings, the shared mark on a track's lanes
and how a lane glides to a new home.

## Panel API

`showAutomationLane(LaneId)` opens the lane's track, scrolls the row into view and gives its editor
keyboard focus; `getSelectedAutomationLane()` is the lane last shown or focused.
`collectAutomationLaneOptions()` / `applyAutomationLaneMenuChoice(int)` are the headless lane
choices the mixer send tests drive: choosing an existing lane shows it, choosing an "Add lane..."
entry asks `TrackHeaderHost::addPluginAutomationLane` (find-or-create) and then shows it. The
choices re-run the collector at click time rather than resolving against a build-time snapshot:
lanes are document data mutated only on the message thread. Contrast the add-track Plugin submenu
([add-track](add-track.md#menu-options-resolve-against-a-build-time-snapshot)), whose backing list
a background thread mutates. Test hooks: `isTrackAutomationExpandedForTest`,
`laneRowBoundsForTest`, `laneEditorForTest`, `laneHeaderForTest`.

## Adding a lane from the timeline

Right-clicking a knob is not the only way to put a lane on a track. Two entry points open the same
picker of **that track's** parameters:

- the **"+ Add automation..." button** (`AddAutomationRow`,
  `Source/UI/Timeline/AutomationLanes/AddAutomation/`). On an open track with no lane it is a row:
  `AddAutomationRow::kBaseHeight` (24 px) times the same vertical zoom, text-muted 10 px, indented like the lane
  headers, in the header column; it is the track's whole fold-out (`TimelineAutomationLanes::extraHeights()`), so its
  fold arrow is how the timeline starts automation, and the lanes region behind it takes no click. Once the track has a
  lane the button is compact (`setCompact`): a `kCompactSize` (14 px) "+" in the gutter left of the last lane header's
  stripe, centred on that lane's row, adding no height; it moves with the lanes in the reorder drag. It exists exactly
  while the track is open: any open ordinary track, and the Patch section while it holds lanes.
- the track header's right-click **"Add automation..."** ([tracks](tracks.md#row-context-menu)).  Once the
  lane lands the track opens and shows it, and the "+" moves to the new last lane.

The row is a Tab stop with the accent focus ring; Return and Space press it in the same event
(`juce::Button` posts its own Return click to the message queue and has no Space handling), its name and
tooltip read "Add automation to <Track>", and a click does not take focus off the clips.

**The picker** is the Mod Matrix's `ModMatrixPicker`, reused ([chrome](../layout/chrome.md)): a search
field over rows grouped under their module's title, Up/Down/Return/Escape, a `juce::CallOutBox` anchored
on the row or header. Two small generalisations: an item may carry `searchText` the row does not show (the
module title, so typing "filter cut" finds Cutoff under "Filter 1"), and a query now matches word by word,
every word anywhere in the row or its search text (the shared `synth::ui::searchMatches`); and
`setAccessibleNames` re-words its screen-reader names. A third, for the [add-modulator picker](modulators.md#modulators): an item may carry a muted second line (`detail`, also searched) and be `enabled = false` (greyed, never highlighted or picked). `collectAddAutomationChoices` turns the host's
parameters into its items, regrouped so a module's rows are adjacent, and drops any parameter that already
has a lane.

**What a track offers** (`TrackHeaderHost::getAutomatableParameters(TrackId)`, implemented by
`MainComponentAutomationLanes.cpp`): the float and int parameters of every module
[the track plays](#which-track-a-lane-lands-on), grouped by module title, plus that module set's hosted-plugin
parameters and active Channel Strip send slots (the existing "Add lane..." sources, filtered to those
nodes). Hidden plumbing is never offered: Attenuverter, macro port nodes, and the Track In / Track Audio
sources. A parameter that already has a lane is left out, and so is one that does nothing until a switch on its
module is on (`ModuleBase::isParameterIdle`: an EQ band's threshold, ratio and so on while its Dynamic is off). For the Patch section the list is the
modules **no** single track plays (a shared effect, the master bus, an unconnected module).

**What a pick does**: `TrackHeaderHost::addAutomationLane(TrackId, AutomatableParameter)` creates the lane
**on the track the picker was opened for**, not the track the ownership rule would choose, as one undo step,
then the panel calls `showAutomationLane` (opens the track, scrolls the row in, focuses its editor). It runs
through the same helper `automateParameter` and `addPluginAutomationLane` use (`MainComponent::addLaneUndoable`:
the parameter's real range and index hint, one `recordTimelineChange`), with the target track explicit
instead of resolved inside the mutation. A node that has never been automated gets its uuid at that moment,
the same ensure-uuid step the knob path takes.

Test hooks: `setAddAutomationPickerHookForTest` (receives the picker instead of a call-out),
`addAutomationRowForTest`, `addAutomationRowBoundsForTest`.

## Reordering lanes

Grab a lane header and drag it up or down: the lanes of that track slide aside and the lane lands in the slot it was
dropped on (`TimelineAutomationLanes::beginLaneDrag` and friends, `TimelineAutomationLanesReorder.cpp`). It is the track
list's gesture (the shared `ReorderDragSession`, see [animation](../layout/animation.md#reorder-drag)): a 4 px threshold, so a
click on the parameter name still opens the Change parameter picker (it fires on release), the lifted header
drawn raised, 160 ms make-room and 140 ms settle, Esc gives everything back, and the animation lands at once when the
panel is not on screen. A lane never leaves its own track: the block is clamped to that track's lanes.

- A block is a lane row plus its modulator rows, which travel together. Only the header column animates; the curve
  editors and modulator bands follow the new order when the drop commits, as the clip lanes follow a track reorder.
- The order is `Track::lanes` order. A modulator's [amount lane](modulators.md#amount-lane) is an ordinary entry of that list that has
  no row, so the drop passes the doc index of the visible lane whose slot it took (`TimelineDoc::moveLane(lane, index)`:
  the index is where the lane ends up, clamped; a move that changes nothing is not a mutation) and the hidden lanes keep
  their relative places. One undo step (`moveLaneOrderUndoable`); the order is saved and loaded with the track.
- **Keyboard:** Alt+Up / Alt+Down (`timelineMoveLaneUp` / `timelineMoveLaneDown`, rebindable; the chord the canvas
  and mixer use to move an item one place) move the lane whose header controls or editor hold focus one visible slot,
  one undo step, the block gliding into its slot. The keys reach the lane before the control chips; in the curve editor
  they reach the points first while any point is selected (Alt+Up/Down moves those points), the lane when none is.
  The lane keeps its header, its accessible names and its focus.
- **Modulator order.** The modulator rows of one lane have an order of their own, stored with the lane
  (`AutomationLane::modulatorOrder`, below), moved with the same keys and by their own drag: see [Modulators](modulators.md#modulators).
- Not done: the drag does not auto-scroll the track list (a track's lanes normally fit on screen), and the slot the
  lifted block leaves is not outlined with the track list's dashed marker.

## Keyboard order

Up/Down walk the track list as one column: a track's row, then each of its open lanes (a lane header, followed by its
modulator rows), then the next track's row, and back. Folded lanes are not stops, and the last stop's Down reaches
"Add Track". Stepping onto a lane or modulator row also makes its track the focused one, so the routing pane follows.
Where the arrows navigate: only when focus is on the row itself (a lane header or a modulator row). Return on a row opens its menu. Up/Down on a control chip bubble to the row like any other key, and Alt+Up/Down still move the lane; any other modified
arrow is left alone. On a modulator row Left takes it to its smallest height and Right back to the height it had, and
Alt+Up/Down (the same rebindable `timelineMoveLaneUp` / `timelineMoveLaneDown`) move that modulator one slot among its
lane's modulators, from the row, any of its controls or its band; see [Modulators](modulators.md#modulators). Each lane header is named "<Parameter> automation lane" for screen readers and shows the accent ring while
it holds focus (a click on the header takes focus, see [the lane header](#the-lane-header)); a modulator row is named
"<Source> mod lane on <Parameter>" and shows the same ring. Tab on either walks its controls (a lane header: name, chips, "+";
`RowTabWalk.h`), skipping hidden and disabled ones, then goes on to the routing pane and the scale pane; Shift+Tab goes back
([focus regions](../control/focus-regions.md)). The panel's stop list is `TimelinePanelLaneKeyboard.cpp`.

## Right-click anywhere on a lane

A right-click opens the lane's own menu with its top-left at the pointer
(`contextMenuOptionsAtPoint`, see [layout](../layout/layout.md)) on: the lane header (the value readout forwards its
clicks to it), the lane's curve editor wherever it is not a handle or the curve itself (those keep Delete point and
Hold/Jump/Linear), a [modulator row](modulators.md#modulators) and a modulator's band (its curve editor included), where it opens the
row's menu (Show on canvas, Change source..., Remove modulator). The editor asks its owner through `onLaneMenuRequested`, the band through
`onMenuRequested`; neither builds a menu itself. Shift+F10 (`openContextMenu`) opens the same menu from a focused header,
editor, modulator row or band (`KeyboardContextMenuProvider`); on an editor with a stretch selected (two or more
points, or a Range tool range) it opens the selection's menu instead, as a right-click inside the stretch does: "Curve of
the selection" (Hold / Jump / Linear), then the range's items. A direct-cable modulator band is decoration that takes no
clicks, so a right-click there still falls through to the clip lanes; its row in the header column has the menu.

## Change parameter and Duplicate

Both open the "+ Add automation..." picker (`buildAddAutomationPicker`) for the lane's track. It already leaves out
every parameter that has a lane, so a lane never ends up automating a parameter twice (`TimelineDoc` refuses it too).
The host resolves the pick to a `LaneTarget` (node uuid, parameter, index hint and the parameter's real range;
`TrackHeaderHost::prepareLaneTarget`). Both items are disabled, with the reason in their text, without a host or when
no parameter is free.

- **Change parameter...** (`TimelineDoc::retargetLane`, `retargetLaneUndoable`): the lane keeps its id, track, position,
  record mode and curve. Points are stored in the parameter's own units, so each value moves onto the new range by its
  position in the old one (a quarter of the way up stays a quarter of the way up); a lane with no points takes the new
  parameter's default as its constant. The lane's modulators go with it: every routing into the old parameter's CV
  jack is cabled into the new one's at the same depth, its amount lane keeps its id, track and points (re-keyed to
  the new routing's Attenuverter) and the old routing is cut. One undo step for the lane and its modulators together.
  A parameter with no CV jack (a choice, say) still takes the lane, and the modulators stay on the old parameter; so
  does a modulator whose source already drives the new parameter's jack.
- **Duplicate** (`TimelineDoc::duplicateLane`, `duplicateLaneUndoable`; Cmd+D on a focused lane editor or header, the
  `duplicateSelection` action): the picker opens FIRST and the copy is created only when a parameter is picked, directly
  below its source on the same track with the same points (rescaled like above) and record mode, in one undo step.
  Dismissing the picker changes nothing, so there is never a transient lane without a parameter. The copy gets its
  own modulators: the same sources at the same depths into the new parameter's jack, each with a copy of the amount
  lane's points; the original keeps its own. Same no-CV-jack exception, still one undo step.

Both go through the host (`TrackHeaderHost::retargetLaneWithAttachments` / `duplicateLaneWithAttachments`,
`MainComponentLaneSubtree.cpp`), which wraps the lane's doc edit and `MainComponent::carryLaneAttachments(from, to,
track, Move|Copy)` in one graph + timeline undo step. That function is the one place that knows what hangs off a
lane (today the modulator routings, via `moveModulatorRouting` / `copyModulatorRouting`); a new kind of lane
attachment adds its branch there and is carried by both items. A host that cannot (a bare one) falls back to the
doc-only `retargetLaneUndoable` / `duplicateLaneUndoable` when the lane has no modulators.

A modulator row's **Change source...** (see [Modulators](modulators.md#modulators)) is the same idea for the source of a routing.

## Modulators

Each lane can carry modulator rows with their own amount lanes: [lane modulators](modulators.md).

## The curve canvas

`Source/UI/Timeline/AutomationLaneEditor.h/.cpp` (`synth::ui::AutomationLaneEditor`) edits ONE
`synth::AutomationLane`: one editor per open lane row. Its curve **and its points** are drawn in the owning
track's colour (`laneColourFor` -> `setCurveColour`, refreshed on every doc change, so recolouring or muting
the track recolours its lanes at once; text-muted on the Patch section). The colour is drawn through
`readableOn(colour, laneBackground)` (`TrackColour.h`): a palette colour too pale for the light theme's lane
background (amber, green) is darkened toward black, and on a dark theme lightened, until it reaches a 3:1
contrast ratio, keeping its hue. A point being dragged is accent, one the eraser has touched is error, and
every point has a 1 px outline in the lane background so it stays distinct where it sits on the line. No dot
is ever hidden: where points crowd (as in a shape stamped at a fine grid) they shrink, easing from full size toward
2.5 px as the nearest neighbour comes closer than 7 px on screen, and on to the line's own width in a run denser than
3 px, so it reads as its curve. Zooming changes the size smoothly; a size that jumps (an add, a stamp, an undo) glides
(`PointCrowding.h`, `PointDotSizes.h`, shared with [the curve editor](../control/point-editing.md)). The dot under the
pointer, the one being dragged and a selected one are full size (selected ones that crowd each other, such as a stroke just
drawn, shrink like any run), and every point can be picked:
the nearest one where they crowd, else
[the one touched last](../layout/visualizers.md#curveeditorcomponent). Under
the Draw tool the lane shows the pen cursor ([edit-tools](edit-tools.md#tool-cursors)).

X is the SAME shared `TimelineViewState` the clip lanes use, so it lines up with the playhead
pixel-for-pixel; the piano roll is the one surface that maps beats through its own zoom and scroll
instead ([piano-roll](piano-roll.md#horizontal-mapping)). Y maps the lane's own `RangeSnapshot
[min..max]` linearly onto the component's height, top = max (`valueToY` / `yToValue`). The range sits `kPlotPadPx` (8 px, less on a very short lane) inside the top and
bottom edges, so a point or the line at the maximum or minimum is drawn whole instead of half or fully outside the lane.

The curve is sampled every ~2 px by building a local `TimelineSnapshot::Point[]` from the lane's
breakpoints and calling `AutomationKernel::evaluate` with a fresh `AutomationCursor`, plus a stop at
the exact x of every point, evaluated just before and at its beat
(`AutomationLaneEditorCurvePath.cpp`), so a step narrower than a sample (two points one tick apart)
is drawn straight down instead of as a 2 px ramp.

**Why it is re-derived on every repaint rather than cached.** Paint is not hot, and this is the
SAME evaluator the audio thread uses, so the canvas can never show a shape real playback would not
produce.

### Point value bubble, grab cursor and the flat-line drag

The point under the pointer, or being dragged, shows a value bubble above it (below it when the point is at
the top of the lane): `AutomationLanes/PointReadout/PointValueBubble.{h,cpp}`, owned by the editor and painted
last in its `paint()`, so it is not a child and never takes focus. It fades in 160 ms and out 110 ms through
an `AnimationDriver` (resumed from the current opacity when a fade is interrupted), lands at once under
Reduce Motion (`prefersReducedMotion()`) or off screen, and repaints nothing once settled. While a point is
dragged the bubble follows its previewed value; an exit mid-drag does not drop it. The text is the
parameter's own text for the value (`AutomationLaneEditor::valueToText`, which `TimelineAutomationLanes`
sets to `laneValueText`, the lane header's path through `TrackHeaderHost::getParameterValueText`), falling
back to the plain number. Later per-point features (header readout) extend
`PointValueBubble` and the editor's `updateHover()`.

Under the Pointer tool the grab hand (`dragGrabCursor()`, see
[the drag cursor rule](../layout/animation.md#drag-and-drop-cursor)) shows only once a drag has started: moving a point
or the selection, scrubbing the curve, or dragging an empty lane's flat line. Hovering a point, the curve or the box shows
the plain arrow. The Draw tool keeps its pen.

A lane with NO points plays its constant value (the range default). Pressing within a handle's reach of that
flat line and dragging vertically moves the value by the pointer's travel, clamped to the range, with the
bubble showing it live; nothing is written until mouse-up, which commits through
`TimelineDoc::setLaneConstantValue` as one undo step. Once the lane has a point the line is a curve and this
drag does not apply.

The bubble of a hovered point is also a button onto the value box: it stays while the pointer is on it or in the gap
between it and its point (no timer), takes an accent outline and the pointing-hand cursor, and a click turns it into the
box. A point under the pointer always wins, so the label never takes a neighbour's drag, and under the Draw, Erase and
Range tools it is only a readout.

### Typing a point's value

One box, `AutomationLanes/PointReadout/PointValueField.{h,cpp}` (a `juce::TextEditor` child of whoever shows it), with
its value text selected. Its content for one opening is a `LaneTypedEdit`, made by
`AutomationLaneEditor::beginTypedEdit` (`AutomationLaneEditorValueField.cpp`) from the points selected at that moment.
The ways in:

| Way in | Where the box opens | Which points |
|---|---|---|
| Return with the keyboard cursor on a point | Right of the point (left when there is no room) | That point |
| The point's menu, **Edit value…** above **Delete point** (right-click, or Shift+F10 with one point selected) | The same | That point |
| Click on the hover value label | In the label's place | That point |
| The lane header's value slot (click, or Tab to it and press Return) | In the header, also with the points scrolled out of view | Every selected point |

A modulator row's amount lane has all four: its row shows the slot in the amount's place while points are selected
(`SelectedValueEntry` is shared by both kinds of row), and its values read and type as percent. A double-click on a
point removes it ([automation points](automation-points.md)); a double-click on empty space adds one.

- **Several points** (header slot). "+500" or "-500" moves every selected point by that; a plain value sets the first
  and moves the rest by the same amount. Each value is clamped to the range, in one undo step, and the points stay
  selected. A bare number is in the unit the values are read in (`relativeDelta`). Text left as it was writes nothing.
  With one point selected the text is a value, so "-500" is minus five hundred.
- **Parsing.** `AutomationLaneEditor::textToValue` (set by `TimelineAutomationLanes` to `laneTextToValue`) turns the text
  into a lane value through `TrackHeaderHost::getParameterValueFromText`, the inverse of `getParameterValueText`:
  `MainComponent` resolves the lane's parameter and uses its own text-to-value, so "-12" on a dB parameter is -12 dB.
  With no host, or a parameter that does not resolve, the text is read as a plain number with an optional unit ("-12",
  "-12 dB", "3.5%"; `PointValueField::parseNumber`) in the lane's own units. Text with no digit is refused before any
  parser sees it, because a parameter's text-to-value reads "abc" as 0. The result is clamped to the lane's range.
- **Commit.** Return changes only values (beats, tensions and curves are kept) through `commitPointEdit`: one undo
  step, none when nothing changes. The dots ease to their new values (at once under Reduce Motion).
- **Invalid text** keeps the field open, draws its text and outline in the theme's `error` colour and commits nothing;
  typing again clears it. Losing focus commits text that parses and discards text that does not, like the inline label
  editors. The field closes by itself when its point is removed (undo).
- **Escape and Return are handled in `PointValueField::keyPressed`**, before `TextEditor` posts them as command
  messages, so the field closes inside the key press and no listener callback ever hides or refocuses it (see
  [the inline label editors](../layout/chrome.md#inline-label-editors-and-accessibility)). The field is a permanent
  child that is hidden, never deleted, while closed.
- **Motion.** The field fades in 160 ms and out 100 ms through an `AnimationDriver` (no new timer), landing at once under
  Reduce Motion or off screen. The value bubble steps aside while it is open.
- **Accessibility.** The field is Tab/keyboard-reachable while open, has the accent focus ring (`paintFocusRing`), the
  accessible title "Value of <parameter> point" (`AutomationLaneEditor::laneLabel`) and a tooltip naming Return and
  Escape.

### Selecting, moving and stretching points

Point selection, the keyboard and glide moves, Cmd+D and the stretch box have their own doc: [`automation-points.md`](automation-points.md).

## Tools

`AutomationLaneEditor::Tool` stays the editor's internal enum; the lanes have no tool row of their
own and follow the timeline's edit tool ([edit-tools](edit-tools.md)) through one function,
`automationToolFor(EditTool, shiftDown, DrawShape)` (`AutomationLanes/AutomationToolMapping.h`):
Select → Pointer, Draw → Pencil (Line while Shift is held at mouse-down, or when the Line shape is
picked), Erase → Eraser, every other tool → Pointer. The periodic Draw shapes and the Range tool's
lane range are taken before the tool mapping is consulted ([Draw shapes](#draw-shapes-and-the-lane-range)). `TimelinePanelComponent::setActiveTool` fans the tool out to every editor
(`setEditTool`), and the editor re-reads Shift at each mouse-down.

| Tool | Gesture |
|---|---|
| Pointer | Drag a HANDLE moves it (the whole selection when it is selected, [points](automation-points.md#selecting-points)) — beat snapped via the shared view-state snap, value clamped to the lane's range; tension and curve carry over untouched. Drag a SEGMENT (on the curve, not a handle — hit-tested first) scrubs the segment's LEFT point's tension, ±0.01 per vertical pixel, clamped to `[-1, 1]`, following `AutomationKernel`'s own "shape comes from the LEFT point" contract. The second press of a double-click on empty space adds a point at that (beat, value), Linear, tension 0; holding it drags the point, in the same undo step |
| Pencil | Freehand drag collects raw (beat, value) samples — no snapping, that is the point of freehand. On mouse-up they are thinned by `synth::AutomationRecorder::thinPoints` (reused, not re-implemented — its RDP helper is `public static` precisely so a second caller can reach it) at the SAME `kThinningEpsilonFraction` scaled to the lane's own range, and replace whatever existed inside the dragged beat span |
| Line | Drag previews a straight line from press to release; mouse-up replaces the dragged span with exactly the two snapped endpoints, Linear |
| Eraser | Drag removes every handle it touches — collected into a set as the pointer passes over them (dimmed in the preview), deleted on mouse-up |

Right-click a SEGMENT (on the curve itself) shows a "Curve of this segment" header with Hold, Jump and Linear, ticking
the current one (Hold keeps the left value, Jump plays the right value from the segment's start) (`AutomationLaneEditorCurvePath.cpp`; the headless hook is `applySegmentCurveChoice(beat, curve)`).
Inside a selected stretch (the Range tool's selection, else the selected points' span) the header reads "Curve of the
selection" and the items set every segment of the stretch, so they act on what is selected like the Create custom LFO
item below them; an item is ticked only when every segment it would change already has that shape. A pick melts the old
curve into the new one and is one undo step (nothing when no segment differs); its undo melts back. Right-click a HANDLE shows `{Delete point}`. Right-click anywhere else
on the lane opens the lane menu ([below](#right-click-anywhere-on-a-lane)).

Escape clears in-flight tool-drag state (a box included) and returns `true`; when idle it clears a point selection
and returns `true`, and returns `false` when there is nothing to clear so the key falls through to the panel.

## Draw shapes and the lane range

The Draw tool puts down one of seven ready-made shapes, or one of your own (below) (`synth::ui::DrawShape`, `AutomationLanes/LaneShapes/DrawShape.h`):
**Free** (the freehand pen; Shift+drag still draws a straight line), **Line** (a straight line), and five
periodic shapes, **Sine**, **Triangle**, **Saw**, **Square** and **Noise** (random steps, below). The panel owns the shape next to the edit
tool and pushes it to every lane editor the same way (`TimelinePanelComponent::setDrawShape`), the
[amount lanes](modulators.md#amount-lane)' editors included (`ModulatorBand::setDrawShape`), so a box stamp works on an LFO's
amount too and creates its lane like a first pen stroke. The Range tool works there as well (see the lane range below).

**The pen and its shape flyout.** The Draw tool button (`DrawPenButton`) shows the icon of the current shape, so it
always shows what the tool will draw, centred in the full button, which is as wide as the other tool buttons. It paints the shared menu notch (`SideMenuMark.h`: a small triangle in the lower-right corner, 8 px a leg, 3:1 against the fill lit and unlit in every theme; see [the notch](edit-tools.md#the-side-menu-notch)) and has no split chevron half. When the
shape changes the icon crossfades from the old to the new (`AnimationDriver`, `motionMs(160, 80)`: instant under
Animations: Off and when the panel is not on screen). A press in the corner notch (`kSideMenuCornerSize`, 12 px), a right-click on the button (it never picks the tool), pressing
and holding the button for 400 ms (it opens on the hold, without waiting for the release, and that release does not
also pick the tool) or the shape-menu key opens the flyout, all through the button's `SideMenuGesture`; a
plain click just picks Draw. One tooltip names the Draw key, the three ways to open more shapes and the shape-menu key (Shift+8); the screen-reader description is "More shapes" with that key. The transport row has the same layout whatever the tool.

The flyout (`DrawShapeFlyout`) is a `juce::CallOutBox` under the button on an opaque themed panel of its own (the theme's window colour, `border` outline and corner radius, painted by the content: the call-out's own bubble is JUCE's translucent dark scheme and would show through) with seven rows and, under a rule, **Draw your own...**: the shape's icon, its name and
its shortcut right-aligned (read through `shortcutHintFor`, so a rebind shows). The current shape's row is lit, and its shortcut takes the primary ink so it holds 4.5:1 on the lit tint. It
opens through `launchPopover` (the plain `PopupMotion` fade under Reduce Motion; at once under Animations: Off) and
closes only through `PopupMotion::dismissCallOut`. Picking a row (click, Enter or Space) closes it and calls
`TimelinePanelComponent::pickDrawShape`, which sets the shape, switches to Draw and stamps it over a lane range if
one is selected, so Range-drag, then a pick from the flyout, stamps in one go. Keyboard: focus lands on the current
shape's row; Up/Down move (wrapping; with Noise current, Down past the last row reaches the Smooth bar), Home/End jump, Escape closes. A row's own chord (Shift+1..7, or its rebinding, the same match the panel's shape keys use) picks that shape while the menu is open, through the same close-then-pick path as a click; any other Shift+digit (Shift+8, 9) is consumed and closes the menu, so it never stays open ignoring keys and the bare-digit tool change never also runs. Each row is a Tab stop with the accent focus
ring, is titled "Sine shape" and has a tooltip naming its key ("Sine shape  (Shift + 3)", with the Shift symbol on macOS). The Draw button's tooltip
names the flyout key beside the tool's own ("Draw  (8) · shapes: Shift + 8"). Headless tests take the flyout
through `test_hooks::drawShapeFlyoutHookForTest()` instead of a CallOutBox.

**Icons.** Every icon is a stroke path in a 24 x 24 box with a 1.8 px round stroke
(`LaneShapes/DrawShapeIcons.h`, shared by the pen and the rows). Free is a pen drawing a wobbly line, Sine the clean
wave, Noise a jagged zigzag; the other shapes are the line and the three stepped waves.

**Keys.** Shift+1..Shift+7 (`timelineShapeFree`..`timelineShapeNoise`, rebindable) pick Draw and that shape,
and stamp it over the lane range when there is one. Shift+8 (`timelineShapeMenu`, "Open shape menu", rebindable)
opens the flyout; it only opens it. Pressing the Draw key again while Draw is the tool steps to the next shape,
wrapping after Noise.

**The box stamp.** With a periodic shape, a drag on a lane draws a box: its x edges are the press and the
pointer, both snapped; its y edges are the swing (low and high value). The shape previews inside a dashed box
with a chip such as "8 cycles · 2 bars" beside the pointer ([animation.md](../layout/animation.md#tooltips)). With snap on, one cycle is one snap step (`divisionBeats`): the grid sets
the cycles. With snap off the count is yours (`AutomationLaneShapeGesture::countApplies`): a cycle is one beat until
you change it. **Option** held during the drag freezes the box and turns up and down into the count in the same
width (up: more, down: fewer, 12 px a cycle, `CycleCountStepper`, the same stepper as the shape windows' pen, so the
two Draw surfaces count alike; the preview wave eases into the new count, [animation.md](../layout/draw-count-glide.md)); **[** and **]** step it by key, in a drag or between boxes (between boxes, per bar; a
note on the lane says how many). The count never passes what fits under the lane's point cap
(`TimelineDoc::kMaxBreakpointsPerLane`, checked with the points the box leaves), so the count asked is the count
drawn, and the chip adds "(most that fit)" at the limit. With snap on, Option and the keys say "A grid sets the
cycles: turn Grid Off to change the count" and change nothing. The keys are plain brackets read by the lane (not a
rebindable action, like the shape windows'), and never while a text field has the keyboard. The lane steps them
with Draw followed and a periodic shape; they are also claimed at the timeline panel (`handleDrawShapeKey`), so with
Draw as the tool they are taken from every focus owner of the timeline view (a header, the transport, the track
column): they step the lane drawing a box, else the lane or modulator band holding focus, and are consumed even when
nothing can step (a Free pen, no lane) so macOS never plays its error beep. The width is remembered for this lane editor's life, not saved. Esc cancels. On release every point inside the span is replaced by the generated shape in one
`editBreakpoints` call, one undo step.

**Generation** is a pure function, `generateShapePoints(shape, start, end, cycleBeats, lo, hi)`
(`LaneShapes/LaneShapeGenerator.h`): Sine is 16 Linear points per cycle starting at the middle going up;
Triangle is 2 points per cycle; Saw ramps up and drops through a Hold top point placed a sliver
(`sawDropBeats`, at most 1/960 beat) before the next cycle, because a lane's beats are unique; Square is two
Hold points per cycle. A closing Linear point sits exactly at the span's end, so the segment into any point
after the span keeps its meaning. `estimateShapePointCount` bounds the size first: a stamp that would take the
lane past `kMaxBreakpointsPerLane` is refused before anything is generated, with no undo entry, and the lane
shows why for a moment.

**Noise.** A box stamp of Noise makes one random value per cycle, which the chip, the notes on the lane and
the keys call a **step** ("12 steps · 3 beats"). Each new stroke picks a seed when it is pressed, and a step's value
is a function of the seed and the step's number (`noiseStepValue`), so the preview is what the release commits,
**[** and **]** add or remove steps without reshuffling the others, and redo brings the same values back.
**Smooth** (0 to 100%) is the fraction of each step spent easing from the step before: 0% is held points, 50%
rounded steps, 100% one continuous curve, never outside the box. While Noise is the current shape, the shape
list carries a Smooth bar under a rule (`SmoothRow`): drag it, or press Down past the last row and use
Left/Right (Shift for 1% instead of 5%); Up returns to the list. It is remembered for the next stroke, like the
shape, and not saved with the project. The shape windows' pens do not offer Noise (`kWindowDrawShapes`).

**A shape of your own.** The list's last row, **Draw your own...**, opens the ["Draw or type" box](../layout/shape-formula.md#the-box). Use makes what was drawn or typed the pen's shape
(`DrawShape::Formula`): it is periodic, so the box stamp, the snap and count rules, the preview and the lane range all
treat it as they treat a Sine, one cycle of it per cycle of the box. Where a cycle ends at another value than it
starts, it drops through a Hold point like the Saw. It is kept for the next stroke, not saved with the project.

**The lane range.** With the Range tool, a drag on a lane selects a snapped beat span on that lane only
(`LaneRangeSelection`: one lane range at a time across every lane, owned by `TimelineAutomationLanes`). It is
painted like the clip lanes' range, a wash with accent edges. Esc clears it, and so does a press anywhere
else: on a lane with another tool, or anywhere in the clip lanes (which also covers starting a clip range).
Starting a lane range clears the clip range. Picking a tool keeps it, so Range-drag, then a shape (its key, or
Draw and its button) stamps over the span at the lane's full height (min to max); Line ramps from the curve's
value at the start to its value at the end; Free does nothing. Delete or Backspace removes the points inside
it. Each is one undo step, and the range stays for the next verb. Stamped points are ordinary breakpoints:
Select moves them, the eraser removes them.

**On a mod row.** The Range tool also selects a stretch of a modulator row's amount curve, and the shape and Delete verbs
act on that curve, each as one undo step (the band commits every edit of its private editor as one step on the real
doc). The band is handed the same `LaneRangeSelection` as the lane editors (`ModulatorBand::setLaneRange`), but its
editor works on a private doc whose lane ids repeat the real ones', so a lane id cannot say where the range is: the
range records the editor that began it (`LaneRangeSelection::getOwner`), and every question about it (is it on this
editor, which editor do the verbs go to, does this lane header have a range) goes through that owner. With no amount
lane yet a band has nothing to select: only the Draw tool takes the press there (it starts the curve), the other tools
fall to the knob drag, and the band shows the plain arrow for them. A range on a mod row never offers
[Create custom LFO](#create-custom-lfo-from-a-range): that is for a lane's own curve only.

`AutomationLaneShapeGesture` holds all of this for one editor. The editor forwards its mouse, key and paint
calls to it first, so the editor's own tools are unchanged.

## Create custom LFO from a range

Right-click a lane that holds the lane range, or two or more points selected with the Select tool (its header, or the
curve editor away from a handle), and the lane menu's first item, **Create custom LFO**, (also offered by a right-click
inside that stretch on the curve editor, see [lane controls](lane-controls.md#create-custom-lfo-from-the-range)) turns
the drawn movement inside the range into a NEW LFO whose Custom wave is that shape, so playback sounds the same and the
LFO can then be reused elsewhere by drawing its amount band over other bars. It always adds an LFO (a lane that already
has modulators gets another row). One Cmd+Z removes the LFO, its row, its amount lane and puts the lane's points back;
Redo re-applies all of it, the wave included (it rides the node's saved state).

- **Which stretch.** The Range tool's selection on the lane if there is one, otherwise the points selected on the lane with the Select tool
  (click, Shift-click or a box) once there are two or more: from the first to the last selected beat
  (`AutomationLaneEditor::pointSelectionSpan`, read by `TimelineAutomationLanes`'s `laneRangeProvider`). One point or none is no stretch and
  the item says "select a range first". Everything below is the same for both, and the Range selection wins when a lane has both.
- **What it makes.** An LFO on Custom, Sync, Retrig off, unipolar. Its rate is the smallest of the LFO's straight rates (1/128 up to 8/1,
  i.e. 8 bars; the triplets and dotted values are never chosen) that fits the range, so 1 bar is 1/1, 3 beats is also 1/1 (the drawn part
  fills the first three quarters of the cycle and the last value holds to the end), 2 bars is 2/1. Its Level is the CV the drawn movement
  needs on the parameter's modulation input, by the module's own law ([CV laws](../modules/modulation-cv-laws.md), so a cutoff is measured
  in its exponential sweep, not in knob travel), rounded up to the knob's 0.01 step with the wave drawn that much lower so the product is
  exact (a move that needs more than 1 is clamped there). The lane is flattened inside the range at the lowest value the curve reaches, so
  base plus the LFO plays the drawn move. Its Phase offset is `frac(-start / cycleBeats) * 360` degrees, so under the song-locked phase of a
  synced LFO the cycle begins on the range's first beat. The routing's depth is full and its amount lane is 0 outside the range and +1
  inside.
- **The wave.** A few points joined by straight lines and curves (each point's `bend`), in CV over the drawn height (`CustomLfoWaveFit`).
  With up to 24 breakpoints inside the range, the points are the range's two ends and every breakpoint (a Hold segment is a step: two points
  at one `x`, which `LfoCustomWave` reads right-continuously), and a stretch may stray 0.10 of the height from the curve. A freehand drawing
  with more keeps the ends, its jumps, its lowest and highest and each peak or valley that swings more than 0.03, and may stray 0.03. Each
  stretch takes the one bend that misses least (a straight stretch stays straight); one that still strays too far is split where that helps
  most, on a lane breakpoint if one is close, up to the wave's 256 points. A point that adds nothing is dropped. Level and the base value
  come from every breakpoint in the range, so a dense wiggle is never called flat.
- **The lane.** Inside the range every breakpoint goes and one Hold point at the range start sits at the base value; a
  Hold point 1e-6 beats before the start keeps a sloped segment arriving at the range as it was, and the point at the
  range end takes up the curve in the shape of the segment it was in (a point already there is put back as it was). A
  tension on the segment around the end is kept but its curve restarts at the end.
- **Disabled, and why.** The item stays in the menu and says why in its own text: "(select a range first)" (no range,
  or the range is on another lane), "(no CV input)" (the parameter has no CV jack), "(range longer than 8 bars)",
  "(range is flat)" (the move needs less than 1/10000 of CV), "(lane has too many points)".
- **Motion.** The old curve melts into the flat line: the editor keeps the old shape and cross-fades it out over the range (200 ms, 80 ms under Reduce Motion, at once under Animations Off or off
  screen) while the old points shrink away, repainting only the range's rectangle. The new modulator row and band fade and grow in like any new routing, and a row whose routing goes (Undo) is replaced
  by a picture of itself that fades out in a closing gap where it stood (`TimelineAutomationLanes::retireModulatorRows`; dropped at once off screen or under Animations Off, and deleted as soon as its
  fade and gap end, see [lane-motion.md](lane-motion.md)).

The math is `CustomLfoFromRange` with `CustomLfoWaveFit` (`LaneShapes/`, pure, one plan for the menu's enabled state
and the command). The command, `TrackHeaderHost::createCustomLfoFromRange`, is `MainComponent`'s: one
`recordGraphTimelineAndMacroChange` around `GraphEditor::addLfoModulator`, the LFO's settings, the amount lane and
`TimelineDoc::editBreakpoints`; `TimelineAutomationLanes` arms the lane's melt first and spends the range after.

## One gesture, one mutation

Every preview above is strictly component-local (a handful of `preview*_` members, read back by
`paint()`) and NEVER touches the doc during `mouseDrag` — commit happens exactly once, on mouse-up.

The subtlety: `TimelineDoc`'s own single-point mutators (`addBreakpoint` / `removeBreakpoint`) each bump the revision
counter independently, so a gesture that touches several points — Pencil's thin-and-replace, Line's
remove-span-then-add-two-endpoints, a Pointer move to a different beat, Eraser's multi-point sweep — calling them in a
loop would cost one revision bump, i.e. one audio-thread republish, PER POINT instead of per gesture.

`TimelineDoc::editBreakpoints(laneId, removeBeats, addPoints)` is the batched primitive that fixes
it: it removes every existing point at a beat in `removeBeats`, then inserts every point in
`addPoints` (validated and clamped exactly like `addBreakpoint`), as ONE `applyMutation` call
however many points move either way. Every multi-point gesture routes through it; only the
genuinely single-point ones — tension scrub, curve toggle, double-click-add, record-mode select —
still call a plain single mutator, because those already cost exactly one bump on their own.

## The knob entry point

A card's generic knobs (built by its card body, `CardBody::createKnob` in `Source/UI/Graph/CardBody/CardBody.cpp`)
attach the `ModuleComponent` as a `MouseListener` on the slider (`addMouseListener(&card, false)` — safe because
the card owns the card body and so outlives every child slider).

`ModuleComponent::mouseDown` checks `e.eventComponent != this` FIRST — a hit on a child fires the
SAME override, in the CHILD's local coordinate space, which the body-click geometry further down
must never see — and, on a right-click, shows `"Automate '<Param>'"` via a
`juce::Component::SafePointer<ModuleComponent>` (the popup's callback is async, so the module can
be gone by the time it fires) that calls `owner.onAutomateParameterRequested(nodeId, paramId)`. That
is a `GraphEditor` host seam mirroring `onSaveSnippetRequested` exactly: `GraphEditor` owns no
`TimelineDoc`, so it hands the pair back to the one component that owns both the doc and the graph.

`MainComponent::automateParameter(nodeId, paramId)` — public, and also the test's headless hook —
resolves the node's uuid (ensure-uuid, mirrored into the processor, the same idiom
`createTrackInNode()` and `AIStateMapper` use at every uuid writer site), picks the lane's track
([below](#which-track-a-lane-lands-on)), binds a lane with the parameter's real
`NormalisableRange` (`addLane` dedupes doc-wide — a repeat call for an already-automated parameter
is a no-op that returns the existing lane), opens the timeline panel via the SAME toggle-button
click path `simulateToggleTimelineClick()` uses if it is hidden, and shows the lane under its track
(`showAutomationLane`).
Track creation (fallback case) and the lane are one undo step.

## Which track a lane lands on

A lane sits where its module sits: on the track that plays the module, else on the doc's one
`TrackKind::Automation` track (found or created), drawn as the Patch section. The rule is
`synth::resolveLaneHomes` (`Source/Timeline/TrackOwnership.{h,cpp}`, pure), and `synth::LaneHomeModel`
(`Source/MainComponent/`) feeds it from the live graph, macros and doc. In order:

1. **Group.** A module in a group that belongs to a track (it holds that track's channel strip; nested groups
   count, the nearest track's wins) belongs to that track, whatever the cables say. A second track playing into
   that chain does not take the group away: the lane is marked shared instead. When several tracks reach the
   strip, the group is the one's whose Track In is in it, else the first in timeline order.
2. **Cables.** Else a module one track plays belongs to it: what its start node (Track In / Track Audio)
   reaches, plus feeders whose owned cable neighbours all belong to it, never through a sink (Master, Audio
   Output, bus strip) and never into a sidechain key (a kick that ducks a bass does not play it; what only feeds a
   key joins the track it keys). What a note source no track reaches plays on its own is not adopted as a feeder.
3. **Patch.** Everything else: a **voice** (what one unowned Sequencer alone reaches), **Shared** (two voices
   or two tracks play it), or the **Master** / bus it is. Modules no start reaches are grouped by cables.

A pure modulator (modulation consumers, no cable leaving, nothing modulating it) follows what it modulates;
one in a track group stays with that track. A cable into an LFO or Attenuverter (a retrigger) is ignored, and a
cable out of one is a modulation edge. `synth::resolveTrackOwners` is the cable half alone (rules 2 and the
modulator rule, groups ignored), the claim auto-arrange makes for its track rows
([layout](../layout/layout.md#auto-arrange)); duplicating a track uses it.

**When lanes move.**

- A new lane, from a knob, the "Add lane..." choices or the pickers, starts in its module's home.
- A graph or group edit moves the lanes of the modules whose home it changed, in the same undo step
  (`AppUndoManager::setLaneRehomer`). Lanes of every other module stay where they are, so a lane placed by hand
  ("Move to track") stays until its own module's home changes, and undo puts it back. An edit that applies first
  and records afterwards (`captureBeforeState`, then `pushSnapshotFromCapture`) reads the homes at the capture.
  `recordGraphChangeSince` (the card layout editor, which changes no cable or group) moves no lane.
- Opening a project and an AI timeline batch run `LaneHomeModel::moveUnassignedLanesHome`, which moves only the
  lanes on the Automation track to their modules' homes. On load it is part of the load, not an undo step.

A move keeps the lane's id, points, record mode and range (`TimelineDoc::moveLaneToTrack`), and an Automation
track emptied by it (no lanes, no clips) is removed. A lane whose module is not in the graph stays put: it is
kept (never deleted with its module) and reads "Missing module"; a module that is there without the control reads
"Distortion, no such control". Either header offers two buttons in place of its chips: choose a new control, and
delete the lane. An [amount lane](modulators.md#amount-lane) whose source module was deleted reads "Missing module"
above the control it moved and offers delete only. One whose target module was deleted reads "Mod → Missing module"
under its source's name and offers both: the choose button lists the controls the source can be cabled to, and picking
one [moves the modulation](modulators.md#move-to-another-control). A lane whose Attenuverter is gone offers delete only.
See [`modulation.md`](../modules/modulation.md) for the user-facing description of the right-click route.

## A lane follows its send through a reorder (FRO296)

`TimelineDoc::swapLaneParams(nodeUuid, paramA, paramB)` retargets whichever of the two `(nodeUuid,
paramId)` lanes exists to the OTHER paramId, in place — a rebind, never a delete+recreate, so a
lane's points and record mode survive untouched. It exists specifically for a mixer send-slot swap
(`synth::swapSends`/`synth::moveSendRow`,
[`docs/mixer/sends-and-buses.md#slots-are-sparse`](../mixer/sends-and-buses.md#slots-are-sparse)):
`MixerPanelComponent::moveSendRow` — the one place that owns the graph, the `TimelineDoc` AND the
macros together — replays the exact `(slotA, slotB)` sequence `synth::moveSendRow` applied to the
graph, calling `swapLaneParams` once for `sendALevel`/`sendBLevel` and once for
`sendAPan`/`sendBPan` per swap, all inside the SAME
`AppUndoManager::recordGraphTimelineAndMacroChange` transaction as the slot swap itself. A lane on
neither side of a given pair is left alone (no lane is created); a lane on exactly one side just
gets the other's paramId, same as `rebindLane` (the nodeUuid half of this shape) leaving an unbound
side untouched.

This is a NEW, narrow case rather than a use of `rebindLane`: `rebindLane` only ever changes a
lane's `nodeUuid`, and the doc-wide one-lane-per-parameter invariant it enforces (reject if some
OTHER lane already owns the target identity) would make a true SWAP between two lanes on the SAME
node impossible to express as two sequential `rebindLane` calls — the second call would always
collide with the first's own new identity. `swapLaneParams` mutates both sides in one
`applyMutation`, so the invariant never sees an intermediate, colliding state.

## Tests

`AutomationLanesReorderTests.cpp` (the header drag, Esc, click versus drag, the track boundary, Alt+Up/Down, Alt+Up on an editor with a point selected, a rebind)
and `Tests/Timeline/TimelineDoc/TimelineDocLaneOrderTests.cpp` (`moveLane`, save and load; the saved, copied and kept
`modulatorOrder`) cover the reorder. `AutomationLanesModulatorLinesTests.cpp` covers the two
lines (the overlap sweep, Sync's cross-fade, the fade by height, hit-testing, Tab, Left/Right, older projects),
`AutomationLanesModulatorOrderTests.cpp` the order (rows sorted by the stored order, Alt+Up/Down from the row, a control and
the band, one undo step, the same row kept, the ends, a rebind). `AutomationLanesModulatorDragTests.cpp` covers the row drag
(a real press and drag on the row: reorder within the lane as one undo step, Esc, a click under 4 px, the drop line, a lane
that cannot take the row, the host call on a drop onto another lane) and, against a real `MainComponent`, the move
(routing on the new lane, the amount lane kept, the row at the drop index, one undo, a lane with no CV jack changing
nothing); `AutomationLanesCarryTests.cpp` also covers the carried `modulatorOrder`.

`Tests/UI/Timeline/AutomationLanes/AutomationLanesMenuTests.cpp` (right-click at the pointer on the header and the editor,
handle and segment keeping their menus, the menu key), `AutomationLanesRetargetTests.cpp` and
`AutomationLanesDuplicateTests.cpp` (the pickers, one undo step, no duplicate parameter, dismissal),
`AutomationLanesLaneMainTests.cpp` (the same against a real `MainComponent`, Cmd+D through its key handler) and
`Tests/Timeline/TimelineDoc/TimelineDocLaneRetargetTests.cpp` (the doc operations). The control chips' tests (`AutomationLanesControlChipsTests.cpp`) are in [`lane-controls.md`](lane-controls.md#tests).

`Tests/UI/Timeline/AutomationEditorTests.cpp` — `AutomationLaneEditor` gesture and
publish-discipline coverage (mirroring the `TimelineClipLaneArea` / `PianoRollComponent`
hand-built-`juce::MouseEvent` idiom against a bare `TimelineDoc` + `AppUndoManager`), the panel's
lane rows in brief, and `MainComponent` integration tests for the knob entry point and which track
a lane lands on. `Tests/UI/Timeline/AutomationLanes/` covers the lane rows in depth: the fold arrow
by mouse and keyboard, what a click at each y hits, the curve tools through the timeline's edit
tool, the lane header's record mode, move and delete with undo, the value readout, the Patch
section (order, 26 px row, reorder, removal in the same undo step), the zoom anchor with lane rows,
and a saved project with lanes and a macro LFO reopening, and the "+ Add automation..." row and header menu
entry (`AutomationLanesAddRowTests.cpp`, with the MainComponent side, what each track offers and where a
pick lands, in `AutomationLanesAddMainTests.cpp`). Modulators: `AutomationLanesModulatorRowTests.cpp` (layout,
hit testing, row controls and names against a stub host), `AutomationLanesModulatorMainTests.cpp` (add, macro
join, no CV jack, a hand-patched cable, remove, undo), `AutomationLanesModulatorMacroRemovalTests.cpp` (rows
and Remove through macro ports, nested and either chain shape, a shared LFO, the preference off) and `AutomationLanesModulatorEditTests.cpp` (row edits and
their undo, the CV moving across a render and stopping at depth 0, a saved project reopening with its row).
Amount lanes: `AutomationLanesAmountModelTests.cpp` (`writeAmountLane`, the readout text, the sections format
read back and turned into amount points), `AutomationLanesAmountBandTests.cpp` (real presses routed to the band
or its editor: the first stroke creating the lane in one undo step, the knob drag and keys as graph steps, the knob drag's hand cursor and bubble,
double-click, editing and erasing the last point, the bipolar picture, names and the accessible value) and
`AutomationLanesAmountIntegrationTests.cpp` (hidden as a lane, an orphaned lane row after a canvas delete,
Remove modulator with and without the LFO, Move to track, a saved project reopening, and a project saved with
sections inside a macro migrated on load); the row's readout is in `AutomationLanesModulatorRowTests.cpp`; **Change source...** is in `AutomationLanesChangeSourceTests.cpp` (item shown/hidden by the host, the picker's groups, ticked current source and New rows for LFO and envelope rows, the real re-key, the source channel and the one undo step); the lane headers' markers, name buttons, click-to-focus, Info tooltips setting, mod row alignment and New LFO / New envelope against a real `MainComponent` are in `AutomationLanesLaneHeaderTests.cpp`; the **Change parameter / Duplicate carrying modulators** is in `AutomationLanesCarryTests.cpp` (both routings and their amount lanes moving or copied, the original untouched, one undo step each, a parameter with no CV jack, and a pick reaching the host call); the
applier driving an attenuverter's `amount` from a lane is in `AutomationApplierTests.cpp`. Draw shapes:
`LaneShapeGeneratorTests.cpp` (points per cycle, where each shape starts, the saw's drop, the square's holds,
partial cycles, the estimate), `AutomationLanesShapePaintTests.cpp` (the preview stroke read back from
rendered pixels mid-drag; crowded dots small, the hovered one full size, all full size zoomed in) and
`AutomationLanesPointBubbleTests.cpp` (the value bubble on hover and drag with its text and fallback, the grab
cursor, the flat-line drag as one undo step, its clamp, and the editor's accessible name),
`AutomationLanesPointValueFieldTests.cpp` (double-click and Return opening the field with its text selected, a typed
value as one undo step keeping tension and curve, a unit, Escape, invalid text, the clamp, an unchanged value, empty
space still adding a point, the parameter's own parser, focus loss, one of several selected points, the field closing
when its point goes) and `AutomationLanesPointSelectionTests.cpp` (click, Shift-click, box, Escape, Select All, multi-drag with its clamps as one
undo step, Delete/Backspace, nudge, the keyboard cursor, copy/cut/paste, the selection following the doc, the accent
dot read back from pixels, the description) and `LanePointMathTests.cpp` (the selection set, rigid-block move,
replace, the settle beside a dot a move would land on, box test, clipboard and the glide's state machine) and
`AutomationLanesDragKeepsDotsTests.cpp` (a drag and a key hold across five dots delete none, a duplicate's joint
survives a small drag with snap on and off, the last drag frame equals the drop, the one-tick step drawn vertical,
read back from pixels); the surface routing of Cmd+A/C/X/V is in
`FocusArbitrationAutomationLaneTests.cpp`,
`CustomLfoFromRangeTests.cpp` (the rate chosen per range length, the wave and level, the phase offset, base plus the
LFO reproducing linear, held, bent and skewed-range lanes, the 64-point budget, the flattening leaving every beat outside
the range as it was) and `AutomationLanesCustomLfoTests.cpp` (the menu item first, its disabled texts, the command
against a real `MainComponent`: the new LFO's settings and wave, its row and amount lane, one undo and redo, a second
row beside an existing LFO, the melt and the row's fade),
`AutomationLanesAmountIntegrationTests.cpp` (`[` `]` from every focus owner, box live or not, flyout, new lane, band),
`AutomationLanesShapeTests.cpp` (a sine box at 1/4 snap over a bar is four
cycles in one undo step, snap off is a cycle per beat, the chip, Option-drag and `[` `]` setting the count with no
dead step and a rebase at the cap, the count matching the shape windows' pen for the same span, the grid saying it
sets the cycles, the keys leaving a focused text field alone, Esc, the strip shown only with Draw, Shift+3,
Draw again stepping shapes, the lane range and a click elsewhere clearing it, a shape button and a shape key
stamping over it, Line ramping on it, Delete, the point cap refusal, stamped points edited with Select,
double-click and the eraser).

## The marker beside an automated control

A knob or fader that has a lane shows a small marker at its top-left corner (a short line with a point at each end),
on the module card and on the mixer, so automated parameters stand out without opening the timeline. It follows the lane
through add, remove and undo, fades in and out, and its tooltip and accessible description say "Automated". Details in
[`layout/module-card.md#automated-marker`](../layout/module-card.md#automated-marker).
