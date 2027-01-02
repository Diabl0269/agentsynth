# Lane Modulators

The modulator rows under an automation lane and each one's amount lane ([Automation Lanes](automation.md)).

## Modulators

### What a modulation is called

One place builds these names (`AudioEngine/ModulationName.h`, with `UI/Graph/ModulationNameParts.h` for the parts
read from a module): a dot joins a module and its part, an arrow means "moves". The output is written for a sequencer
and any module with more than one output; an LFO or envelope is its own output.

| Surface | Reads |
|---|---|
| Modulator row | "Sequencer" above "Mod → Filter · Cutoff" and the amount |
| Lane header of an amount lane with no parameter lane | the same two lines |
| Popover | title "Filter · Cutoff modulation", rows "Sequencer · Mod" |
| Label under a knob | "Sequencer · Mod 0%" |
| Mod Matrix | "Sequencer · Mod" → "Filter · Cutoff" |
| Curve box | "Curve: Sequencer · Mod → Filter · Cutoff" |
| Tooltip | "Sequencer · Mod moves Filter · Cutoff. Amount 0%" |
| Screen reader | "Sequencer Mod to Filter Cutoff, amount 0%" |

A name too wide drops the target's module first, then shortens the source module and keeps its number ("Sequ… 1");
the output is never cut and the tooltip keeps the whole sentence (`UI/Layout/ModNameFit.h`). A name that changes
under a row fades out (60 ms) before the new one fades in (100 ms), so does the amount when it changes its place
between the two lines, and both land at once under Reduce Motion (`UI/Layout/NameFade.h`). A rename or a second module of a kind reaches every row and header with the graph change.

A lane can carry **modulators**: rows directly under the lane, one per modulation routing into that
parameter's CV jack. An LFO's output then adds on top of the lane's automated base value, exactly as a
CV cable on the canvas does ([modulation](../modules/modulation.md)).

**Rows are derived from the graph, never stored in the timeline doc.** For each open lane the panel asks
`TrackHeaderHost::getModulators(nodeUuid, paramId)`; `MainComponentModulators.cpp` finds the parameter's CV
channel (`GraphEditor::modulationChannelFor`: the module's `getModulationTargets()` entry whose `paramId`
matches, or whose name matches the parameter's display name when the target has no `paramId`) and returns
every `AudioEngine::getModulationRoutings()` ModCV routing into that node and channel -- whether it was added
from the lane or patched by hand on the canvas. Every node a row names is named by uuid (`ModulatorInfo`,
`Source/UI/Timeline/AutomationLanes/Modulators/ModulatorInfo.h`), since node ids do not survive an undo
restore. The rows refresh after every graph change: `MainComponent::reconcileTimelineAfterGraphChange` (undo,
redo, load), `GraphEditor::onGraphStructureChanged` (anything that rebuilds cards), and the undo manager's
change broadcast (a cable drag, which rebuilds no card). `TimelineAutomationLanes` pools a lane's rows by
the routings' keys, so a refresh that finds the same routings keeps the same row objects (focus and an
in-flight drag survive) and only a changed set rebuilds that lane's rows.

