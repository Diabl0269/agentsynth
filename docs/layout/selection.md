# Selection and Group Drag

Multi-select on the patch canvas: which gesture selects what, the headless `SelectionModel` behind
it, and how a group of cards moves as one rigid body. What a selection can then be turned into is
[snippets-clipboard](snippets-clipboard.md) and [macro-cards](macro-cards.md).

## One rule for every editor

**Where a plain drag is free, it draws the selection box. Where a plain drag already does something else (pans or
paints), Cmd (Ctrl off the Mac) draws it.**

| Editor | Draws the box | Adds to the selection |
|---|---|---|
| Module canvas, controller surface | **Cmd** + drag (a plain drag pans) | **Cmd + Shift** + drag |
| Drum grid | **Cmd** + drag (a plain drag paints; Shift on a press stays the accent) | **Cmd + Shift** + drag |
| Piano roll, timeline clips, automation lanes, curve, morph and EQ editors | plain drag on empty space | **Shift** or **Cmd** + drag |

**Cmd-click** picks or drops one item in every one of them; Shift-click keeps its meaning (a module or macro toggles
on the canvas, a control is added on the surface). A new selectable editor follows the rule and adds an adapter to
`Tests/UI/MultiSelectGestureTests.cpp`, which runs these gestures with real mouse events on all of them.

## The gesture table

Drag on empty canvas already meant **pan**, and that predates selection. Rebinding it to marquee-select (the
Figma/Blender/VCV convention) would have retrained every pan habit, so the box takes a modifier: **Cmd**, the same
key the drum grid uses, where Shift on a press already paints an accent.

| Gesture | Result |
|---|---|
| Drag on empty canvas (Shift held or not) | Pan |
| **Cmd** + drag on empty canvas, inside an open macro too | Marquee-select, *replacing* the selection |
| **Cmd + Shift** + drag | Marquee-select, *adding* to the selection |
| Click a module body | Select just that module — also when it was one of several selected: the group is kept while the button is down so a drag moves it, and a click with no movement collapses the selection onto the clicked module on release |
| **Shift** + click a module | Toggle that module's membership (does **not** start a drag) |
| **Cmd** or **Shift** + click a folded macro card, an open macro's name chip, or an open macro's empty space | Toggle the whole macro in the selection, so several macros can be selected together (each folded card draws its selected outline while all its members are selected). Fold and Pack Macros, Collapse / Expand, Delete and a drag then act on all of them. A Cmd press is held until the pointer moves 4 px or the button is released: on a card or chip a **Cmd** + drag moves the macro and never draws a box, on the empty space it draws one |
| Marquee across folded macro cards | Selects the macros whose cards it touches (their members are hidden, so the card stands in) |
| **Cmd** + click a module (no movement) | Toggle that module's membership, same as Shift |
| **Cmd** + drag a module across an expanded macro's hull (or a plain drag, with the on-by-default "drag without Cmd" preference) | Joins, leaves, or moves the module between macros in one gesture — [`docs/macros/menu-and-membership.md#cmd-drag-across-a-hull-border`](../macros/menu-and-membership.md#cmd-drag-across-a-hull-border) has the full gesture and undo contract; a group drag joins or leaves as a whole on the drop ([group drag](../macros/menu-and-membership.md#dragging-a-group-into-or-out-of-a-macro)) |
| Drag any selected module, or the card or name chip of any selected macro | Move the entire selection together: modules, open macros and folded cards (a folded card follows its hidden members, `macro_nesting::collapsedMacrosCarriedBy`). The drop resolves as one rigid body over what is visible and is one undo step; dropped on an open macro the group joins (modules) and nests in (macros) it, and dragged out of its macro's border it leaves ([group drag](../macros/menu-and-membership.md#dragging-a-group-into-or-out-of-a-macro)). A click (no movement) on a macro's card or chip selects just that macro, as a click on a module does |
| Click empty canvas (no drag) | Clear the selection. Inside an expanded macro's hull the first click selects the macro; a click on the hull of an already-selected macro clears (a double-click on the hull keeps it selected) |
| Right-click a module | Select it if it was not, then open the menu |
| Right-click empty canvas | Open the canvas menu (Paste Here / Select All / Go to Output — [shortcuts](../control/shortcuts.md)) — the selection is **kept**, so the menu can still act on it |

