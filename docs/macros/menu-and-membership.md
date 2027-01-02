# Macro Menu and Membership

Where a macro's own actions are reachable from, and every way a macro's membership changes: the menu
items, a Cmd-drag across the hull border (or a plain drag, with the Preferences toggle), a library
module dropped on a hull, and the collapse control on an expanded hull. The port
machinery every membership change runs is [`docs/macros/auto-ports.md`](auto-ports.md).

---

## The macro menu's entry points

`GraphEditor::buildMacroMenu` is the ONE builder for a macro's own actions — Expand and Collapse,
Rename, Change Colour, Configure I/O, Bypass and Mute, Save as Snippet, Ungroup, Add Selection to
Macro, Remove from Macro, Delete Macro and Modules. Three sites reach it, all funnelling through it
rather than keeping their own copies:

1. **The collapsed card's own right-click** (`MacroCardComponent::showContextMenu`). It passes its
   own inline-rename callback as `buildMacroMenu`'s `renameAction` override, which the other two
   sites have no card to host.
2. **Right-clicking empty canvas inside an expanded macro's hull** (`GraphEditor::mouseDown` through
   `macroHullAt()`), reachable without collapsing first.
3. **Right-clicking a MEMBER MODULE itself** (`ModuleComponent::buildModuleContextMenu`) — appends
   `buildMacroMenu()`'s items as a "Macro: `<name>`" submenu on the module's own right-click menu,
   when and only when the clicked module resolves to a macro via `MacroSet::findByMember()`. A module
   in no macro sees no change to its menu at all. This site deliberately does **not** pre-select the
   macro at click time: a member module's own right-click retargets the *module* selection, so its
   own Copy, Duplicate and Delete Module items act on what was clicked, and macro-wide selection
   happens only if and when a macro submenu item is invoked.

## Ungroup and Save as Snippet act on the selection

`buildMacroMenu()`'s "Ungroup" and "Save as Snippet..." act on the **current selection**
(`ungroupSelection()` / `onSaveSnippetRequested`), not on the macro id the menu was built for, so
**`buildMacroMenu()` itself selects that macro** (`selectMacro(macroId, false)`) immediately before
running either one, rather than leaning on each caller to have pre-selected it.

**Why this is a behaviour rule and not plumbing.** Only entry point 2 ever pre-selected the macro.
Without the rule, right-clicking one collapsed card while *other* macros' cards were also selected
and choosing "Ungroup" dissolved every selected macro rather than the one right-clicked — and
invoking "Ungroup" from a member's macro submenu while a *different* macro's module was also selected
dissolved both. It now acts only on the macro whose menu was opened, which is what a user reading
"Ungroup" off that card's own menu expects.

Entry point 2's own `selectMacro()` call is redundant as a result but is left in place;
`GraphEditor::mouseDown`'s own comment calls it load-bearing rather than cosmetic, because `mouseUp`
deliberately preserves whatever was selected on a right-click so the canvas menu's Paste keeps
working.

## Adding to and removing from a macro

`GraphEditor::addSelectionToMacro` and `removeSelectionFromMacro` are the incremental counterparts to
`groupSelectionIntoMacro`/`ungroupSelection` for a macro that already exists, offered by
`buildMacroMenu` as two items right after "Ungroup". Before them, the only way to change who is in a
macro was to ungroup it — dissolving the record — and group again.

- **"Add Selection to Macro" is computed from a candidate list captured BEFORE either call site's own
  forced reselect, never from the selection `buildMacroMenu` sees when it runs.** Both the collapsed
  card's right-click and the expanded hull's empty-space right-click call `selectMacro(macroId,
  false)` before showing the menu at all (the card or hull highlights what is about to be acted on),
  so by the time `buildMacroMenu` runs "the current selection" is already just this macro's own
  members and any external batch the user picked before right-clicking is gone. Reading the live
  selection inside `buildMacroMenu` therefore shipped the item silently unreachable from BOTH real
  entry points, caught only by live GUI testing — every test up to that point called
  `buildMacroMenu()` directly with `setSelectedNodes()` already set, which never exercises the real
  `mouseDown`-and-reselect sequence a live click goes through.
  `buildMacroMenu(macroId, renameAction, addCandidateSelection)` takes an optional third parameter, a
  `const std::vector<NodeID>*`; both call sites capture `getSelectedNodes()` themselves one line
  before their own reselect and pass the address through. **"Remove from Macro" is unaffected and
  still reads the CURRENT live selection** — correct either way, since after either reselect it
  equals the macro's own members, which is exactly what removal should see. The member-submenu graft
  passes no override and falls back to the live selection, since its own
  retarget-if-not-already-selected never destroys an external batch the same way.
- **The forced reselect is skipped whenever there was ANY prior selection at all.** Both call sites
  check `priorSelection.empty()` before calling `selectMacro`/`isMacroSelected`. Any non-empty prior
  selection, addable or not, survives untouched along with its selection border; the reselect fires
  only for the genuinely empty case, which is what lets "Ungroup"
  find the macro's own members via live selection when nothing else was selected. Narrower conditions
  were tried and were both wrong: gating on "the prior selection has something addable" fixed a user
  seeing no cue for what "Add Selection to Macro" was about to insert, but left the symmetric bug
  that selecting a **partial subset of the macro's own members**, meaning to remove just that subset,
  still force-reselected every member — because a pure-member subset has nothing addable either.
- **A top-level "Remove from Macro" item sits on a member module's own menu**, alongside the nested
  "Macro: `<name>`" submenu's copy of the same verb, because the nested one was correct but
  undiscoverable: a user's first instinct right-clicking a module they want out of a macro is to
  right-click the module, not to open its macro's submenu first.
  `ModuleComponent::buildModuleContextMenu` grafts it next to "Expand/Collapse Macro", calling
  `GraphEditor::removeNodeFromMacro(nodeId)`, which resolves that node's own uuid and calls
  `removeSelectionFromMacro(macro->id, {uuid})` directly, **never the live selection** — so it always
  acts on exactly the module whose card was right-clicked, regardless of what else is selected. It is
  only reachable for an ordinary member: `mouseDown` routes a port module (`isMacroPortType`) to
  `buildMacroPortContextMenu()` before `buildModuleContextMenu` is ever built, so
  `macroForNode(nodeId) != nullptr` here always means a real member.
- **Each item is omitted, not shown disabled, when it would have nothing to do** — mirroring "Mute
  Macro"'s own precedent of omitting a command that can only ever no-op. "Add Selection to Macro"
  needs the captured selection to contain at least one uuid not already a member of THIS macro;
  "Remove from Macro" needs at least one ordinary, non-port member of THIS macro in it. The label
  pluralises ("Remove Selection from Macro") when more than one member is being removed. Neither label is
  offered when the selection holds every module of the macro, nested ones included: that is "Ungroup".
- **Ports are never pulled out of `members` by either path.** A port's uuid in the selection is
  skipped by `removeSelectionFromMacro`, not merely hidden from the count, since a port has its own
  delete affordance and removing one through this generic path would desync the "every port's
  `nodeUuid` is a member" invariant `MacroSet::fromVar` enforces on load.