**Add modulator...** (the lane's "..." menu) opens a picker, the Mod Matrix's `ModMatrixPicker` again (as
"+ Add automation..." does): a search field, then a "New" group (**New LFO**, **New envelope**), then
"LFOs" and "Envelopes" with every one in the project (`AddModulatorPicker`,
`Source/UI/Timeline/AutomationLanes/AddModulator/`; the rows come from `TrackHeaderHost::getChangeSourceChoices`,
the same list and the same row builder as [Change source...](#modulators) below, so the two pickers offer the
same source types; `AutomationLanesAddModulatorTests` guards it). A row's first line is its card
title, plus "inside macro Pads" when it sits in a macro; its second line is what it already moves ("moves
Pad oscillator detune", several joined with commas, or "not connected yet"). The search matches word by word
over the name, the macro and the targets; "env" and "adsr" find New envelope. A source that already moves **this** parameter stays in the list,
greyed, with "already moves Cutoff" as its reason: it is not highlighted by Up/Down and a click or Return on
it does nothing. Up/Down/Return/Escape work as in the other pickers. The item stays disabled, as "Add
modulator... (no CV input)", on a parameter with no CV jack: a menu item has no tooltip, and the reason has to
reach a screen reader.

- **New LFO** / **New envelope** ask `TrackHeaderHost::addNewModulator(node, param, typeName, channel)` ("LFO" or
  "ADSR", from `newModuleSources()`), which reaches `GraphEditor::addNewModulatorTo` and
  `addModulationSourceModule` (`GraphEditorModulators.cpp`; the same recipe as Change source's New rows): a real card
  (an LFO: Sine, synced at 1/4, bipolar, full level) placed beside the
  target card (left of it, else right; anti-overlapped by `resolvePlacement` at its estimated and then its
  real size), cabled from its output into the parameter's CV jack through `connectPorts` (so `addModRouting`
  inserts the hidden attenuverter), the attenuverter given a uuid and a depth of 0.5. When the target is a
  macro member the new module joins that macro (`addSelectionToMacro`, after the cable exists, so the cable is
  interior and no port is minted); otherwise `makeRoomFor` runs on the new card. All of it is ONE
  `recordGraphAndMacroChange` step.
- **An existing LFO or envelope** asks `TrackHeaderHost::connectModulator(uuid, channel, node, param)`, which reaches
  `GraphEditor::connectExistingModulator` (an envelope is read from the output channel its row names): no new card; the same cable and depth, made inside
  `MacroGroupController::applyProgrammaticConnectionChange` (as the Mod Matrix and the mixer sends do), so an
  LFO and a knob in different macros are joined through macro ports. The cable, its depth and any ports are
  ONE undo step. The new modulator row appears through `getModulators`, which already looks through ports.

Test hook: `synth::ui::test_hooks::addModulatorPickerHookForTest` (receives the picker instead of a call-out).

**The row** (`ModulatorRow`, `Source/UI/Timeline/AutomationLanes/Modulators/`) is 40 px times the row zoom (56 px
for an LFO), inset like a lane header. Its first line names the source module and its last says what that moves
("Mod → Filter · Cutoff", the amount at the right; [names](#what-a-modulation-is-called)); an LFO has its rate line
between them. Every line is placed from the row's top edge and never from its height.

The **top line** (20 px, `kTopLineHeight`):

- a 4 px left stripe in the owning track's colour at 45% alpha (`laneColourFor`, pushed to a readable contrast on the
  row's surface with `readableOn`), a 14 px **marker icon** (a violet wave, `Glyph::LaneMod`; tooltip "Mod lane: an LFO
  moves this parameter", "...an envelope..." for an envelope source, "...a modulator..." for any other; an info tooltip
  like the lane header's, display only, hidden from screen readers), the source card's title as a
  **name button**, the [control chips](lane-controls.md) (18 px) with their "+", the amount readout and, for an LFO, the
  **wave button**. The row has no "..." button: its menu, **Show on canvas** (select the card and centre the canvas on
  it), **Change source...** and **Remove modulator**, opens on a right-click anywhere on the row (the wave button included), Shift+F10 and
  Return on the focused row. The row is inset like a lane header
  (`ModulatorRow::kIndent` = 16, the stripe, then the same 4 px padding), so its marker and name line up with the lane's
  above it, on the normal surface. The name button is named
  "Change source of LFO 1 on Filter · Cutoff", tooltip "Pick a different source", and a click on it or Return opens the Change
  source picker (below); it is disabled, with the tooltip "This source cannot be swapped here", when the host cannot
  re-point the routing. A click on the row anywhere else that is not a control focuses the row on release (a drag from
  anywhere, the name included, still reorders or moves it and focuses nothing). The row is named "LFO 1 to Filter Cutoff", its description is the amount, and its tooltip says
  "LFO 1 moves Filter · Cutoff. Amount +50%" before the menu and drag hint; Rename (F2 or Option+R) renames the
  source module;
- the **wave button** (`ModulatorShapeBox`, 38 px, a chip with the side-menu corner notch) shows the shape's picture, left of centre so it never runs under the notch,
  (`ModulatorShapeIcon`, which cross-fades over 160 ms on a change) and **is** the Shape menu: it opens under the button
  and names every shape beside its picture (Sine, Triangle, Sawtooth, Square, S&H, Custom), then **Draw your own...**, which opens the
  ["Draw or type" box](../layout/shape-formula.md#the-box) on the shape that plays; Use makes it the Custom shape, one undo step. The name shows only there and
  in the tooltip ("Cutoff LFO shape: Sine"). While the shape is S&H the menu also has a **Smooth** bar under a rule,
  bound to the LFO's Glide parameter (the card's Smooth): a drag or a key press is one undo step; Down from the
  last shape reaches it, Left/Right change it and Up goes back. Other sources leave its place empty, so a lane's amounts line up;
- the **amount**, a signed readout in the track's colour ("+72%", "-30%" with a real minus sign,
  "0%"): the [amount lane](#amount-lane)'s value at the playhead when the routing has one, else the
  attenuverter's own `amount`. The amount is edited on the band, not in the row.

The **rate line** (`ModulatorRateLine`, 19 px): the **Sync** button (`Glyph::Sync`, a note between two beat lines;
tooltip "Sync: the speed follows the song tempo"), then one 186 px slot holding the note menu (110 px) while synced and
the Hz bar with its value while not. Flipping Sync cross-fades the two in the slot (160 ms) and moves nothing else.

**The height is all that hides a control.** There is no fold. A shorter row fades its lower lines and moves nothing
(`ModulatorRateLine::opacityAt`: 40 px = 1, 33 = 0.55, 27 = 0.15, 22 = 0); under half opacity its controls take no click,
no Tab and no screen reader, and focus on one goes to the row. The sentence line fades the same way (16 px later on
an LFO), and once it is under half strength the amount moves up beside the source name. Tab walks from the row through its controls and then on
to the next area, Shift+Tab back (`RowTabWalk.h`, as on a [lane header](automation.md#keyboard-order)). The top line stays whole down to 22 px
(`ModulatorRow::kMinHeight`), the smallest at every zoom. Left on the focused row (never from one of its controls) goes
there, Right goes back to the last taller height this session has seen, or to the default with none (never under 40 px);
each is one undo step and eases like [any height change](lane-motion.md). See [resizing](lane-controls.md#resizing-a-lane).

**Order.** A lane's rows are in graph order until moved. Alt+Up / Alt+Down (`timelineMoveLaneUp` /
`timelineMoveLaneDown`, rebindable) on a focused modulator row, one of its controls (a combo or bar would take the arrow
itself, so the row's key listener is offered it first) or its band (where a bare Up/Down nudges the amount) move that
modulator one slot up or down among the modulators of the lane. Past the first row's Up or the last row's Down the
row moves on to the nearest lane on screen that can take it, across tracks (hidden and collapsed tracks and amount
lanes are skipped, and so is a lane whose jack already has this source), landing at that lane's near end: its top going
down, its bottom going up. That is the drop's move (`moveModulatorToLane`, one undo step) and keyboard focus follows the
row there. At the first lane on screen going up, or the last going down, nothing happens; the key is still consumed. One undo step (`setModulatorOrderUndoable`). The order is
`AutomationLane::modulatorOrder`, a list of routing keys (`modulatorOrderKey`: the routing's Attenuverter uuid, else
`ModulatorInfo::key()`) saved with the lane as an additive `modulatorOrder` array (absent = empty = graph order), copied by
Duplicate and kept by Change parameter. The panel sorts the lane's routings by it (`sortedByModulatorOrder`): listed keys
first in their stored order, every other routing after them in graph order; a stale key is ignored, never pruned. The
move computes the new order from the lane's rows as shown now and writes it through
`TimelineAutomationLanes::moveModulatorInOrder(lane, key, newIndex)`, the one function a later drag will also use. A
reorder keeps the same row and band objects (they are moved to their new slots, not rebuilt), so keyboard focus stays on
the moved row. The moved row, the row it swaps with and their bands slide from their old y to the new slot (160 ms `easeOutCubic`,
`TimelineAutomationLanes::glideModulatorRows(lane, oldYs)`, which a drag of modulator rows can reuse); under Reduce
Motion, Animations Off or with the timeline not showing they land at once.

**Drag.** Grab a modulator row's title or an empty part of it (a press on a control never starts a drag; a click without
4 px of movement is a plain click) and drag it. It is the lane reorder's gesture on the shared `ReorderDragSession`
(`TimelineAutomationLanesModulatorDrag.cpp`; 4 px threshold, lifted row drawn raised under the grabbing-hand cursor,
160 ms make-room, 140 ms settle, Esc gives everything back, the animation lands at once when the panel is not showing);
the row's band follows it. A line at the top of the slot marks where the drop lands, fading in and gliding between
slots (`DropIndicator`).
- *Within its lane* the other rows slide aside and the drop writes the new order through `moveModulatorInOrder`, the one
  function the keyboard move uses: one undo step, the same row and band objects.
- *Onto another lane* (any lane block of any open track; the slot is the gap between that lane's rows the pointer is at,
  or right under the lane row when it has none) the modulation moves to that lane's parameter. The pointer's lane is the
  drop target and `TrackHeaderHost::canMoveModulatorToLane(info, lane)` decides if it is valid: the parameter has a CV
  jack and the jack does not already have this source. Over a lane that fails that, or over no lane, the drop is "not
  here": no line is drawn, the lifted row dims, and releasing changes nothing (the row glides back).
  `TrackHeaderHost::moveModulatorToLane(info, lane, index)` (default false) is ONE
  `recordGraphTimelineAndMacroChange`: `MainComponent::moveModulatorRouting` cables the source into the new jack at the
  old depth, re-keys the amount lane to the new Attenuverter (same lane id, track and points) and cuts the old routing;
  then the destination lane's `modulatorOrder` gets the new routing's key at `index` and the old key leaves the order of
  every lane on the old jack. One Cmd+Z puts the routing, the amount lane and both orders back.
- *Making room in another lane* (`TimelineAutomationLanesDragGap.cpp`): while the row hangs over a lane that can take
  it, of its own track or another, that lane opens a gap of the row's height (row plus band, plus an open Edit controls
  tray) at the drop's slot, and the gap the row left in its own lane closes, so the lane blocks, curve bodies, bands and
  tracks below slide with it. Moving to another slot or lane closes the old gap as the new one opens. The gaps are
  height tweens on the lane-block driver (160 ms `easeOutCubic`, each retargeted from where it stands); the source
  lane's other rows stay still meanwhile. Over a lane that refuses the row, or over no lane, every gap closes. Esc (or
  a refused drop) closes them and the row glides back into its own slot. On the drop the row arrives in the gap it
  opened, so nothing jumps; the moved routing has a new key, but its row is not faded in: it glides from where it was
  released, drawn whole until it lands. Under Reduce Motion, with Animations off or off screen the gaps open and
  close at once. A whole-lane drag (lane header) never leaves its track, so it only moves its own track's lanes.
- Change parameter and Duplicate carry the lane's rows as shown (`shownModulatorOrder`) into its `modulatorOrder`, each
  carried routing's old key replaced by its new routing's key at the same position (`remapModulatorOrder`).
- The keyboard path is Alt+Up/Down: within the lane, then past its end into the next lane that can take the row
  (see Order above); the row's tooltip says "Drag to reorder or move to
  another lane". A keyboard move into another lane travels the same way: the row glides from where it stood into
  its new slot while its old gap closes and the new lane's grows. Not done: no auto-scroll while dragging.

Any other source (an envelope, an envelope follower, a macro control...) gets a read-only row: the marker, its card
title and the amount readout; its band edits the amount exactly like an LFO's. Its menu is the same
(Show on canvas, Change source..., Remove modulator), and Change source... is offered for an envelope routed through
an Attenuverter just as for an LFO. A direct cable with no
attenuverter has no amount: no readout, and its band is a decoration.

Every edit goes through `TrackHeaderHost::setNodeParameter(uuid, paramId, value, ParameterEditPhase)`, which
`MainComponent` implements with the canvas knobs' own undo idiom: `beginGesture` at `Begin`,
`setValueNotifyingHost` per `Change` (the card follows live), `endGesture` at `End`; a combo
pick, a toggle click or a key press is `Once` (capture, set, push). It does not call begin/endChangeGesture: the
card's `ModuleComponent` opens an undo gesture of its own on one. The rows read their values back (`getNodeParameter`) on the panel's existing transport
poll, only for rows on screen, writing a control only when its value moved and never the one mid-drag.

**Macro ports in the chain.** A row names the real modulator and the real parameter, not the macro ports
between them: `MainComponent::getModulators` follows each end of the routing through ports
(`realEndpointBehindPorts`, `Source/UI/Graph/ModMatrixEndpoints.h`), whether the attenuverter sits before or
after the port and however many macros deep. A routing whose attenuverter sits before a port also leaves a plain
cable from the far port to the parameter: that cable's source is walked back through ports too
(`realSourceBehindPorts`), and when it ends on an attenuverter the cable is skipped, since the chain's own row already
stands for it (a row moved to another track's lane used to show a second, read-only "Macro In" row). Loading a project
never wraps a cable out of a macro port or an attenuverter in a second attenuverter (`isModulationPassThrough` in the
connection restore), which used to name the row "Mod Slot 1" after a reopen. When the modulator lives outside the lane's
macro (another track's macro or the main canvas; a nested macro counts as inside), `ModulatorInfo::sourcePlace` names
where, the row's title ends with ", from <place>" and a small detach sign after the name says so in its tooltip
("LFO 2 lives in Audio 1, outside this macro"). The sign is not a stop of its own: the row's title carries it for a
screen reader. **Remove modulator** follows the cable the same way and removes
every port the removal leaves with nothing on one side, even when the "delete ports on last cable" preference
is off (the person asked for the removal), all in the one undo step.

**Change source...** (`TrackHeaderHost::canChangeModulatorSource` / `changeModulatorSource`, implemented by
`MainComponent`) points the routing at a different LFO or envelope and keeps the drawn [amount lane](#amount-lane). The host says
yes only for an LFO or an envelope (decided by the mod-source catalogue's group) routed through an Attenuverter (the
amount lane is keyed by that Attenuverter; a hand-patched direct cable has neither). The item opens a picker
(`TrackHeaderHost::getChangeSourceChoices`: every LFO and envelope output, macro ports skipped) under the group headers
"LFOs" and "Envelopes", the current source (same card and same output) ticked and disabled rather than hidden, a source
that already moves the parameter listed greyed out, and last a "New" group with **New LFO** and **New envelope** (a
green plus before the text, a "New" tag at the right; `ModMatrixPicker::Item::ticked` / `isNew`). The search placeholder is
"Search or create a source"; the New rows stay in the list, last, whatever is typed (Return picks the best existing
match, Down reaches New). The item is always enabled. "Add modulator..." lists the same sources. A New pick calls
`TrackHeaderHost::changeModulatorSourceToNew(info, typeName, channel)` (type and channel from `newModuleSources()`:
"LFO" and "ADSR"): `MainComponent::repointModulator` is the recipe below with the source made by
`GraphEditor::addModulationSourceModule(..., recordUndo=false)` beside the target card, so create + cable + amount-lane
re-key + cut of the old routing are still ONE undo step. The new routing takes the old one's slot in the order of every
lane on the jack and the row re-binds in place ([row identity](modulator-row-identity.md)). On a pick
(the chosen output's channel comes from the catalogue, `LfoChoice::sourceChannel`), ONE
`recordGraphTimelineAndMacroChange` step cables the new source in at the old routing's
depth (`GraphEditor::connectModulationSource` with `recordUndo=false`, macro ports crossed as for "Add modulator..."),
re-keys the amount lane to the new routing's Attenuverter with `TimelineDoc::rebindLane` (same lane id, track and
points), and cuts the old routing (`removeModulator(..., removeLonelySource=false, recordUndo=false)`). There is no
confirm dialog because nothing is deleted: the old source stays on the canvas, even when this was its last cable.
Cmd+Z restores the old source, the lane's old key and the old order together, and the same row swaps back.

### Move to another control

On an amount lane, the choose button of a "Missing module" row and the header's name button and **Change parameter**
open a picker of CV jacks the routing's source can be cabled to (`TrackHeaderHost::getModulationLaneChoices`:
every module but the source and Attenuverters, minus jacks this source already drives), never the ordinary parameter
picker. A pick calls `MainComponent::moveModulationLane`, ONE `recordGraphTimelineAndMacroChange` step: the source is
cabled into the new jack at the old depth, the drawn curve and bypass are carried over, the amount lane is re-keyed
(same id, track, points and range) and the old routing removed. **Duplicate** does the same but keeps the old routing
and writes a copy of the lane.

**Remove modulator** (`GraphEditor::removeModulator`) removes the routing (the attenuverter chain as a
whole, or a direct cable's edges), sweeps the macro ports the cable leaves empty, and removes the LFO too when
no other cable leaves it, through `requestDeleteModule(..., recordUndo=false)` so every pre-removal unbind
runs -- all one undo step. The routing's [amount lane](#amount-lane) goes in the same step
(`MainComponent::removeModulator` wraps the graph edit and the lane removal in one
`recordGraphTimelineAndMacroChange`). The amount lane belongs to the routing, not to the LFO, so it goes even
when the LFO stays to drive another jack. A row
that triggers a removal is destroyed by the refresh before the host call returns, so it copies what it
needs and makes the call its last statement.

**Asking first.** A removal that would also delete the LFO (this routing is the last thing it moves) first asks
"Remove LFO 1?" with **Remove LFO**, **Keep module**, **Cancel** and a **Remember my choice** box, from every way of
removing a modulation (`MainComponent::removeModulator`; the question is `confirmRemoveLfo`). An LFO with another
destination never asks. Details, the stored preference and its reset: [remove-last-modulator](remove-last-modulator.md).
Test hook: `synth::ui::test_hooks::removeLfoConfirmHookForTest`.

**Layout**: a lane's block is its row plus its modulator rows (`TimelineAutomationLanes::laneBlockHeight`,
the one helper every geometry function walks), so modulator rows count into the track's extra height and
move with the track. A track's modulators show whenever its lanes are open. Over the lanes region each row
is a `ModulatorBand`: the routing's [amount lane](#amount-lane) for a routing through an attenuverter; for a
direct cable a faint 28% band in the mod-wire colour that takes no clicks, so the clip lanes underneath decide
(and refuse) as they do for a lane row's backdrop).

### Amount lane

How much a modulator moves its parameter can change over the song. The band beside a modulator row is the
routing's **amount lane**: -100%..+100% around a dashed centre line, with "+100%", "0" and "-100%" at the left
edge. Above the line the modulator pushes the parameter its own way; below it, it is inverted; on the line it
does nothing. Sections of the song where the modulator should be silent are simply stretches at 0.

**Storage** (`ModulatorAmountLane.h/.cpp`): an ordinary automation lane on the routing's hidden attenuverter
(`nodeUuid` = `ModulatorInfo::attenuverterUuid`, `paramId` `amount`, range -1..1, default 0, Read mode), on
the track of the lane it modulates. The existing `AutomationApplier` plays it like any lane, so there is no
engine concept. It is found by `amountLaneFor(doc, attenuverterUuid)` wherever it sits (the doc-wide
one-lane-per-parameter rule) and written only by `writeAmountLane`, which creates it, replaces every point, or
removes it when there are no points, as one mutation sequence the caller wraps in one undo step.

**The lane is created lazily, and an empty amount lane never exists.** While the transport plays, the applier
writes an empty lane's range default (0) every block, which would silence the modulator. So with no amount
lane the band shows a flat line at the attenuverter's current amount (the knob value, `getNodeParameter`),
and the knob plays. The first Draw stroke (or Shift-line) or a double-click creates the lane together with its
points in ONE `recordTimelineChange` step; only the stroke's points are written (the kernel holds the edge
values outside it). Erasing the last point removes the lane in the same step, and the knob plays again.

**Gestures**: the band holds an ordinary `AutomationLaneEditor` that edits a private one-lane proxy doc
(`ModulatorBandEdits.cpp`). The proxy mirrors the real lane, or with none is an empty lane whose default is the
knob value, so the editor paints the flat line. Every gesture the editor commits to the proxy is written into
the real doc as one undo step; the proxy re-syncs from the real doc on every doc change and on the panel's
transport poll (asynchronously after its own commit: a doc is never edited from inside its own notification).
With a lane, every curve tool works as on any lane row. With no lane:

- **Select** (and every tool but Draw and Erase): a vertical drag on the band sets the knob, relative like a
  knob (the band's height is the whole 200% span), as ONE graph undo step (`setNodeParameter` Begin/Change/End,
  the step opening on the first move). From that first move the cursor is the grabbing hand and a value bubble
  (the amount, "+50%") floats at the pointer, as when dragging an empty lane's flat line; both go on release, and **Esc** puts
  the value back and ends the drag; **Up/Down** nudge it by 1%, with **Shift** by 0.1% (fine steps), each its own step;
  a **double-click** creates the lane with one point at the snapped beat (held on the second press, it drags first).
- **Draw**: the editor takes the press, and the stroke creates the lane.

**Hidden as a lane**: an amount lane whose attenuverter is in a routing into a lane in the doc is not drawn as
a lane row; it is that modulator row's band (`TimelineAutomationLanes::deriveRoutings` computes the set once per
sync and refresh, `isAmountLane`). It is matched by the attenuverter's uuid from the routing, never by the
`amount` parameter name alone (other modules have an `amount` too). It does not count in the track's
fold-arrow or badge lane count (`TimelineTrackHeaderComponent::setHiddenLaneCount`), the lane choices the
mixer's "Automate" entries use, or the track's row height. An amount lane something modulates itself stays a
lane row.

**When the routing goes on the canvas** (the cable, or the LFO with it, deleted there): the attenuverter node
is gone, so the amount lane is orphaned like any lane whose node is gone -- kept, never deleted -- and with no
routing to draw it as a band it shows as an ordinary lane row. Undoing the canvas delete hides it again.
Only the timeline's **Remove modulator** removes it, in the same step (above).

**Painting**: the curve and points in the owning track's colour (`setCurveColour`, drawn with `readableOn`
against the lane background); the bipolar guide (`AutomationLaneBipolarGuide.h`) is drawn by the lane editor
for every lane whose range straddles 0 -- the dashed centre line always, the percentage labels only for a
-1..1 range, fading out as the lane goes from 40 px to 33 px (`bipolarLabelStrength`).

**Keyboard and screen reader**: the band is the one Tab stop (the editor inside it takes no focus and is not
in the accessibility tree; its press hands focus to the band), with the focus ring, named "<source> to
<target> amount" ("LFO 1 to Filter Cutoff amount"), a slider whose value reads "+50%" (settable while there is no
lane, read-only with one) and a tooltip ("Drag to set how much LFO 1 moves Filter · Cutoff; draw to change it over
time. Up/Down nudges it (Shift: fine steps)"). Escape cancels a stroke in flight.

**With the rest of the timeline**: a moved lane takes the amount lanes of its routings with it
(`amountLanesTravellingWith`; a routing drives exactly one parameter, so an amount lane is never shared).
Deleting the target lane leaves the modulators and their amount lanes in the graph and the doc; with no lane to
draw it under, the amount lane shows as an ordinary lane row.

### Migration from sections

Projects saved before amount lanes stored LFO **sections** (blocks of the song where the LFO was on) as a lane
on the LFO's own `level` parameter, Hold 1 inside a block and 0 outside. Opening such a project converts it
once, in the load path (`MainComponent::migrateSectionsToAmountLanes`, right after `LaneHomeModel::moveUnassignedLanesHome` in
`loadBundleFromFile` and `loadAutosaveFromFile`, with the graph already built; never on a reconcile, never an
undo step, and the document opens clean). For each `level` lane the sections UI hid (the LFO modulates another
lane on the same track and nothing modulates the level lane): every attenuverter routing out of that LFO gets
an amount lane on the same track with Hold points on the same block edges, the routing's current amount
inside a block and 0 outside (`amountPointsFromSections`, from `sectionsFromPoints` in
`ModulatorSections.h`); then the level lane is removed and the LFO's level set to 1. **An LFO with any direct
cable keeps its level lane**, now shown as an ordinary lane row: a direct cable has no amount to carry the
blocks. A routing whose parameter has no lane gets its amount lane too (so the sound is unchanged); it shows
as an ordinary lane row until that parameter gets a lane of its own.

Every control is a Tab stop that a click does not take focus to, shows the accent focus ring, and is named
for what it controls ("Cutoff LFO shape", "Cutoff LFO rate", ), with the
same text as its tooltip. Test hooks: `refreshModulators`, `modulatorRowForTest`, `modulatorBandForTest`,
`modulatorRowBoundsForTest`.
