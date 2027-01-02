# Macro Cards on the Canvas

`Source/MacroSet.h`, `Source/UI/Macros/MacroCardComponent/` (`MacroCardComponent.{h,cpp}`, `MacroCardComponentPorts.cpp`, `MacroCardFace.cpp`, `MacroFaceMeasure.h`). How a macro looks and behaves on the
patch canvas. The Macro I/O port model — node types, port ordering, poly/stereo shape, cable
rendering across the boundary — is [`docs/macros/ports.md#cable-rendering-across-the-boundary`](../macros/ports.md#cable-rendering-across-the-boundary); the container concept is
[`docs/macros/macros.md`](../macros/macros.md).

## A macro is a persisted selection plus presentation

`synth::Macro` is an id, a name, a colour, a `collapsed` flag, a card `bounds` rectangle and a list
of member node uuids. Grouping modules into one adds no port, no edge and no processing — it is a
persisted selection layered on top of the multi-select system in [selection](selection.md).

**Membership is by node uuid**, the same persistent identity `ModuleBase::setNodeUuid` mirrors into
the processor, never by `NodeID` — a `NodeID` is valid only for one loaded graph and is meaningless
once serialised.

**Macros nest.** `MacroGroupController::groupSelectionIntoMacro()` groups whole macros and loose
modules that share one container into a new macro inside that container, and refuses via
`onStatusMessage` otherwise (fewer than two units, or units in different macros) rather than doing
something ad hoc; see [grouping rules](../macros/menu-and-membership.md#grouping-rules).

The right-click "Create Macro from N Modules" item — on `ModuleComponent`'s menu and
`GraphEditor::showCanvasContextMenu` — calls `GraphEditor::requestGroupSelectionIntoMacro()`, which
always means exactly that verb: it wraps `groupSelectionIntoMacro()` with the auto-port-preference
gate (see [`docs/macros/auto-ports.md#the-auto-port-preference`](../macros/auto-ports.md#the-auto-port-preference)) before delegating.
`ungroupSelection()` (Cmd+Shift+G) dissolves every macro touched by the current selection, leaving
the member modules exactly where they are and expanding them back to individual cards; it is a no-op
(also surfaced via `onStatusMessage`) when the selection touches no macro. Deleting a macro is the
opposite of ungrouping it: `deleteMacroAndMembers()` removes the macro **and** every one of its
member nodes as one step — the right-click "Delete" on a collapsed card, or Delete/Backspace with a
macro's members as the whole selection. Both go through `requestDeleteMacro`, so a macro a track plays first asks
whether the track goes too ([tracks](../timeline/tracks.md#row-context-menu), "Delete the macro of a track").

**Cmd+G does not call `groupSelectionIntoMacro()` directly.** It goes through
`MacroGroupController::groupOrToggleSelectionMacros()`, the single dispatch point shared by the command
handler: a selection of only whole macros toggles them collapsed/expanded
(`toggleSelectionMacrosCollapsed()`, the same behaviour as the standalone Cmd+Alt+G binding); two or
more units under one container are grouped (via `requestGroupSelectionIntoMacro()`, same as the
context-menu items); anything else keeps the toggle, leaving modules outside a macro alone with a
status message. The full matrix is in [menu and membership](../macros/menu-and-membership.md#cmdg).

## Collapse and expand

**Collapsing hides members, it does not destroy them.** `setMacroCollapsed` sets each member
`ModuleComponent` invisible and shows one `MacroCardComponent` in its place; the components stay
alive so their positions keep tracking a card drag, and expanding reverses the visibility flip.
`Macro::bounds` is authoritative only while collapsed — nothing reads it once expanded, since a card
is deliberately small and independent of how far-flung its members are.

**Collapsed-macro selection, drag and delete are deliberately not a parallel mechanism.** Selecting
a macro (`selectMacro`) populates the ordinary `SelectionModel` with its members, so
`beginSelectionDrag` / `dragSelectionBy` / `finalizeSelectionDrag` and `deleteSelection` all work
unchanged on a collapsed macro exactly as they do on any other multi-selection. Dragging the card
itself, through `MacroCardComponent`'s own `ComponentDragger`, reuses that same group-drag path —
the `beginMacroCardDrag` / `dragMacroCardBy` / `finalizeMacroCardDrag` / `cancelMacroCardDrag`
quartet is a thin wrapper resolving the members' rigid-body snap (see
[selection](selection.md#group-drag-resolves-as-one-rigid-body)) and the card's own position as one
undo step, rather than a second drag implementation living beside it.

**A dropped card lands in the nearest free slot, like any other drop.** `finalizeMacroCardDrag` runs the card's own
rect through `findFreeSlot` against `MacroGroupController::placementBlockers` (see
[layout](layout.md#anti-overlap-search)), which leaves out the macro itself, its hidden members and its ancestors, so a
card dropped onto a module or another card ends up beside it with the usual 12 px gap. The hidden members then take
exactly the card's resolved delta from where the drag started. They are not resolved as a group of their own the way a
plain multi-select drag is (`finalizeSelectionDrag`): they sit under the card, so a collision test on their bounds
would push them away from a card that landed in free space. Card and members move in the one undo step; its
"before" graph state is captured when the drag starts (`beginMacroCardDrag`), because every drag tick already writes
the members' live positions into the graph.

**Collapse/expand is a toggle, not a collapse-only command.** Cmd+Alt+G
(`GraphEditor::toggleSelectionMacrosCollapsed`) gathers every macro owning at least one
currently-selected node: if any is expanded it collapses them ALL; otherwise, every touched macro
already being collapsed, it expands them all. A selection touching no macro is refused via
`onStatusMessage`, the same as `ungroupSelection`. One command covers both directions because the
label is a single static string, "Collapse / Expand Macro", that reads right whichever way the
toggle is about to go; the action id and keybinding are `"collapseMacro"` and Cmd+Alt+G. A member
module's own right-click menu offers the same toggle as a single item, labelled "Collapse Macro" or
"Expand Macro" to match the macro's current state.

## The expanded hull

**An expanded macro's hull is clickable, not just decorative.** `GraphEditor::macroHullBounds`
computes the same rectangle — the union of live member bounds, expanded by a fixed margin — that
`GraphContentComponent::paint` draws the dashed outline and name chip around. ONE definition, so
paint and hit-testing cannot drift. `macroHullAt(canvasPos)` returns the expanded macro whose hull
contains a point, the smallest one on overlap.

**The hull holds the port sidebars.** The rectangle is the member union plus a fixed margin, widened on
each side by a FIXED 96 px port strip (reserved even with no ports; `LayoutUtil::kMacroHullSideOutset` = margin + strip = 110 px per side) so members keep their
margin and do not move when a port is added; it grows down when the port rows (16 px each, from 30 px
below the hull's top) plus the '+'/'-' footer are taller than the members. The strip fill spans from the hull's top edge down (under the name chip and collapse button, which paint
after it, with the outer top corner rounded like the hull); only the port ROWS start below the chip row. Zoomed out (below 0.7, fully at 0.5) each port's interior jack slides onto its boundary jack and the painted strip narrows to a thin rail on the outline, driven by the port-name fade (`docs/macros/ports.md`); the hull and strip layout widths never change.
The strips are painted
under the port widgets and the outline by `paintMacroPortStrips`
(`GraphEditorMacroHullStrips.cpp`); the '+' and '-' at their foot are hit-tested in
`GraphEditor::mouseDown` before the collapse button (`macroHullPortButtonAt`). See
[`docs/macros/ports.md#how-a-port-is-drawn`](../macros/ports.md#how-a-port-is-drawn).

A left click landing in the hull's empty space — never on a member module's own card, which JUCE
routes to that `ModuleComponent` directly — selects the whole macro instead of clearing the
selection, hooked into the existing `pendingEmptyCanvasClick` deferral in `mouseUp` so panning is
unaffected. A right click there opens `buildMacroMenu`, the SAME menu builder the collapsed card's
right-click uses, after an explicit `selectMacro(id, false)` — `mouseUp` deliberately preserves
whatever was selected on a right-click, and the menu's Ungroup and Save-as-Snippet items act on the
*current selection*.

**The name chip is the expanded hull's drag handle.** `GraphEditor::macroChipBounds` computes the
chip rectangle the same way `macroHullBounds` computes the hull — the ONE definition
`GraphContentComponent::paint` draws from and `macroChipAt(canvasPos)` hit-tests against, both using
the same locally-constructed 11 pt bold font, so the drawn chip and the hit rect never diverge.

Pressing the chip (`mouseDown`, checked before the attenuverter, marquee and empty-canvas-click
logic) selects the macro and starts a group drag through the same `beginSelectionDrag` /
`dragSelectionBy` / `finalizeSelectionDrag` primitives a multi-select body drag uses, so the whole
macro moves as one rigid body and resolves through the same snap and de-overlap pass on release.
**The per-frame delta is computed in CANVAS space** (`content.getLocalPoint`), not `GraphEditor`
-local space, because the canvas carries a zoom transform — a raw screen-pixel delta would make the
macro drift at any zoom other than 1.0. A press that never moves cancels the drag
(`cancelSelectionDrag`) and pushes no undo entry, leaving the macro selected; an actual drag is one
undo step.

Hovering the chip shows `DraggingHandCursor`, tracked via a small `hoveringMacroChip` bool so
leaving the chip resets the cursor rather than sticking, and the chip paints three short grip lines
at its left edge so it reads as a handle rather than a plain label. Double-clicking the chip calls
`GraphEditor::promptRenameMacro` directly, mirroring the collapsed card's own double-click-to-rename.

The chip is a small, specific target sitting over empty canvas at the hull's top-left, which is
exactly why it can be a drag handle without stealing the pan gesture: a press anywhere else in the
hull's empty space, between or around member cards, still falls through to the ordinary pan and
empty-canvas-click path.

**Optional: drag anywhere in the hull to move the macro.** The Preferences toggle "Drag inside a
macro's outline to move the macro instead of panning" (`"moveMacroOnHullDrag"`, **off by default**;
`GraphEditor::setMoveMacroOnHullDragEnabled`) extends the chip's gesture to the whole hull. With it
on, an unmodified left press on empty space inside an expanded hull (`macroHullAt`) starts the SAME
group drag the chip starts (one shared lambda in `mouseDown`, so `beginSelectionDrag` /
`dragSelectionBy` / `finalizeSelectionDrag` and one undo step are the only implementation). The chip
and an attenuverter under the cursor still win, Cmd still starts a marquee, and a macro with fewer
than two members keeps panning (a group drag cannot arm on one member). A press that never moves
still just selects the macro (a click on the hull of an already-selected macro clears the selection instead, since the hull reads as empty canvas; a double-click keeps it selected). Off, the hull pans as described above.

## The macro menu

`GraphEditor::buildMacroMenu(macroId, renameAction)` is the single builder behind both the collapsed
card's right-click menu and the expanded hull's: Expand/Collapse, Edit Layout (folded only), Rename, Change Colour, Save as
Snippet, Ungroup, Delete Macro & Modules (on a track's macro this deletes the track with it, after a question: [tracks](../timeline/tracks.md#row-context-menu)). Rename is the one item that varies by caller — the
collapsed card passes its own inline-`TextEditor` opener (`MacroCardComponent::beginRename`), and
every other caller falls back to `GraphEditor::promptRenameMacro`'s `juce::AlertWindow` dialog (the
same `SafePointer` plus `ModalCallbackFunction` plus callback-owned-`unique_ptr` idiom as
`MainComponent::promptSaveSnippet`), since there is no card to host an inline editor at a hull
click. Empty or whitespace-only dialog input cancels without renaming.

**"Change Colour..." opens the same shared picker as everywhere else** (Alt+C opens it for the one selected macro: `GraphEditor::openColourForKeyboardFocus`). The item calls
`GraphEditor::promptRecolourMacro(macroId, screenArea)`, which launches
`synth::ui::ColourPickerPopup` — the same `juce::ColourSelector` plus favourites-shelf popup the
timeline ruler's marker menu and the track header swatch use — rather than a hardcoded swatch list;
see [colour-overrides](colour-overrides.md#colour-picker-popup). The anchor rect is re-derived inside
the item's click handler, not captured at menu-build time, since the macro could collapse or expand
or its card or chip could move in between: the collapsed card's screen bounds, or the expanded
hull's chip bounds converted to screen space via `content.localAreaToGlobal`.

Preview and commit follow `TimelineRulerComponent::buildMarkerColourPicker`'s exact split.
`onPreview` writes `synth::Macro::colour` directly, with no undo, so a drag repaints live without
flooding the undo stack; `onCommit` either restores the captured original colour with no undo entry
(a no-net-change close) or restores the original first and then re-applies the final colour through
`setMacroColour` as the one recorded step, so a single undo restores the ORIGINAL colour rather than
the last preview value. Favourites persist via `GraphEditor::setPropertiesFile`, wired from
`MainComponent` to the same `juce::PropertiesFile` the ruler's marker picker uses; a `nullptr`
default keeps favourites in-memory only, which is what a headless test gets.

## The collapsed card

**Double-clicking renames or expands, depending on where.** A double-click on the title row calls
`MacroCardComponent::beginRename()` directly — the same inline `TextEditor` affordance
`ModuleComponent` gives its own title — rather than expanding; a double-click anywhere else on the
card expands. `getTitleRowBounds()` is the ONE rectangle both `paint()` (what is drawn) and
`mouseDoubleClick()` (what is clickable) use, so the two cannot drift apart, and it ends left of the
bypass and mute dots and [the header's](#the-header) buttons.

Because `mouseDown` already arms a card body-drag (`dragStartPosition` / `bodyDragActive` /
`dragger.startDraggingComponent` / `GraphEditor::beginMacroCardDrag`) before a double-click's second
press resolves, opening the rename editor first cancels that armed drag
(`GraphEditor::cancelMacroCardDrag` plus clearing `bodyDragActive`) — otherwise the drag stays armed
on this now-live card and the next gesture anywhere moves the macro instead of whatever was actually
grabbed. The expanded hull's chip keeps using the modal `promptRenameMacro` dialog, since there is
no card there to host an inline editor.

**A press on a collapsed card gives the canvas the keyboard**, as a press on a module card does, so Alt+C, Delete and the
arrows act on the card and not on the search field or button used before it.

**A collapsed card is the picked colour.** The body is the macro's colour at full strength (`macro_card::bodyFill`),
the same colour the picker's swatch shows. Every ink on it is black or white, whichever has the higher contrast on
that colour (`macro_card::inkOn`, `MacroCardInk.h`): title, member count, port names, the '+'/'-' glyphs, the fold
arrow and the preview boxes. The port strips tint toward the opposite of the ink so names read on them too.

**A collapsed card previews its contents.** Between the two port strips, below the title and above the
member-count text, the card draws one small filled rounded rect per member: the live union of member
`ModuleComponent` bounds, scaled to fit the middle column, in the card's ink at 45% (`macro_preview::memberBoxColour`;
a category colour could vanish against a same-hue body). A macro nested directly in it is ONE box, at its
footprint (its border while open, its card while folded), in the ink at 80% and marked with a closed fold arrow in
the card body's colour (a right-pointing chevron, at most 6 px tall, 1.2 px stroke, left out of a box too small to
hold it; `macro_preview::paintMacroBox`). The boxes are laid out by one pure function,
`macro_preview::boxes` (`MacroPreviewLayout.h`, inside `MacroCardComponent::getPreviewArea()`), which the fold
animation also uses to fly each module onto its box ([Macro fold](animation.md#macro-fold)).

**The card carries a port strip on each side.** Ports lay out on 16 px rows from y = 30, one row per
port, so names never overlap; the card is 280 px wide and grows taller than its 90 px floor when a side
has more than three rows (`30 + rows * 16 + 22`); a two-jack Stereo port shows two rows ("name L" and
"name R"), a one-jack stereo port one. The height is derived from the port count every time
the cards sync (`GraphEditor::syncMacroCards`) and never persisted — `Macro::bounds` keeps whatever
height it was saved with. Each strip has a FIXED width, equal on both sides and reserved even with no ports
(`kMacroCardStripWidth` = 18 px jack inset + 62 px name column + 8 px padding = 88 px, so two strips leave
the title column 104 px; a longer name gets an ellipsis and a tooltip with the full name). The width never changes with
zoom or with the names. Zoom only fades the port names, the '-' glyph and each strip's inner divider
(`macroPortNameAlphaAtZoom`: `easeInOutCubic` over zoom 0.5 to 0.7, a pure function of zoom with no timer), while the strip
fill recedes from 0.55 to 0.25 opacity; at or below 50 percent zoom the strip shows only jack dots and the '+'.
The title, preview and count keep the column between the strips (`getContentArea()`).
Expanding a macro whose hull would extend past canvas x or y < 0 (the strips make the hull 96 px wider on each side, and
that area is clipped and unclickable) first translates its members and any carried collapsed cards rigidly into the
canvas (`MacroGroupController::nudgeHullIntoCanvas`), persisted as an ordinary node move inside the expand's undo step. The nudge and the card's pre-expand top-left are
remembered on the macro (transient, never saved); collapsing puts the card and its hidden members back by that nudge, so the
card lands exactly where it was before expanding, unless a member has been moved since or the spot is taken.
`MacroCardComponent` also implements `juce::TooltipClient`: a newline-separated, capped list of member
names, shown by `MainComponent`'s `juce::TooltipWindow` — except while a jack is hovered, when the tooltip is
that port's own (`portTooltip`): "<name>: input|output", then "Nothing connected inside" or "Inside: <modules>" read
from the graph (a folded macro hides its inner cables), never the member list.

## The header

`MacroCardHeader.cpp` draws and places it; `MacroCardHeader.h` and `MacroFaceGeometry.h` hold its numbers.

- **One set of chips.** The fold arrow is the rightmost chip on every folded card, the pencil (Edit Layout) stands beside
  it on a card with a face, and the open macro's collapse button on its border is the same chip in the same corner. All
  come from `synth::ui::cardHeaderChipBounds(width, slot, centreY)`, the function a module card's header uses, so the
  size, the 24 px pitch and the ground (`paintCardChip`) cannot drift between the cards. Each is a `CardIconToggle`: a
  focus ring, a title, and a tooltip that names its key as bound now ("Edit Layout (E)", "Show the modules inside (U)").
- **Snapshots is the leftmost chip**, on every folded card, as on a module card: beside the pencil, or beside the fold
  arrow on a card without a face. It opens the macro's [snapshots panel](../modules/snapshots.md#on-a-macros-card).
- **The dots never move anything.** Bypass and mute are 8 px dots left of the chips, in two fixed slots kept whether or
  not either is lit. The name ends before them, cut with an ellipsis, and the tooltip then gives it whole.
- **The arrow rides the fold.** Folding and opening draw the chip at the card's or border's current corner, turning
  between the two, so it never jumps ([Macro fold motion](macro-fold-motion.md)).
- **The strip.** On a faced card the name and buttons sit on a strip in the macro's colour and everything under it is a
  panel in the theme's card surface (opaque, also in a glass theme: `windowBackgroundFor`), jacks included. Nothing is left empty in the macro's colour: the first jack is
  14 px under the strip, 14 px in from the edge as on a module card (`synth::ui::kJackInset`). Only the title's size changes
  the strip's height (28, 32 or 42 px); a long name, a hover, a badge or Edit Layout never moves a jack.
- **Made your own.** A face can carry an icon before the name, a small or large name, and its own first knobs or a live
  wave between the port names ([custom module design](../macros/custom-module-design.md#the-header)).

## Direct port add/remove from the collapsed card

**FRO24 (founder decision, 2026-09-27): the two most common Configure I/O operations —
add a port, delete a port — are reachable straight from the collapsed card, without opening the
modal.** `MacroPortConfigDialog` (see [`docs/macros/configure-io.md`](../macros/configure-io.md)) stays
for everything a single click can't express: rename, reorder, shape and colour. The founder's
open-ended "make them even slicker" look-and-feel exploration for these jacks is a separate,
still-unscoped ticket — this covers only the concrete add/delete pair.

**The '+' and '-' affordances.** One small '+' per side sits at the foot of that side's strip
(`MacroCardComponent::getAddPortButtonBounds`: 12 px above the card's bottom edge, 4 px in from the
strip's outer edge), and a '-' beside it (`getRemovePortButtonBounds`, 16 px in) when the side has a port
and the names are at least half faded in (the '-' fades with them and is not clickable before). The foot is `kMacroPortStripFooter` (22 px) below the last row and the card's
height follows its port count, so the buttons can never overlap a jack by construction. **This
placement is a fix, not the original design** — the first cut sat at the top of the jack band, and the
topmost jack marched up onto it as the port count grew; the second sat in the footer corners, where a
crowded side's last jack reached it. Clicking '+' (`MacroCardComponent::buildAddPortMenu`, a forwarder
to `MacroGroupController::buildAddPortMenu`) opens a `juce::PopupMenu` offering the exact same four
choices `MacroPortConfigDialog`'s own "Add a port" panel does — Audio/CV Mono, Audio/CV Stereo,
Audio/CV Poly-N, or MIDI ([`docs/macros/configure-io.md#adding-a-port`](../macros/configure-io.md#adding-a-port))
— never a second list; the open macro's hull '+' builds the very same menu. Picking one calls the
SAME `MacroGroupController::addMacroPort()` Configure I/O's Add button calls, with an empty name
(falling back to `defaultMacroPortName()`) and, for Poly-N, the dialog's own default voice count (4).
The direction is fixed by which side's '+' was clicked. `addMacroPort()`'s own
`recordGraphAndMacroChange` transaction makes this one undo step. '-' removes the **bottom** port on
its side (`MacroGroupController::deleteBottomMacroPort`) through the same
`deleteMacroPortManually()` path the port panel's Delete port uses, so it is also one undo step.

**Delete a port from its panel.** Hovering a configured jack draws nothing extra, as on a module card's jack
(`MacroCardComponent::mouseMove`/`mouseExit` track `hoveredPortUuid_` via the SAME `macroCardPortForPoint()`
hit-test the drop-target path and the tooltip both read, so hovering, pointing and clicking can never disagree about
which jack the mouse is on). A plain click on the dot opens the
[port connections panel](cables.md#port-connections-panel), whose **Delete port** button calls
`MacroGroupController::deleteMacroPortManually()` — the FRO235 entry point that drops the cable by default and
splices it back only when the "splice the cable back" preference is on, the same as Configure I/O's own Delete Port
and the port's right-click Delete Port
([`docs/macros/configure-io.md#deleting-a-port-from-the-dialog`](../macros/configure-io.md#deleting-a-port-from-the-dialog)).
No confirm dialog — undo covers it. Because the delete is two clicks apart (dot, then button), a double-click on a
dot can no longer delete a port; it expands the macro.

**Neither affordance steals a card body-drag or a real cable drag.** The '+' and '-' hit-tests are checked in
`mouseDown()` before the shift/cmd multi-select branch and the drag-arm fallback — so a click that misses both falls straight through to the card's ordinary
selection/drag handling. A press on a port dot never arms the body drag: a drag past the click threshold pulls a cable
out of the jack like a module's jack, and a release without one opens the panel
([`docs/macros/ports.md#how-a-port-is-drawn`](../macros/ports.md#how-a-port-is-drawn)).

**No macro type is excluded.** Configure I/O's own "Configure I/O..." menu item carries no
guard — it is offered unconditionally for every resolved macro, channel macros included — so the
add/delete pair follows the same "always available" rule rather than inventing a restriction Configure
I/O itself doesn't have.

## Cables re-anchor around a collapsed macro

A collapsed macro hides its members but not their graph edges, so `rebuildVisibleCables()` (see
[cables](cables.md)) runs a post-process pass right before it returns: a cable wholly inside one
collapsed macro is dropped from the visible list entirely, both endpoints being off-screen, and a
cable crossing a collapsed macro's boundary keeps its outside endpoint but re-anchors its inside
endpoint — through the port's jack when it passes through one, otherwise to the card's left (entering)
or right (leaving) edge with a Y clamped into the card's port-row span (first row's top down to the
strip footer, `kMacroPortRowsTop` .. `kMacroPortStripFooter` above the card's real bottom edge) — rather
than pointing at a hidden jack.

**The rectangle projected against is `GraphEditor::macroCableAnchorBounds(macro)` — the LIVE
`MacroCardComponent`'s bounds while a card exists, not the persisted `macro.bounds`**, which
`finalizeMacroCardDrag` only writes back on drop; anchoring on the stale persisted value left a
boundary cable pointing at the card's pre-drag position for the whole drag gesture.
`GraphEditor::dragMacroCardBy` calls `repaintCanvas()`, invalidating the cable cache in the same
one-repaint-per-frame pattern `ModuleComponent`'s own body drag uses, so the re-anchored cable is
visible immediately rather than catching up on the next 30 Hz tick; `MacroCardComponent::mouseDrag`
does not call `getParentComponent()->repaint()` itself, since `dragMacroCardBy` is the one repaint
call for the gesture.

## Nested macros

A macro can sit inside another (`Macro::parentId`, see
[`docs/macros/macros.md`](../macros/macros.md)). Create Macro and Cmd+G make them
([grouping rules](../macros/menu-and-membership.md#grouping-rules)); the canvas draws, hides and
hit-tests them as described here, and ungroup, delete, collapse and drag in and out handle them (see
[menu and membership](../macros/menu-and-membership.md#nested-macros)). A patch with no nesting behaves exactly as before.

- **A parent's hull wraps its children.** `computeMacroHullBounds` is recursive: the union is the
  parent's own non-port members plus, for each child, the child's full hull (child expanded) or its
  live card (child collapsed, the same rect `macroCableAnchorBounds` returns); the margins, chip row
  and port strips are then added as for any macro. `macro.bounds` is the fallback only when that
  union is empty. The reparent drag's excluded member is excluded inside the children too.
- **Effective collapse.** A macro with a collapsed ancestor is hidden completely: no hull, chip,
  strips, card or port widgets, and its members stay hidden (`MacroSet::isEffectivelyCollapsed`,
  `isVisible`, `outermostCollapsedAncestorOf`). Its own `collapsed` flag is kept, so a child that was
  collapsed shows as a card again when its parent expands. `syncMacroCards` shows a card only for a
  macro that is collapsed and has no collapsed ancestor.
- **Clicks go to the innermost macro.** `macroHullAt`, `macroChipAt` and `macroCollapseButtonAt`
  pick the deepest visible macro under the point, then the smallest one when two unrelated macros at
  the same depth overlap. So the hull-drag preference moves the inner macro when the press lands in
  its hull, and the outer one only from space that belongs to the parent alone.
- **Paint order is parents first** (`macro_nesting::macrosParentsFirst`, used by both the hull
  painter and `paintMacroPortStrips`), so a child's outline, chip and strips draw over its parent's.
- **Selecting a macro selects everything inside it.** `selectMacro` selects the members of the macro
  and of every macro nested under it; `isMacroSelected` compares against that same set. The card's
  name list, bypass/mute state and fan-out, and "Delete Macro and Members" are transitive too (a
  nested macro's port nodes are still left out). The card's preview is not: it shows each child as
  one box ([the collapsed card](#the-collapsed-card) above,
  `MacroGroupController::macroMemberPreviews`).
- **Folding a parent folds an open child first,** then flies its card into the parent's card; expanding
  the parent brings the child back as it was left ([Macro fold](animation.md#macro-fold)).
- **Moving a parent carries its collapsed children.** A collapsed child is its own card component,
  which a member drag does not move. `dragSelectionBy` moves the live card of every collapsed macro
  carried by the drag, and the drop (`finalizeSelectionDrag`, which `finalizeMacroCardDrag` also
  runs) shifts its `bounds` by the members' final delta, so it does not reappear in the old place
  when its parent expands. "Carried" means collapsed, with every member moving and every member of
  its parent moving too (`macro_nesting::collapsedMacrosCarriedBy`). A top-level card being dragged,
  or a nested card dragged on its own, is not carried, so its own drag writes its bounds as before.
  The chip and hull drag, and a group drag started on a member module, record graph and macros as
  one undo step for this reason.
- **Cables** map a hidden node to its outermost collapsed ancestor, the one card drawn for it; see
  [cables](cables.md#nested-macros).

## A folded macro with a face

A macro that has a face (`Macro::face`, [custom-module-design.md](../macros/custom-module-design.md)) draws it as its
folded card; a macro without one is drawn as everything above says. `MacroCardComponent::syncFace`
(`MacroCardFace.cpp`) runs in every `syncMacroCards` pass.

- **The body.** A `CardBody` built with the face constructor and a `MacroFaceBodyHost` (`CardBodyHost` for the card).
  Each face item resolves through `MacroGroupController::resolveMemberNodeId` to the member's processor and parameter;
  only a descendant, non-port, built-in member counts, and a `poly` item is left out (the face has one Poly switch of
  its own, below). The controls sit on a panel in the theme's card surface under the macro-coloured header, so a knob reads as
  on any module card. The preview boxes and the member count are not drawn. The body is rebuilt when the face, a
  resolved processor or the membership changes, and dropped, before the processors go, from
  `GraphEditor::fireBeforeDetachAllModuleComponents` and `detachModuleComponentsFor`, and, for a removal that goes
  around those seams (a mixer row's Remove, `MixerInsertList::removeRow`), from `MacroGroupController::dropFacesBoundTo`, so no
  attachment outlives a member. A knob's undo comes from the member's own (hidden) card, which listens to the same parameter.
- **Jacks along the top.** `macroCardPortLayout` places them like a module card's: inputs left, outputs right, a row
  every 20 px from 14 px under the title strip, the body below the lowest jack (`MacroFaceGeometry.h`). The side strips and the
  '+' and '-' buttons are not drawn (`macroCardStripWidths` is {0, 0}). Every consumer of the layout (painting, hit
  testing, the port panel, `collapsedCardJackAnchor` and so every cable end) follows it, and a stereo port keeps its
  one or two rows by its own Dual I/O state. The body rides the card's bottom edge while a port glide changes the
  height.
- **Size.** Width is `cardwidth::widthFor(280, face.widthStep)` (280, 420, 560 or 700). Height is the lowest jack,
  `CardBody::layout(.., apply = false)`, the footer row and the bottom padding, at least 90; the same measure the
  apply pass uses. `syncMacroCards` gives the card that size. A face write, or a fold of a faced macro, that grows
  the card runs `makeRoomFor` inside its undo record. The Library's drop outline and a landed custom module use the same
  measure from the face's plan alone (`MacroFaceMeasure.h`, defined in `MacroCardFace.cpp`: `faceCardHeight`, `estimateSnippetCardSize`, which
  inserts the snippet into a scratch graph), so the outline is the card that lands.
- **Mouse.** A press on a face control belongs to the control and never starts a card drag; a press on the body's empty
  area drags and selects the card like a plain folded card.
- **Fold motion.** The existing fly. `macro_preview::faceBoxes` is the face mode of `boxes`: each member flies to the
  bounding box of its own controls, or to a small box at the card's centre when it has none, and the card (face
  included) takes over from the ghosts on the same frames as a plain card.
- **Control menu.** Right-click (or the menu key on a focused control, which puts the menu beside it) gives the items
  the member's own module card gives: a knob or fader "Automate", then the MIDI Learn block
  (`UI/MidiRemote/NodeParamMenu.h`, shared with the module card), then a Filter cutoff's "Snap to notes"; a choice or
  switch the MIDI Learn block alone. The module card's "Modulate" and card layout items are not offered, and a mod dot,
  ring-amount drag or cable drop on a face knob is not built. Items act on the member node.
- **Marks and rings.** The face keeps one `MidiLearnableRegistry` per member node, the module card's own class
  (`UI/MidiRemote/MidiLearnableRegistry.h`), so MIDI badges, the armed outline, automated markers and their tooltip and
  screen-reader lines match. Rings use the module card's fades and painter (`ModRingFades`, `ModRingPaint.h`). The card
  has no picture cache: rings are drawn in `paint`, and a ring frame repaints only the ring's own box
  (`GraphEditor::timerCallback` -> `tickFace`, `ModRingPump` for its frames).
- **The Poly switch.** One pill in the footer (`MacroFacePoly.h`) over every member, nested ones included, that has a
  Poly switch: lit when all are poly, half lit when they differ, dark when none; none at all without such a member. A
  click makes all poly, or all mono when all already are, through `PolyChainController::setNodesPoly` as one undo step;
  modules outside the macro are not switched. Its accessible name is "Poly, mixed, 2 of 3 modules" (the module names
  follow when there are three or fewer). Its tooltip lists the modules it switches by their card titles, each with
  its state, and says what a click does ("Poly: Oscillator on, Filter off. Click to switch both on"); more than fit
  the 90-character tooltip cap become "and N more" (`macroPolyTooltip`). It has no MIDI Learn (it stands for several
  parameters).
- **The Edit button.** The pencil in [the header](#the-header) (id `editFace`) opens the Edit Layout the right-click item
  opens, and the Open Card Editor key (E) presses it with the card selected or focused. A faceless folded card has none
  (its menu item still suggests a face).
- **Keyboard and screen reader.** The arrows select a folded card like any module card, Return steps into its face,
  Tab and Option+arrows walk the controls and the Poly switch in reading order, then the Edit button and the fold arrow, Esc (or Tab past either end) goes back
  to the canvas. Each control is named by its parameter and described as "Cutoff, knob, Filter"; its tooltip
  says whose it is ("Cutoff, in Filter"), then what a card's own tooltip explains, within 90 characters. Double-click
  elsewhere on the card still opens the macro, and folding it again brings the face back with the values the parameters
  have. With a folded card selected, the menu key (Shift+F10) opens the card's own menu beside it, so Edit Layout
  needs no mouse.
- **Test mode.** The card's state adds `face`, `faceControls`, `faceWidthStep` and `faceWidth`; a control is
  `macroCard:<name> > <parameter name>`. The open macro's own fold control (the hull's collapse button, painted on the
  canvas) is `macroCard:<name> > fold`. The hidden `macroCard:<name> > faceState` reports `rings` (each ringed control
  as `name:position`), `badges` and `automated`; the pill is `macroCard:<name> > Poly`.

- **Edit Layout.** The module card's on-card editor opens over the face
  ([custom-module-design.md](../macros/custom-module-design.md#rendering-and-editing)). A faceless macro draws the
  suggested face from the transient `Macro::previewFace` while the editor is open; it is never saved, and every geometry
  read (`macro_face::drawsFace`, `Macro::shownFace`) sees it. A rebuild of the body tells the open editor, so an undo
  re-syncs its outlines.

## Undo and persistence

A macro mutation that also changes the graph (delete) goes through
`AppUndoManager::recordGraphAndMacroChange`, which pushes a graph `SnapshotAction` and/or a
`MacroSnapshotAction` — only for the domain or domains that actually changed — inside one
transaction, so one `undo()` restores the nodes and the macro membership together. A macro-only
mutation (group, ungroup, rename, recolour, collapse) never touches the graph, so only the
`MacroSnapshotAction` is pushed. Both push onto the same `juce::UndoManager` as every graph and
timeline change, so Cmd+Z stays one chronological stack across all three domains. Like the graph's
own `SnapshotAction`, `MacroSnapshotAction` carries a `postRestore` hook calling
`GraphEditor::updateComponents()` after every undo and redo, so the canvas — cards, member
visibility — resyncs; a macro-set restore with no accompanying component sync leaves stale cards on
screen.

**Persistence.** `"macros"` is a reserved top-level `project.json` key, treated **exactly** like
`"timeline"`: detached before `AIStateMapper::validatePatch(trusted=false)` runs, which refuses a
payload carrying it (`PatchValidationError::MacrosNotAllowed`); validated separately and
all-or-nothing via `MacroSet::fromVar`; applied only after both that and the timeline validation
pass; and set **last** on save, so the live `MacroSet` — never a stashed value — is authoritative.
`MacroSet::retainOnly()` prunes member uuids that do not resolve to a live node after
`TimelineReconciler::reconcile` runs, dissolving any macro left with none — the same validate
strictly, apply faithfully trust-boundary shape [snippets-clipboard](snippets-clipboard.md) describes
for snippets, on the same reserved-key footing as the timeline.

**Snippets and the clipboard round-trip macro membership too.**
`SnippetManager::extractSnippet` takes the live `MacroSet` and captures a macro into the snippet's
own `"macros"` array — a *different* reserved key from the project-bundle one above, scoped to the
snippet file's own JSON dialect — only when **every** one of its members is inside the selection
being extracted, the same self-contained rule connections and modulations already follow. On the way
back in, snippet node ids are renumbered, so a captured macro's membership travels through
`AIStateMapper::applyJSONToGraph`'s `outIdMap` parameter (json id to live `NodeID`) and
`SnippetManager::insertSnippet`'s `outMacros` parameter resolves it to the pasted copies' fresh
uuids, ready to hand straight to `MacroSet::add()`. Cmd+C / Cmd+V / Cmd+D go through this same path,
being snippets that never reach disk.

**Configured I/O (`Macro::ports`) travels with the macro, not separately.** Each macro entry's
`"ports"` array is keyed by the same snippet node id as `"members"` — never by `nodeUuid`, since a
snippet renumbers ids on insert — and is built FROM the same resolved member map `outMacros`
populates, never independently: a port whose underlying node failed to resolve, or was outside the
selection (which cannot happen for a fully-contained macro but is guarded anyway), is dropped along
with it.

This is load-bearing, not defensive style: `MacroSet::fromVar` rejects the **whole** macro set if
any port's `nodeUuid` is not one of its own macro's `members`, so a mismatched pairing here would
not surface until the next project or snippet round-trip, as a silent "every macro vanished"
failure.

One thing does NOT travel through a `.agsnip` file: a port's channel shape (Mono/Stereo/Poly,
`MacroPortShape`) rides on the underlying `MacroInlet` / `MacroOutlet` node's `getExtraState()`,
which is trusted-path only (root `CLAUDE.md`). `includeExtraState=false` (Save as Snippet) resets it
to Mono on reload, the same way a Sampler's loaded file or a Wavetable's custom table is dropped
from a saved snippet. Copy, paste and duplicate pass `includeExtraState=true`, the payload never
leaving the process, and keep the shape, the same as they keep a Sampler's sample.

## Neighbours make room

Whatever makes a macro's hull or card bigger (grouping, nesting, adding modules, expanding, adding a
port) pushes the units beside it out of the way, as whole rigid units, inside the same undo step.
Collapsing (or deleting a port or member) brings back the neighbours that growth pushed, when the user has
not moved them and their old spot is still free. See
[Making room when something grows](layout.md#making-room-when-something-grows).