- **One `recordGraphAndMacroChange` undo step per gesture**, matching every other macro mutation —
  covering the port splices and the membership change together, not as two separate steps.

## Incremental port splicing on a membership change

A membership change can make the crossing set change in **both directions at once**, which the plain
creation-time `buildMacroPortCrossingPlan` was never built to see past a full "inside" set passed in
one shot. Three members, each scoped to exactly one direction of one operation, do it instead:

- **`buildMacroPortCrossingPlanForNewMembers(macroId, addedUuids)`** — the plan for
  `addSelectionToMacro`. Computes `buildMacroPortCrossingPlan` over (existing ordinary members plus
  `addedUuids`), then keeps only groups whose internal node is one of `addedUuids` — a group fronting
  an already-established member is a pre-existing un-ported crossing this add did not create, and is
  left alone — and drops any edge whose external endpoint is one of the macro's OWN existing ports,
  since that crossing is not new either.
- **`macroPortsThatBecomeInteriorOnAdd(macroId, addedUuids)`** — the reverse direction. If the joining
  member was already wired straight into one of the macro's EXISTING ports from outside, that port's
  job is now redundant (both its ends are interior) and it must be spliced back OUT into a plain
  direct connection, or the join leaves a pointless double port (port to new port to joining member).
  It returns only ports where *every* remaining connection's other side is now interior; **a port
  with even one connection to a node that stays genuinely external is never returned**, since
  splicing it out would silently drop that cable — `spliceOutMacroPort`'s "wired on only one side,
  so it disappears" behaviour is safe only when the whole macro is dissolving alongside it.