Two details that are easy to get wrong:

- **Deselect-on-click is deferred to mouse-up.** `GraphEditor::mouseDown` only *arms*
  `pendingEmptyCanvasClick`; the first `mouseDrag` clears it. If the clear happened on mouse-down,
  every pan would wipe the selection.
- **A Shift-modifier-click never arms the dragger; Cmd and Ctrl do.** A name chip and a folded card hold a Cmd
  press the same way (`MacroGroupController::holdChipPress`, `MacroCardComponent::heldCmdPress_`).
  `ModuleComponent::bodyDragActive` still gates `mouseDrag` / `mouseUp` for Shift, because
  `juce::ComponentDragger::dragComponent` must not run when `startDraggingComponent` was never
  called. Ctrl (insert-between, see [smart-connections](smart-connections.md)) and Cmd (macro
  reparent) each arm a DEFERRED click-versus-drag classification instead: a held press leaves the selection as it
  was, the first real movement (4 px) collapses it onto the card and starts the drag, and a release before that
  toggles the card.

## Keyboard

The canvas selection is also the keyboard's card focus: there is no separate "focused card".
`CanvasCardKeyboard` (`Source/UI/Graph/CanvasCardKeyboard/`, owned by `GraphEditor`, which hands it every key
first) maps the arrows to `selectModule` on the nearest card in that direction (`nearestCardInDirection`,
`Source/UI/Graph/CardNavigation.h`), Alt+arrows to a one-grid-step move committed exactly like a drag
(`captureBeforeState` → `finalizeModuleDrag` → `pushSnapshotFromCapture` for one card;
`beginSelectionDrag` → `dragSelectionBy` → `finalizeSelectionDrag` inside `recordGraphAndMacroChange` for a
group), and Return to `ModuleComponent::enterFromKeyboard`. Inside the card, `ModuleComponent::keyPressed`
(`ModuleComponentKeyboard.cpp`) cycles Tab within the card and hands focus back to the canvas on Escape. Keys
and defaults: [shortcuts](../control/shortcuts.md#canvas-card-keys).

## SelectionModel

`Source/UI/Graph/SelectionModel.h` is header-only with no `Component` or graph dependency, so the
selection rules are testable headlessly (`Tests/UI/Graph/SelectionModelTests.cpp`).

- `SelectionModel` wraps a `std::set<NodeID>`: `add` / `remove` / `toggle` / `setSelection` /
  `contains` / `retainOnly`. `NodeID{0}`, the graph's invalid-node sentinel, is rejected outright.
- `getSelected()` returns **ascending uid order**, never click order. Snippet extraction walks that
  order, and a snippet's node list must not depend on how the user happened to click.
- `retainOnly(alive)` is the staleness guard. `GraphEditor::pruneSelection()` calls it from
  `updateComponents()`, which every node-removing path (delete, undo/redo, preset load) already
  funnels through, so a selection can never name a freed node.
- `hitTestMarquee` uses **intersection, not containment** — clipping a module's edge selects it.
  Requiring full enclosure makes a 560 px `kDoubleWidth` Sequencer practically unselectable when
  zoomed out. A degenerate, zero-area band selects nothing, so Cmd-click on empty canvas
  deselects rather than grabbing whatever is under the cursor.

The marquee band is stored and painted in **canvas coordinates**, in
`GraphContentComponent::paintOverChildren`, so it stays locked to the modules it is selecting while
zoomed or panned.

## Selection repaints stay bounded

`ModuleComponent` is buffered to an image, so repainting every card on every marquee frame would
re-rasterize the whole canvas — exactly what [rendering](rendering.md) forbids.
`GraphEditor::applySelectionChange()` diffs the old and new selection and repaints **only the cards
whose state flipped**. During a marquee drag that is zero repaints until the band actually crosses a
module boundary.

The selected treatment itself is not new drawing code: `AppLookAndFeel::drawModulePanel()` always
had a `selected` parameter (accent border plus themed glow) that was hard-coded to `false` pending a
selection model. `ModuleComponent::paint` passes `owner.isNodeSelected(nodeId)`.

## Group drag resolves as one rigid body

Followers are placed from **their own recorded origin plus the initiator's delta**
(`selectionDragStartPositions`), never by accumulating per-frame deltas — incremental application
drifts at non-1.0 zoom and shears the group apart.

`finalizeSelectionDrag()` then treats the selection as a single rigid body:

1. Union every member's bounds into one group box.
2. `LayoutUtil::snap()` its top-left.
3. `LayoutUtil::findFreeSlot()` for the whole box against **unselected modules only** — members are
   moving together and must not be obstacles to one another.
4. Apply that one offset to every member, and `updateModulePosition()` each, so positions reach the
   node properties and survive a save and reload.

Calling the single-module `finalizeModuleDrag()` per member instead would spiral them away from each
other and destroy the arrangement the user just made.

**The landing ghost is that same placement, live.** Every tick of a group drag (`dragSelectionBy`, then
`dragMacroCardBy` and the chip drag once they have aimed) runs the drop's own placement on where the cards are now
(`groupLandingOffset`, or `foldedCardLanding` for a lone folded card, both in `GraphEditorSelection.cpp` and called by
`finalizeSelectionDrag` / `finalizeMacroCardDrag` too) and stores one rect per moved visible card in
`GraphDragDropController::setGroupGhosts`. The canvas paints those in place of the single-card ghost, so the ghost
shows where the whole group lands, inside a macro it drops into or out of one it leaves. A widely spread group is
still one rigid box, gaps included, so it can land away from a nearby macro's cards it would straddle; the ghost shows
that too.

`cancelSelectionDrag()` exists for the zero-delta case, a click that never moved. Preset positions
are not necessarily grid-aligned, so running the finalize path on a drag that did not happen would
visibly nudge the group.

## Drag-in-progress flags and their reset sites

`GraphEditor` owns a small family of gesture-scoped flags — `dragPreviewActive` /
`dragPreviewGhost`, `marqueeActive` / `marqueeRect`, `selectionDragActive` /
`selectionDragStartPositions`, and `macroChipDragId` — each normally cleared by exactly one or two
functions (`endDragPreview`, `endMarquee`, `cancelSelectionDrag` / `finalizeSelectionDrag`), reached
from the real `mouseUp` of whichever component armed them (`ModuleComponent`, `MacroCardComponent`,
or `GraphEditor` itself).

**A `mouseUp` that never runs its matching cleanup leaves a ghost or marquee rectangle drawn
indefinitely.** Two ways that happens, and what closes each:

1. **A modal window swallows the `mouseUp`.** A double-click-to-rename on an expanded macro's chip,
   and on a collapsed macro's card, each opens a modal `AlertWindow`
   (`enterModalState(true, ...)`) whose global input grab swallows the drag's own `mouseUp`. Both
   `mouseDoubleClick` overrides cancel the armed drag unconditionally rather than depending on that
   `mouseUp` ever arriving.
2. **A component rebuild mid-gesture destroys the component that owns the live drag**, so its
   `mouseUp` can never arrive at all — not swallowed, simply undeliverable, since JUCE has nothing
   left to deliver it to. `ModuleComponent::mouseDown` arms `dragPreviewActive` /
   `selectionDragActive` and `MacroCardComponent::mouseDown` (`beginMacroCardDrag`) arms
   `selectionDragActive`, both resetting only from their own `mouseUp`. Two rebuild paths can
   destroy that component first: an async apply — for example an AI patch landing mid-gesture via
   `MainComponent::aiPatchAboutToApply` into `GraphEditor::detachAllModuleComponents()`, which
   deletes every `ModuleComponent` unconditionally — or the dragged node or macro itself being
   removed (undo, any other document mutation) and pruned by the next
   `GraphEditor::updateComponents()` / `syncMacroCards()` pass.

   `GraphEditor::cancelLiveDragGestures()`, which cancels `selectionDragActive` and
   `dragPreviewActive` together, is called from all three sites: unconditionally in
   `detachAllModuleComponents()`, where every component is going so cancelling is always correct;
   and, in `updateComponents()` / `syncMacroCards()` / `detachModuleComponentsFor()` (an undo or redo
   that frees some nodes), only when the SPECIFIC component being removed
   is the drag's own initiator (`dragPreviewSelfId` for a module drag,
   `MacroCardComponent::isBodyDragActive()` for a card drag). A non-initiating group member
   vanishing on its own is harmless: the initiator survives, its real `mouseUp` is still coming, and
   `finalizeSelectionDrag`'s lookup simply skips a stale id it cannot find.

`marqueeActive` / `marqueeRect` and `macroChipDragId` need no such guard: both are armed and reset
entirely within `GraphEditor::mouseDown` / `mouseUp` itself, which is never one of the components a
rebuild destroys.

`Tests/UI/Graph/DragStateResetTests.cpp` drives every flag-arming real gesture — plain and
multi-select body drag, Ctrl-insert drag, marquee, macro chip drag, macro card drag, both
double-click-rename cases, and a release reported far outside the pressed component's own bounds —
through the actual `mouseDown` / `mouseDrag` / `mouseUp` callbacks and asserts every flag clears.
`Tests/UI/Graph/DragStateAsyncRebuildTests.cpp` covers the second case: it arms a drag through the
same real gesture path, then drives `detachAllModuleComponents()` / `updateComponents()` / a
member-removing `updateComponents()` in place of the `mouseUp` that a rebuild makes impossible, and
asserts the flags still end clear with nothing crashing.

## Canvas mouse gestures

Multi-select is layered on top of the existing pan gesture rather than replacing it, so no existing
habit changes. The rest of this doc is the full contract.

| Gesture | Action |
|---------|--------|
| Drag on empty canvas | Pan |
| **Cmd** + drag on empty canvas | Marquee-select, replacing the selection |
| **Cmd + Shift** + drag | Marquee-select, adding to the selection |
| Click a module | Select just that module |
| **Shift**/**Cmd** + click a module | Toggle that module in the selection |
| Drag any selected module | Move the whole selection together |
| Drag a module across an expanded macro's outline | Join, leave, or move it between macros (a plain drag by default; **Cmd** + drag when "Drag modules into and out of macros without Cmd" is off in `Settings → Preferences`; single module only, never a group). See [macro membership](../macros/menu-and-membership.md#cmd-drag-across-a-hull-border) |
| Click empty canvas | Clear the selection |
| Right-click a module | Copy / Duplicate / Paste / Save as Snippet / Delete for the whole selection |
| Right-click empty canvas | Paste Here (at the click point) / Select All Modules / Go to Output (see [Locate Master](../control/shortcuts.md#locate-master); greyed out with neither Master nor Audio Output) |
| Double-click a connected jack | Disconnect every cable on that port (on by default; `Settings → Preferences`); on a CV jack that drives a modulated knob, remove its one source or, with several, pick which |

Right-clicking empty canvas keeps the selection rather than clearing it, so the menu can still act
on what is selected. "Paste Here" drops the group at the click point and re-anchors the paste
cascade there, so a following `Cmd+V` continues from the same place.