- **`buildMacroPortCrossingPlanForRemovedMembers(macroId, removedUuids)`** — the plan for
  `removeSelectionFromMacro`. Computes `buildMacroPortCrossingPlan` over the REMAINING ordinary
  members (existing minus `removedUuids`, still excluding the macro's own ports), then keeps only
  edges whose external endpoint is actually one of `removedUuids` — otherwise a remaining member's
  pre-existing, already-ported connection would look like a brand-new crossing too, since its port is
  excluded from the "inside" set like any other port, and would get double-ported.
- **`macroPortsThatBecomeObsoleteOnRemove(macroId, removedUuids)`** (FRO195, 2026-09-27 founder
  decision) — the remove-side mirror of `macroPortsThatBecomeInteriorOnAdd` above. If a departing
  member was the interior leg of one of the macro's EXISTING ports, that port is now bridging two
  things that are BOTH external (the departing member, and whatever was already outside) — obsolete,
  not a real crossing — and must be spliced back OUT the same way ungroup does, or the leave strands
  a port on the hull still cabled to a now-outside module. Same "every remaining connection's other
  side must be interior, or the port is never returned" safety `macroPortsThatBecomeInteriorOnAdd`
  applies, computed against the REMAINING ordinary members (mirroring
  `buildMacroPortCrossingPlanForRemovedMembers`'s own "inside" set).

  This was a pre-existing gap on `main`, found by user testing of FRO40's Cmd-drag-out gesture:
  `removeSelectionFromMacro` had always done only the "create a new crossing port" half of the
  incremental logic above, never this "retire an existing one" half — `addSelectionToMacro` had
  BOTH halves from the start. Audio still reached its destination either way (the stranded port
  was a live pass-through), so this was graph clutter and a misleading picture, not broken sound.

  A modulation chain (LFO to attenuverter to knob) re-routes through macro ports on every drag in or out,
  not just the first: in `MacroGroupControllerPortSplice.cpp` a hidden attenuverter stands for the module on
  its other channel-0 edge (`throughAttenuverter`) in `macroPortsThatBecomeInteriorOnAdd`,
  `macroPortsThatBecomeObsoleteOnRemove` and the edge filters of both crossing-plan builders. A modulation
  re-routed by a drag out takes the grouping shape LFO to attenuverter to inlet to knob.

  Every node and cable change the splicing makes is issued with `UpdateKind::none` inside a
  `synth::GraphRebuildScope`, and each membership change (`applyMacroMembershipChange`,
  `addSelectionToMacro`, `removeSelectionFromMacro`, grouping and ungrouping) opens one around all of it, so
  the audio graph is rebuilt once per crossing, not once per re-routed cable
  ([graph-queries.md](../architecture/graph-queries.md#one-audio-graph-rebuild-per-edit)).

`buildMacroPortCrossingPlan`'s own `memberUids.size() < 2` early return was removed: the incremental
callers legitimately need a crossing plan for a one-member "inside" set — removing one of a macro's
two ordinary members leaves exactly one remaining member whose newly external cable still needs a port
— and the loop itself was always correct for any size.

**Ordering matters in both directions.** `addSelectionToMacro` splices new ports in, THEN splices
redundant ones out, both inside the same `recordGraphAndMacroChange` transaction as the membership
change. `removeSelectionFromMacro` splices new crossing ports in, then splices obsolete ones out,
BOTH before the membership removal, because `spliceMacroPorts`/`spliceOutMacroPort` need
`macros.find(macroId)` to still resolve and `removeMemberEverywhere` can dissolve the macro record
outright if the removal drops its last member — doing both splices first means that dissolve, if it
happens, always lands after the boundary is already correct. A member leaving with a cable to a
staying member AND a cable through an existing port to an outside module hits both halves in the
SAME call.

Without this, removing a module from a macro left its cable correctly rendered as an un-ported
boundary crossing but with no real port, unlike what a from-scratch grouping would have given it.
Configure I/O remains the manual way to add or reshape a port beyond what either automatic path
covers.

## Cmd drag across a hull border

**Cmd-drag a module across an EXPANDED macro's hull border to add it to, remove it from, or move it
between macros** — the drag itself decides membership, with no separate confirmation step. Before this
the only routes were the menu items above and ungroup-then-regroup, both explicit and several clicks
away from the drag the user is already doing. With the [drag-without-Cmd
preference](#dragging-without-cmd-the-preference) (on by default) a plain drag of a single module does
the same.

**The query, `MacroGroupController::macroDragJoinOrLeaveTarget`** (declared beside `macroHullBounds`
and `macroHullAt`), is given the dragged node's id and its CENTRE — not its top-left — in canvas
coordinates, and answers with a `MacroDragTargets { leave, join }` pair, each a macro id or empty:

- **JOIN only (`{"", B}`)** — the dragged node is in no macro: test its centre against the plain
  `macroHullAt()`, which already only considers EXPANDED macros (a collapsed one is never a candidate,
  since its members are hidden `ModuleComponent`s that cannot be dragged at all) and picks the
  smallest hull when more than one overlaps.
- **Staying (`{"", ""}`)** — the dragged node IS a member of macro A and its centre is still inside
  `macroHullBoundsExcluding(A, ownUuid)` (or that hull is empty, so there is nothing left to leave).
  This variant exists because `macroHullBounds()` is a LIVE union of member bounds, so a member
  dragged OUTWARD keeps inflating its own hull's union and could never test as outside, and so could
  never leave. One consequence worth knowing: for a two-member macro, `macroHullBoundsExcluding`
  reduces to just the OTHER member's own footprint, so almost any drag of either member reads as
  outside it — by design, not a bug; the wider the macro, the more room a member has to move before
  crossing out. With three or more members the exit distance is direction-dependent but never
  unbounded: three members in a horizontal row is the worst case (the two outer members keep the
  excluding hull wide along the row), and leaving is still reachable, just further along the row, and
  short in the perpendicular direction.
- **LEAVE only (`{A, ""}`)** — the centre is outside A's excluding hull and over no other expanded
  hull.
- **Transfer (`{A, B}`)** — the centre is outside A's excluding hull AND inside another expanded macro
  B's hull: the module leaves A and joins B in the same gesture. The JOIN scan for a member of A
  deliberately SKIPS A (`macroHullAtExcluding`, a private variant of `macroHullAt`; the public
  `macroHullAt` that click and right-click hit-testing use is unchanged). A's live hull still
  contains the dragged module — it is one of the members being unioned — so a plain `macroHullAt`
  would answer A itself, or something inside A, and never B.

A transfer is one continuous drag from A's hull into B's: the leave test and the join test are both
answered from the one query, and `finalizeMacroMembershipDrag(module, leaveId, joinId)` applies them
together (see "One undo step" below).

**A Ctrl or Cmd press is one deferred classification.** The press only records the selection it found
(`ModuleComponent::togglePressSelection`) and changes nothing on screen, however long it is held. Once the
pointer has moved `kModifierDragThreshold` (4 px; a trackpad click trembles) `startBodyDrag` collapses the
selection onto the pressed module and arms the drag a plain press arms at once; released before that, it is the
additive-select toggle. `GraphContentComponent::paint()` reads
`GraphEditor::getMacroDragLeaveId()` and `getMacroDragJoinId()` and draws the SAME dashed hull stroke
heavier and fully opaque for a macro that is the live leave OR join candidate (a transfer emphasises
both), rather than inventing a second visual language for "about to change".

**Whether a drag can reparent at all is a THIRD, separate flag — `reparentArmed` — not derived from
"a Ctrl or Cmd press is pending".** That seemed safe (one is always pending
exactly when a drag might cross a hull) and was wrong: on macOS Ctrl and Cmd are genuinely distinct
keys, so a plain Ctrl-drag — the shipped insert-between gesture, unrelated to membership — also sets
a pending press, and that silently let it reparent whenever it happened to cross a hull,
compounding two gestures nobody asked to combine. `reparentArmed` is decided by ONE helper,
`ModuleComponent::computeReparentArmed`, from `e.mods.isCommandDown()` (or, with the preference on,
a plain single-module drag — see below) and never from which branch fired, so a click or drag with
neither modifier and the preference off reaches the branches with it false. The platform matrix that
falls out (preference off; the preference only adds plain single-module drags to the "reparent" rows
and never touches Ctrl):

| Platform | Gesture | `reparentArmed` | Result |
|---|---|---|---|
| macOS | Cmd-drag | true | reparent (join or leave) only |
| macOS | plain drag of a single module (the drag-without-Cmd preference, on by default) | true | reparent (join or leave) only |
| macOS | Ctrl-drag | false — `isCommandDown()` is false, distinct keys | insert-between only, unchanged |
| Windows and Linux | Ctrl-drag, which IS Cmd-drag (`commandModifier` is `ctrlModifier`) | true | **both**: insert-between AND reparent, if the drag crosses a hull |

`mouseDrag` recomputes the candidate on every tick but ONLY while `reparentArmed`, via
`GraphEditor::updateMacroDragCandidate`, which stores the pair in `macroDragLeaveId_` /
`macroDragJoinId_` (`getMacroDragLeaveId()` / `getMacroDragJoinId()` are the public accessors).

**`reparentArmed` is re-derived on every `mouseDrag` tick for a SINGLE-module drag, not latched once
at `mouseDown`.** Sampling only at press time meant the user had to already be holding the modifier
before grabbing the module, with no way to discover the gesture since the candidate highlight never
lit up. `mouseDrag` re-reads the live modifier each tick, gated on `!isSelectionDragActive()`: a
multi-selection group drag keeps whatever `mouseDown` latched for its whole gesture (it changes membership
as a group, on the drop: [Dragging a group into or out of a macro](#dragging-a-group-into-or-out-of-a-macro))
— but an ordinary single-module drag can have the modifier pressed or released mid-gesture
and see the candidate highlight arm or clear immediately.

**A macro keeps the border it had at press, and still counts the dragged member as inside, until
that member's centre leaves that border.** `macroHullBounds()` is a live union of member cards, so a
member on the macro's edge defines that edge: tested or painted live, the border would collapse on the
first tick and the member would count as outside at once, and a member pulled toward the edge would
make the hull chase it. Before the card moves (`ModuleComponent::startBodyDrag`, armed or not, since Cmd can arm the
drag mid-gesture) `GraphEditor::beginMacroDragFreeze`
snapshots the live hull, dragged card included, of the member's own macro and every ancestor into
`MacroGroupController` (`freezeHullsForDrag`); `clearMacroDragCandidate` drops it. While it is held,
`macroDragJoinOrLeaveTarget` tests the LEAVE against the frozen border (falling back to
`macroHullBoundsExcluding` when no drag holds one, e.g. a plain query). Membership changes
[live, the moment the centre crosses](#live-membership-during-the-drag), and the macro just joined is frozen
again so the module stays a member until its centre leaves that border.

`GraphEditor::paintedMacroHullBounds(macroId)` is the one painted border: the frozen rect for the
member's own macro and ancestors while `macroDragLeaveId_` is empty (staying), `macroHullBoundsExcluding`
once a LEAVE is armed (the hull lets go of the member), and the ordinary live hull for every other macro,
including one the drag might JOIN (its hull holds none of the dragged module). The dashed outline, the
input/output strips and their '+'/'-' footers (`paintMacroPortStrips`) and, through
`MacroGroupController::setPaintedHullProvider`, the name chip, the collapse button and the hull hit tests
(`macroHullAt`, `macroHullPortButtonAt`) all read it, so none of them stretches to the dragged card. Port
widgets follow the painted border: while it glides (see [Macro borders glide](#macro-borders-glide)) the
glide driver re-docks them every frame.

**The Windows and Linux arbitration happens at `mouseUp`, and only decides WHICH of the two gestures
a reparent-armed drag ends up as, never WHETHER one can fire** — that is `reparentArmed`'s job,
decided at press. A crossing already applied live is not applied again. If the last candidate `mouseDrag`
computed is non-empty (a group drag, or a leave that would dissolve the macro, which wait for the drop),
or the module already moved live, `mouseUp` reparents;
otherwise it falls through to the plain finalize path, which carries Ctrl's own insert-between
behaviour (`SmartConnectionEngine` samples `isInsertModifierDown()` live, from inside
`finalizeModuleDrag`). Because Windows and Linux cannot express "Ctrl but not Cmd" at all, a
Ctrl-drag there that crosses a cable AND a hull in the same gesture performs BOTH. That is a genuine
platform limitation, not a bug — there is no way to offer the two gestures as separately addressable
without a second, unrelated modifier.

### Live membership during the drag

**The module joins or leaves the moment its centre crosses the border, not on release.** When
`updateMacroDragCandidate` finds a crossing, `canApplyMembershipLive` / `applyMembershipLive`
(`GraphEditorDragDrop.cpp`) run the same incremental add and remove as the drop path, so the cables
re-route through (or away from) the macro's ports during the drag and nothing moves on release. The
macro just joined is re-frozen (its border held where it is), so the module stays a member until its
centre leaves that border — the same hysteresis as the press-time freeze. Two cases still wait for the
drop: a group (multi-selection) drag ([its own path](#dragging-a-group-into-or-out-of-a-macro)), and a leave when the module is the macro's last ordinary member
(leaving would dissolve the macro). Crossing back and forth any number of times is still ONE undo step
back to the press state: the drag keeps the macros as they were at press (`macrosBeforeLiveDrag_`) and
passes them as `macrosBeforeOverride` to `AppUndoManager::recordGraphAndMacroChange`, next to the
mousedown graph capture described below.

Other live-drag rules: `hasMacroDragCandidate()` is also true while the module sits somewhere other
than at press, and `getMacroDragLiveOwnerId()` names the macro it was moved into, whose hull stays
emphasised until the drop. If the drag stops being a reparent drag mid-gesture (Cmd released with the
drag-without-Cmd preference off), `revertLiveMembership` puts the crossing back. A drag cancelled before
the drop still records its change (`recordUnfinishedLiveMembershipChange`). On drop, the joined macro
makes room for its neighbours at the module's final spot, every grower the crossings deferred in one
`makeRoomForAll` pass, and the module flashes only if no crossing slide is still running. The drop splices nothing
(the crossing already did), so it takes no cable snapshot to diff: a whole-canvas cable pass costs about 18 ms on the
Load test project.

### Macro borders glide

A macro's border glides to its new bounds instead of snapping (220 ms, `easeOutCubic`). `MacroHullGlide`
(`Source/UI/Graph/MacroHullGlide/`) is pure state; `GraphEditor::paintedMacroHullBounds` applies it on top
of `macroHullTargetBounds` (the former body of `paintedMacroHullBounds`), so the dashed outline, the port
strips, the chip and buttons and the docked port widgets all glide together, the driver re-docking the port
widgets each frame. It is armed at a live membership change, at a candidate change, and when a drag ends
and the frozen border is released. Each edge is an offset from the live border, so a border that keeps
moving still lands on it.

**One undo step, and it must reuse the mousedown-time graph capture.**
`GraphEditor::finalizeMacroMembershipDrag` is modelled on `finalizeMacroCardDrag`: one lambda runs the
ordinary `finalizeModuleDrag`, then the leave (if any), then the join (if any), and the whole lambda
goes to ONE `recordGraphAndMacroChange` call. `addSelectionToMacro`/`removeSelectionFromMacro` both take a
trailing `recordUndo = true` parameter for this — `recordUndo=false` skips their own
`recordGraphAndMacroChange` and runs the mutation directly, so the outer finalize owns the one
transaction.

The graph "before" half of that transaction is deliberately NOT `recordGraphAndMacroChange`'s own
default fresh `graphToJSON()` capture: it is whatever `ModuleComponent::mouseDown`'s
`beginGesture()` stashed, handed back via `AppUndoManager::takeCapturedGraphBeforeState()` and
passed as the `graphBeforeOverride` parameter. **This is load-bearing.**
`ModuleComponent::moved()` fires on EVERY position change, including every live `mouseDrag` tick, and
unconditionally writes the module's current, mid-drag, unsnapped position into its graph node's
properties right then — not only once at finalize. By the time `finalizeMacroMembershipDrag` runs, a
fresh capture would already see that contaminated mid-drag position as "before", and the combined undo
would land the module wherever the live drag last released it rather than at its true pre-drag
position. Consuming the mousedown-time capture is what every ordinary body drag already relies on via
the plain `beginGesture()`/`endGesture()` pair. `ModuleComponent::mouseUp` must
NOT also call `endGesture()` on the reparent path — that would push a SECOND,
position-only undo step from the same capture — and it does not need to discard it either, since
`finalizeMacroMembershipDrag` consumes it via `takeCapturedGraphBeforeState()`, which clears it as a
side effect.

**Transfer ordering.** In a transfer the leave runs first and the join second, and neither computes a
port-crossing plan ahead of time: each `addSelectionToMacro`/`removeSelectionFromMacro` call builds
its own plan when it runs, from the graph as it is THEN. A's plan is computed off the pre-remove
graph; B's is computed off the post-remove graph, in which A's splice has already rewired the cables
between the moved module and A's members through port nodes. Planning both against the pre-gesture
graph would give B a plan describing cables A's splice has since replaced, producing orphan or
duplicate ports. Macro ids are stable, and `removeSelectionFromMacro` may dissolve A outright (the
module was its last ordinary member); the join looks B up by id inside its own call, so it still
lands. One undo removes both ports and both membership changes.

A crossing drag reuses the incremental membership path wholesale
([Incremental port splicing](#incremental-port-splicing-on-a-membership-change)), so it gets exactly
the same auto-port creation and splice-out-when-interior behaviour as the menu-driven add and remove,
with no new port logic of its own.

## Grouping rules

Right-click "Create Macro from N Modules" (the canvas menu and a module's own menu), Cmd+G and "Add
Selection to Macro" all read the selection the same way, through `macro_units::resolveUnits`
(`Source/UI/Graph/MacroGroupController/MacroSelectionUnits.h`). The selection resolves into **units**:

- a **whole macro**: every module in it, nested ones included, is selected. The outermost such macro
  is the unit, so selecting a parent's card is one unit, not one per level. Port nodes never decide
  wholeness (they are jacks on the hull, not modules a marquee picks up); `selectMacro` does select
  them, and they travel with their macro;
- a **loose node**: anything else, tagged with the macro that directly contains it, or top level.

Each unit has a **container**: the macro that directly contains it (for a whole macro, its parent).
`MacroGroupController::groupSelectionIntoMacro` groups when there are **at least two units that share
one container**, and the new macro's `parentId` is that container. The new card is closed and the modules fold into it with motion, like a collapse ([Macro fold](../layout/animation.md#macro-fold)). So one rule covers every case:

- two loose modules at top level: a top-level macro, as always;
- two whole macros, or a whole macro and a loose module beside it: a parent macro around them (the
  macros become its children, the loose modules its direct members);
- two loose modules inside an open macro: a macro nested in that macro.

A selected port node whose macro is not whole is dropped, never grouped. Loose nodes leave their
container's `members` as they join the new macro, because a uuid is a direct member of exactly one
macro (`MacroSet::fromVar` rejects a save where one is claimed twice). The auto-port crossing plan runs
over the new macro's whole inside set (each child's modules and ports too), so a cable leaving a
child's outlet port gets a port on the new macro as well. The whole change is one undo step, and the
new macro is selected, collapsed, with its card at the units' top-left.

**Refusals** show a status message and change nothing: fewer than two units ("Select at least two
modules or macros to group into a macro."), or units in different containers ("Can't group: the
selection spans different macros. ..."). A selection that reaches into a closed card can only select
the whole card, so a refusal never depends on what is hidden.

**Add Selection to Macro** uses the same units against the target macro: a loose module beside the
macro (in the macro's own container) joins it directly, a whole macro beside it nests under it, and
anything already inside the target is skipped. A module in no macro is accepted at any depth, because
the Cmd-drag finalize and a library drop hand over a module they have just taken out of (or never put
in) a macro. Anything at another level refuses the whole add.

"Make Channel" does **not** nest: a chain with a module already in a macro still refuses. A channel's
strip feeds Master directly and that edge must never be a port, so a channel macro inside another
macro would force exactly that port on the outer one.

### Cmd+G

Cmd+G (`MacroGroupController::groupOrToggleSelectionMacros`) picks one verb from the units:

| Selection | Cmd+G |
|---|---|
| Only whole macros (one or several) | Toggles them collapsed/expanded, as always |
| Two or more units under one container | Groups them (the rules above) |
| A single module in no macro | Grouping refuses with its status message |
| Anything else (a single module inside an open macro, or units spread across containers) | Toggles the touched macros; modules outside a macro are left alone, with a status message |

Two changes from the flat model: two loose modules inside an open macro now **group** (they used to
collapse the macro), and a whole macro plus a loose module beside it now **nests** (it used to toggle
the macro). To collapse an open macro with Cmd+G, select it whole (its chip, or every module in it);
Cmd+Alt+G still always toggles.

### Fold and Pack Macros (Cmd+Ctrl+G)

"Fold and Pack Macros" (`MacroGroupController::foldAndPackSelectionMacros`, default Cmd+Ctrl+G on macOS and
Ctrl+Alt+Shift+G elsewhere, where Cmd and Ctrl are the same key; Edit menu, next to Collapse / Expand Macro; rebindable
in the Keyboard Shortcuts list) acts on every macro the selection touches (Cmd+A selects them all; Shift-click a folded card or an open macro's name chip adds or removes one macro, and a marquee across folded cards selects them, see [selection](../layout/selection.md)):

- **Any of them open:** every open one folds with the usual [fold motion](../layout/animation.md#macro-fold). With the
  preference **Collapsing also packs macros together** on (Preferences > Graph, on by default, key
  `packMacrosOnCollapse`), the folded cards then sit in a grid: rows of up to four, 24 px apart, in the order the cards
  stood (top to bottom, then left to right), starting at the top-left corner of the first of them
  (`macro_pack::packedPositions`, `MacroPackLayout.h`, a pure function). Loose modules and everything else stay put and
  the space left behind closes up when the second preference, **Packing also tidies the rest of the canvas** (on by
  default, key `tidyCanvasOnPack`, only applies while packing is on), runs the existing Auto Arrange
  (`GraphEditor::autoArrange(false)`, the toolbar's `computeHierarchicalArrange`) over the whole canvas right after the
  pack, in the same undo step and glide; turn it off and loose modules and everything else stay put, leaving the space
  empty. A nested macro is folded but not moved: its parent holds it. A card that was
  already folded joins the grid.
- **Preference off:** only the folds, in place. Macros keep their places: opening a stack of folded macros slides
  each one aside only where an open border grows into it, and folding them again brings every one home, whatever
  order they opened and fold in (a fold or an open is not a move by the user, see
  [Shrinking](../layout/layout.md#making-room-when-something-grows)).
- **All of them already folded:** they all expand where their cards sit, making room for neighbours as an expand
  always does. Nothing is unpacked, and expanding one packed card later opens it where its card sits.

The folds, the packing moves (`moveUnitBy`, the mover make-room uses) and the undo record are one step: Cmd+Z puts
every module and every fold state back. The model is final at once, so the folds fly straight to the packed card
positions and a card that was already folded glides there (160 ms): no card jumps. The plain Collapse / Expand Macro
command never packs.

## Nested macros

A macro can sit inside another (`Macro::parentId`); [grouping](#grouping-rules) creates one. The
editing commands below handle nesting. A patch with no nesting behaves exactly as before.

- **Ungroup on a parent** splices out only the parent's own port nodes, then promotes its direct
  members and its child macros one level up (to the grandparent, or top level). The child keeps its own
  ports and members. Selecting a whole parent (every nested module) ungroups only the parent; selecting
  just a child's module ungroups the child, whose members then move into the parent. Everything the
  ungrouped macro held is re-selected.
- **Delete Macro and Members** on a track's channel macro deletes the track too, after a confirmation: see
  [tracks](../timeline/tracks.md#row-context-menu).
- **Delete Macro and Members** on a parent deletes every descendant macro and every nested module, as
  one undo step.
- **Collapse toggle** (Cmd+G and the menu): a selected module hidden inside a collapsed macro resolves to
  the outermost collapsed macro above it, so the toggle expands the card the user sees, not an inner
  macro they cannot. Collapsing a parent never changes its children's own collapsed flags: an open child folds into
  the parent's card first, and expanding the parent brings each child back open or folded as it was
  ([Macro fold](../layout/animation.md#macro-fold)). The toggle follows the same rule: when it folds a selection
  that touches a macro and macros nested in it, only the outermost ones fold, so the next toggle opens the whole
  nest with each inner macro open or folded as it was before. The flag lives on each macro (saved with the
  project), so nothing extra is remembered.
- **Nested folds share one duration:** a nest of N open levels folds or unfolds in the time of one flat macro
  (every level runs on a clock 1/N as long, `Timeline::scale`), not one macro's time per level.
- **Remove from Macro** moves a module up ONE level, into its macro's parent; from a top-level macro it
  leaves entirely, as before. A macro left with no direct members and no children dissolves.
- **Cmd drag** (see [the hull border section](#cmd-drag-across-a-hull-border)): the join candidate is the
  deepest expanded hull under the dragged module's centre, skipping the macro being left; each ancestor
  of that macro is tested against its border frozen at press (`macroHullBoundsExcluding` without one), so
  a parent's hull no longer follows the module (its live union would otherwise contain it forever) and
  the painted hull of every ancestor lets go of it once a leave is armed. Dragging a child's member into the parent's own space is a transfer (leave the
  child, join the parent); dragging it out of the parent as well leaves every level in one gesture;
  dragging a parent's member into a child's hull joins the child. The finalize walks the module up one
  level at a time, each step planning its own port splices, all in one undo step.
- **Auto-deleting a one-sided port** dissolves its macro only when it has no direct members and no children.

## Cable crawl and module flash (FRO41)

**A drag that actually crosses a hull (a real join, leave, or transfer — never a plain move) also
gets a short, time-bounded animation, started when the crossing is applied (live, mid-drag) or when
`finalizeMacroMembershipDrag` lands**: the module itself
gets a fading ring on top of its card (`GraphEditor::GraphContentComponent::paintOverChildren`), and
any cable that just changed which node it lands on — because the port splicing above auto-created or
removed a macro port for it — slides from its old anchor to its new one instead of jumping there.
Both are driven by `MacroCrossingAnimator` (`Source/UI/Graph/MacroCrossingAnimator/`), a small
collaborator matching the shape of `synth::ui::PanelSlide`: pure tween state, no `juce_animation`
dependency of its own, driven by an ordinary `synth::ui::AnimationDriver` GraphEditor owns
(`macroCrossingDriverAnim_`) exactly like `dropLandingAnim`/`modMatrixAnim`/`zoomSettleAnim` — see
[`docs/layout/animation.md`](../layout/animation.md) for that shared rule.

**The matching rule.** `armMacroCrossingAnimation` snapshots the visible-cable list immediately
before the membership mutation and again immediately after, then `MacroCrossingAnimator::arm()`
pairs a "vanished" cable from the first snapshot with an "appeared" cable from the second when they
share exactly one endpoint (same node id, channel, and side) while the OTHER endpoint's identity
changed. Both snapshots — and the matching itself — are restricted to cables touching the DRAGGED
module's own node id, deliberately: a port removal can also collapse a wholly-interior two-segment
path between two OTHER members (e.g. `A -> port -> F` becoming direct `A -> F` once `F` itself joins)
into one straight cable that never had a single well-defined "old anchor" — both of ITS endpoints
already sat where the new cable's endpoints are; only the bend at the port disappeared. Scoping to
the dragged module's own cables sidesteps that case rather than mismatching it.

**A cable dropped across a hull slides in from the drop point.** Releasing a cable (on a jack or a knob) that
crosses an expanded macro's boundary mints a port, and the new cables have no earlier self to match.
`endConnectionDrag` snapshots the visible cables before the mint and hands both snapshots plus the release point to
`armMacroPortSlide`, which calls `MacroCrossingAnimator::armSlideFrom`: every cable that is new and ends on a macro
port has that port-side end emerge from the release point and settle on the port (the other end stays put, there is
no module flash). A same-level drop mints no port and arms nothing. The driver is the same one, started by
`startMacroCrossingDriver`.

**`GraphEditor::buildVisibleCables()` stays a pure memo of live graph/component state** — the tween
never teaches it anything about macros. `MacroCrossingAnimator::applyTo()` runs as the very last step
of `buildVisibleCables()` (after `rebuildVisibleCables()` itself returns), offsetting a matched
cable's endpoints from their LIVE anchors by `(from - to) * (1 - progress)` rather than lerping between
fixed points, so a slide started mid-drag stays attached to the moving card; once the tween finishes, `applyTo()` is a no-op and the
memo's own freshly-computed anchor shows through unchanged, which is already the correct final
position.

**Test seams** (`GraphEditor::isMacroCrossingAnimLiveForTest`/`advanceMacroCrossingAnimForTest`/
`finishMacroCrossingAnimForTest`) drive the tween with no `VBlank` and no `Component` peer required,
the same way `settleZoomNowForTest()` stands in for `zoomSettleAnim`'s own driver —
`Tests/Macros/MacroContainer/MacroCrossingAnimationTests.cpp` drives the real Cmd-drag gesture, then
uses these to assert the animation armed on finalize, that a re-anchored cable's endpoint sits
strictly between its old and new anchor mid-tween, and that finishing lands it exactly on the new one
with the tween state cleared.

The only reduced-motion check in the codebase is `synth::ui::prefersReducedMotion()` (the operating
system's Reduce motion setting), which today only the popup windows obey
([Popup windows](../layout/animation.md#popup-windows)). This animation, like every other
`AnimationDriver` use outside them, is unconditional; honouring the setting here would gate
`armMacroCrossingAnimation`'s call into `macroCrossingDriverAnim_.start()` alongside every other
animator, not add a special case.

## Dragging without Cmd (the preference)

Preferences > graph behaviour has **"Drag modules into and out of macros without Cmd"**
(`"macroDragWithoutCmd"`, **on by default**; `GraphEditor::setMacroDragWithoutCmdEnabled`). With it on,
a plain drag of a single module joins, leaves, or transfers exactly like a Cmd-drag; Cmd still works
either way, and with the preference off only Cmd does.

`ModuleComponent::computeReparentArmed` is the one decision behind both the `mouseDown` latch and the
live re-derivation in `mouseDrag`. The preference adds two exclusions, both correctness rules:

- **Never a group drag.** A plain press on an already-selected module of a multi-selection keeps the
  whole group, and a latched `reparentArmed` would then reparent only the grabbed module in `mouseUp`
  and skip `finalizeSelectionDrag`, leaving the group's drag state armed and the other members
  unresolved. The preference arms reparent only when the selection is just the dragged module (Cmd
  cannot hit this: a Cmd press collapses the selection onto the module first), and `mouseDrag` keeps
  its `!isSelectionDragActive()` guard, so a group drag never reparents one member and always finalizes as a
  group (the group then joins or leaves as a whole on the drop, see below).
- **Never with Ctrl held (macOS).** A macOS Ctrl-drag is the insert-between gesture and stays that
  alone; the preference does not arm it. (On Windows and Linux Ctrl IS Cmd, so the platform matrix
  above applies unchanged.)

**Landing inside the hull.** A module that will join a hull is not blocked by it: `resolvePlacement` leaves the
join candidate's hull (and its ancestors') out of the placement blockers, so it lands where it was released, inside
the hull, instead of being pushed clear. A collapsed card is different: it is a solid obstacle and dropping on it
never joins. A library drag sets the join candidate BEFORE placing its ghost, for the same reason. A canvas card's
ghost is placed before the tick's live crossing (the crossing reads the card's bounds), so a tick that joins, leaves or
transfers places it again right after (`GraphDragDropController::replaceGhostAfterCrossing`, which moves the ghost only
and never re-samples the insert gap): the outline is never one frame behind the macros.
See [placement blockers](../layout/layout.md#making-room-when-something-grows).

**Why you may want to turn it off.** With a small macro the "excluding hull" a member is tested
against is tiny (for two members it is just the other member's footprint), so plainly rearranging a
member of a two-member macro can read as leaving it. Hold Cmd instead and turn the preference off if
that gets in the way.

## Dropping a library module into a macro

A module dragged from the library and dropped with its ghost's CENTRE over an expanded macro's hull
joins that macro (`GraphDragDropController::itemDropped`). No modifier is needed and the preference above is
ignored: that preference is about moving existing cards out of or between macros, and a library drop has no such
ambiguity. With nested macros the innermost open macro under the pointer wins; a collapsed macro is never a target
(its interior is hidden). Details:

- **Modules only.** Snippet and hosted-plugin payloads drop exactly as before and never join.
- **Hull tested at the ghost's centre** (`macroHullAt`, so the innermost expanded hull wins) — which is the
  cursor, since the ghost is centred on it. Dropping outside every hull is an ordinary drop.
- **Lands where it was dropped.** A joining card is NOT moved to the nearest free slot (an open hull is mostly
  member cards, so that slot was often far away, even off screen). The drag ghost sits at the snapped pointer spot
  and so does the card; the members it overlaps are pushed aside by `MacroGroupController::makeRoomFor` (inside the
  same undo record, gliding like any push) and the hull grows around it. Other drops keep the nearest-free-slot
  placement. If the landing spot is still off screen the view pans to it (an instant jump; there is no animated
  pan helper yet).
- **One undo step.** `GraphEditor::addModuleAtCanvasPosition` takes an optional macro id; with one it
  records through `recordGraphAndMacroChange` instead of `recordStructuralChange`, so node creation,
  its uuid, any smart connections and the membership (with its port splicing) are a single Cmd+Z.
- **Live highlight.** While a library drag hovers such a hull, `GraphEditor::setMacroDropCandidate`
  puts that macro in the same join-id emphasis a canvas drag uses; it clears on drag exit and drop.

## Dropping a macro into another, or out of its parent

A whole macro dragged across a border changes its parent the way a module does across a hull border
([Cmd drag across a hull border](#cmd-drag-across-a-hull-border)): released on an open macro it nests there (join),
dragged out past its parent's border it leaves the parent (leave), and dragged out of one onto another it moves across
(transfer). Both ways of dragging a macro do all three: a folded card dragged by its body, and an open macro dragged by
its name chip (or by its empty space, with the "move macro on hull drag" preference).

- **Where the drag point is.** The card's centre (folded card) or the pointer (name chip).
- **Leave.** `MacroGroupController::macroUnitDragTargets` arms a leave when the drag point is outside the parent's
  border. That border is the one frozen at the press (`beginMacroUnitDrag` freezes the hull of every ancestor), so the
  parent does not follow the macro as it is dragged away: the live hull is a union that includes the dragged child,
  and reading it would never let the child out. A parent with nothing else inside (no other member, no other child) is
  carried rather than left, as a module's sole-member hull is.
- **Join target.** The innermost open border under the drag point, from `macroNestTargetAt` (no leave) or a
  `deepestMacroAt` search that reads ancestors through their frozen borders (leave). A folded macro is never a target
  (its inside is hidden). Left out: the dragged macro itself and every macro inside it, so a macro can never be dropped
  into itself or its own descendant (`MacroSet::setParent` would refuse the cycle anyway), and its own parent, which
  is no change.
- **Live outline and frozen border.** While the drag arms a target, `updateMacroNestCandidate` hands the join target
  to `GraphEditor::setMacroDropCandidate` and keeps the leave target in `macroLeaveCandidate()`; both get the heavier
  outline a module drag's targets get. Every ancestor's painted border stays at its press size for the whole drag
  (`GraphEditor::macroHullTargetBounds` returns the frozen hull while `draggedMacroUnit()` is set) and glides to its
  new size on the drop ([Macro borders glide](#macro-borders-glide)). The candidates clear on drop, on a press that
  never moved, on Esc and in `cancelLiveDragGestures`.
- **Walking out of several levels.** A drop outside the grandparent too leaves both, one level at a time
  (`moveMacroOutOfParent`), until the macro reaches the container that holds the join target, or the top level. A drop
  in the grandparent's own space leaves only the parent.
- **Ports splice.** Each level the macro leaves runs the same plan a module leaving runs
  (`buildMacroPortCrossingPlanForRemovedMembers`, then `spliceMacroPorts` and `spliceOutMacroPort` for ports that
  now have nothing inside), with the macro's whole subtree as the leaving members: a cable from a member that stays to
  one inside the macro gets a port on the parent's border, and a port the macro no longer needs is spliced out. A join
  then calls `addSelectionToMacro(..., recordUndo=false)` per level, each step planning its own ports.
- **Where it lands.** The target's border (and its ancestors') is left out of the placement blockers
  (`placementBlockers(..., macroNestCandidate())`, in `finalizeMacroCardDrag` and `finalizeSelectionDrag`), so the
  card or the open macro lands where it was released, then `makeRoomFor` pushes what the macro covers. A parent the
  macro left gives back the room it took (`returnDisplacedNeighbours`).
- **One undo step.** The drop's own record (`finalizeMacroCardDrag`, or the chip `mouseUp`, both consuming the
  mousedown graph capture) runs `moveDraggedMacroToCandidate` after the positions are final. One Cmd+Z puts back the
  position, the parent and every port.
- **Esc.** Esc while a whole macro is dragged (`GraphEditor::cancelMacroUnitDrag`) puts the macro and everything that
  moved with it back, drops the candidates and the mousedown capture, and records nothing. A module drag has no Esc
  cancel.
- **Folding.** The nested macro is an ordinary child: folding the new parent flies it in as one box and opening it
  brings it back open or folded as it was ([Macro fold](../layout/animation.md#macro-fold)).
- A channel macro nests like any other, as it does with Cmd+G.
- **Several macros selected.** Pressing the card or chip of a macro that is selected together with other macros or
  modules keeps the selection (`MacroGroupController::selectMacroForDrag`), so the drag moves all of it, every folded
  card included, as one undo step. `beginMacroUnitDrag` arms no unit drag; the group's own drag
  ([below](#dragging-a-group-into-or-out-of-a-macro)) holds the borders, outlines the target and joins or leaves on
  the drop, which is `finalizeSelectionDrag`. Esc does not cancel it. A click that never moved selects just that macro.

Tests, through the real card and canvas mouse events: `Tests/Macros/MacroContainer/MacroDropIntoMacroTests.cpp`
(join), `MacroLeaveDragTests.cpp` (leave one and two levels, transfer, port splicing, Esc, the carried parent) and
`MacroDragMatrixTests.cpp`, the drag matrix: module, folded card and open chip, each made to join, leave, transfer and
stay, each one undo step, plus the multi-macro row (each unit dragged with a second macro, folded or open, selected:
both move by the same delta in one step). A membership gesture added for one of these units and missing on another
fails a row there.
The in-app checks are `Tools/ui-verify/scenarios/macro-leave-drag.yaml` and `multi-macro-drag.yaml`.

## Dragging a group into or out of a macro

**Several selected cards dragged together join, nest in or leave macros as one, on the drop, in one undo step**, the
way one card does. Two modules dropped on an open macro both join it; two macros (folded or open) both nest in it; a
mix does both; a group dragged out of its macro's border onto the empty canvas leaves it. One Cmd+Z puts everything
back. **No key is held:** a plain drag of a group joins or leaves on the drop, whatever Cmd and the "Drag modules into
and out of macros without Cmd" preference say (`finalizeSelectionDrag` and `applyGroupDrop` read neither); Cmd and
the preference decide only a single module's drag ([Dragging without Cmd](#dragging-without-cmd-the-preference)).

- **Units.** At press (`GraphEditor::beginSelectionDrag`, more than one card moving) `MacroGroupController::
  beginGroupDrag` resolves the moving nodes into units the way grouping does (`macro_units::unitsFor`: a whole macro,
  or a loose module, each with the macro that directly holds it). A macro's own card or chip drag with only it
  selected is a unit drag instead (`beginMacroUnitDrag` ends the group drag).
- **Held borders.** The macro each unit sits in, and its ancestors, are live unions that would follow the group, so
  their borders are held at press (`groupDragHeldHull`, painted through `macroHullTargetBounds`) until the drop, which
  glides them to their new bounds.
- **The anchor and the target.** Every pointer tick aims from the grabbed unit: the pressed module's centre
  (`dragSelectionBy` with an initiator), the pressed folded card's centre (`dragMacroCardBy`) or the chip pointer.
  `groupDropTargetAt` is the deepest open border under it, never a dragged macro or a macro inside one (no cycles), with
  the held border for the group's own macros. The target is outlined with the join stroke when a unit would move into
  it, and each macro a unit would walk out of with the leave stroke, so what the drag shows is what the drop does. A
  keyboard nudge never aims, so it changes no membership.
- **The drop** (`applyGroupDrop`, inside the selection drag's own undo record, after the rigid-body placement, which
  treats the target as room to land in): each macro unit takes `moveMacroInto` (the unit drag's walk, out level by
  level then down), each module walks out of every macro not on the target's chain (`removeSelectionFromMacro`), or
  steps down out of its own macro's member list as a single drag does, and the modules then join the target in one
  `addSelectionToMacro`, so a cable between two of them gets no port. Room is made (`makeRoomFor`) only once the whole
  group is in: made per unit, the border one unit just grew would push the group's other units, still outside, off the
  spot the placement gave them, and away from the landing ghost.

Tests: `Tests/Macros/MacroContainer/MacroGroupDropTests.cpp`: every drag kind (single module, single folded card,
single open macro, two modules, two macros, a module and a macro) dropped on an open macro ends inside it, outlined
before the release, one undo step; a group dragged out leaves; a group never drops into a macro it carries; for every
kind and a plain group move the ghost shown before the release is where the cards land (the
[landing ghost](../layout/selection.md#group-drag-resolves-as-one-rigid-body)). In-app:
`Tools/ui-verify/scenarios/group-drop-into-macro.yaml`.

## The expanded hull's collapse button

`GraphEditor::macroCollapseButtonBounds()` is the ONE definition of the fold arrow's hit zone at the
RIGHT end of the same top-of-hull row `macroChipBounds()` occupies at the left end — the two together
read as one row-spanning control, chip on the left for drag and rename, button on the right for
collapse.

**Why it exists.** The collapsed card has always drawn a visible fold arrow
(`MacroCardComponent::getFoldButton`) precisely because the right-click "Expand" item alone
left nothing on the card that *looked* clickable. An EXPANDED macro had the same gap on the other side
of the toggle: its only routes back to collapsed were the right-click menu and an undocumented
double-click on the name chip (`GraphEditor::mouseDoubleClick`'s `macroChipAt` branch, which renames
rather than collapses), and the chip itself, while mouse-interactive, reads as a drag handle.

It is the card's own fold arrow chip (`synth::ui::paintCardFoldChip`, placed by `macro_card::foldChipIn`), at the
same distance from the corner, so folding turns one arrow in place instead of swapping two controls
([the header](../layout/macro-cards.md#the-header)). `macroCollapseButtonAt()` is the matching hit test, called from `GraphEditor::mouseDown`
**before** the chip check: the two rectangles never actually overlap (the chip is a short label plus a
fixed pad, comfortably clear of the hull's right edge for any real macro), but the button is still
checked first and returns immediately so it can never be shadowed by the chip's own drag gesture even
under a future geometry change. Both are empty, like `macroChipBounds()`, whenever
`macroHullBounds()` is — collapsed, unknown or unresolvable — so the button never appears on a
collapsed card, which has its own chevron, or for a macro with nothing to draw.

**The click goes through `setMacroCollapsed(macroId, true)`** — the exact same call
`buildMacroMenu`'s "Collapse" item and the collapsed card's own chevron both use, so there is only
ever one code path that can flip a macro's collapsed state, and it is one
`recordGraphAndMacroChange` undo step regardless of which affordance triggered it. The click does not
touch selection, matching the card's own chevron handler, so clicking it while other things are
selected leaves that selection alone.

## Testing a context menu headlessly

Every one of these gestures is tested through the real `mouseDown` entry point rather than by calling
the menu builder cold, because testing the layer beneath `mouseDown()` cannot catch a broken hit test
— and a direct-call test can hide a feature that is unreachable in the live app, which is exactly how
"Add Selection to Macro" shipped unreachable.

Driving a real right-click into `ModuleComponent::mouseDown()` calls
`juce::PopupMenu::showMenuAsync()`, which opens a genuine popup and, on a headless Linux CI runner,
segfaults inside `juce::PopupMenu::HelperClasses::MenuWindow::getParentArea` — surviving on macOS and
Windows is what makes this pass locally and fail only in CI. Both `ModuleComponent` and
`MacroCardComponent` therefore carry the same seam `TimelineTrackHeaderComponent` already uses for
its own non-headless picker: a `showContextMenuHook_` member, defaulting to the real
`showMenuAsync()` call, that the right-button branch calls instead of showing the menu directly, plus
a public `setShowContextMenuHookForTest()` a test uses to capture the menu the real gesture built
without ever opening it. That is strictly stronger than asserting against a second, separately-built
menu: the test inspects the exact menu object the click itself produced. A test also guards the wiring
itself, so a future revert to a direct `showMenuAsync()` call fails there first rather than only as an
unexplained Linux-only segfault.

The drag gestures (join, leave, transfer, the preference, the library drop) are tested the same way:
through real `mouseDown`/`mouseDrag`/`mouseUp` (and `itemDragEnter`/`itemDragMove`/`itemDropped`) in
`Tests/Macros/MacroContainer/MacroDragMembershipTests.cpp` and `MacroDragTransferTests.cpp`, sharing
their synthesised-event helpers in `MacroDragTestHelpers.h`.

## Related

- [`docs/macros/macros.md`](macros.md) — the macro model.
- [`docs/macros/ports.md`](ports.md) — the port model and the hull's own bounds rules.
- [`docs/macros/auto-ports.md`](auto-ports.md) — the crossing-plan machinery these paths reuse.
- [`docs/macros/configure-io.md`](configure-io.md) — the Configure I/O dialog this menu opens.
- [`docs/layout/selection.md`](../layout/selection.md) — selection and group drag.
- [`docs/control/shortcuts.md#graph`](../control/shortcuts.md#graph) — `Cmd+G` and the modifier conventions.

## Macro jacks that are no longer needed

Remove from Macro, Add to Macro (a jack whose two sides are now both inside), Ungroup (of an open macro) and
disconnecting a cable (a jack left with nothing outside) splice port jacks out, and sometimes in. A leaving jack is pictured
and shrinks away like any removed card, its cables retract into their source or run together into the cable that
replaces them, new jacks and cables grow, and the border and the pushed neighbours glide
(`macro_port_motion::run`, `Source/UI/Graph/MacroGroupController/MacroPortMotion.h`). The graph changes at once and
the ghosts take no mouse.

Dragging a module (or a child macro) out keeps the drag's own cable and border motion, and the unused jacks shrink away
(`macro_port_motion::ghostLeaving`). Deleting a module that leaves a jack with no cable shrinks the jack away with it,
and its cables retract (`GraphEditor::noteCardExits`). A disconnect does not know which jacks will go, so every jack is
a candidate and the survivors leave no ghost (`macro_port_motion::runCut`). A Mod Matrix row
delete and a modulation removed inside an outer undo step (one with an amount lane) take the same path. Ungrouping a closed macro unfolds out of its
card instead, and its modules' cables draw out as the modules land; open macros ungrouped with it still shrink their jacks
away (`macro_port_motion::runBesideUnfold`).

Cmd+Z and redo get the same from the ordinary history-step motion. Animations Off and
Reduce Motion behave as for any removed card; a project load draws no ghost.
