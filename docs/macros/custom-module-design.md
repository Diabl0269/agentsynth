# Custom module design: a folded macro with a face

Data and card built. A **custom module** is a macro whose folded card shows a **face**: a card layout the
user designs, whose controls point at parameters of the modules inside. There is no new node type and no
new library kind: any macro may get a face, a faced macro saves and pastes like any macro, and the sound
comes from its ordinary member modules. This doc records the decisions (the founder's round-2 picks
are in [Choices](#choices)), the data model, the face validator and the risks. Built so far: the face
on the macro record, its save and load, undo, pruning, the snippet and clipboard remap and the
validator (`Source/MacroFace.*`, `Source/MacroFaceSnippet.*`, `MacroSet`,
`MacroGroupController::setMacroFace`), the faced card and its editor (below), and the AI path
([AI authoring](#ai-authoring)).

Background: [macros.md](macros.md) (the macro model and its deliberate limits),
[module-card-layout.md](../layout/module-card-layout.md) (the `CardLayout` v2 model, `CardBody` and the
on-card editor this reuses), [snippets-clipboard.md](../layout/snippets-clipboard.md) (snippet capture and
the id remap), [modulation.md](../modules/modulation.md#the-poly-toggle) (the Poly toggle's voice graph).

---

## Decisions

- **A custom module is a folded macro with a face; nothing else.** Why not a container node is settled
  in [macros.md](macros.md#macro-ports-are-proxy-nodes-on-a-flat-graph): fixed channel counts, uuid
  addressing and one latency domain. The face is presentation only, like the macro's name and colour.
- **The face lives on the macro record, not on a node.** A macro has no node to carry a `cardLayout`
  property, and the face must travel with the macro through project save, snippets and the clipboard,
  which already carry the macro record.
- **The face reuses `CardLayout` v2.** Every `ParamItem` on a face sets `node` (reserved in v2 for this)
  to the member that owns the parameter. The reader, writer, widget fallbacks, free positions, ranges,
  labels and sections are the existing ones.
- **Lifting two deliberate limits.** This work lifts "a macro is not a saveable library item" (a faced
  macro is saved as a snippet) and "no macro-level parameter exposure" (the face exposes member
  parameters). `MacroControlModule` stays a modulation knob bank: on a face it is just another member
  whose `macroN` knobs the user can place and rename ("your own knobs").
- **Undo.** Every face write goes through `AppUndoManager::recordGraphAndMacroChange`, one step per
  write, with the same rules as the on-card editor: a drop, a settled nudge, a panel field, an add or
  remove, a width switch; Cancel restores the opening face as one more step when it differs; a write
  that changes nothing records nothing. Cmd+Z while the editor is open re-syncs the overlay to the
  restored face. No new undo action type.
- **Copy, paste and snippet insert keep face controls on the right modules.** In a snippet or clipboard
  payload, `node` is written as the snippet node id through the same `idForUuid` map `members` and
  `ports` use (`SnippetManager.cpp`), renumbered through the same `idMap` on insert, and resolved to the
  copy's fresh uuid in the same loop that resolves members (`uuidForSnippetId`). An item whose node did
  not survive (not captured, failed to create) is dropped, exactly like a port whose node vanished. A
  macro is only captured when fully contained, so a partial selection carries no face.
- **Membership changes prune the face (built).** Removing a member (delete, take out, ungroup of a
  nested child into the parent is fine since descendants still count) drops that member's items in the
  same undo step. Ungrouping the macro itself drops the face. Membership changes take many paths, so
  `MacroSet::pruneFaces` runs where the final membership is known: after every recorded macro
  mutation (`AppUndoManager`), in `retainOnly` and at the end of `fromVar`.
- **Hosted plugins.** A face may show built-in module parameters only in the first version; a hosted
  plugin member's controls are listed in Add control as unavailable. Plugin parameter ids are not stable
  across plugin versions and their parameter sets are unknown to the validator.

---

## Data model (built)

```text
Macro
  ... existing fields (id, name, colour, collapsed, parentId, bounds, members, ports)
  face : MacroFace | absent          // absent = today's folded card
MacroFace
  width  : 1 | 1.5 | 2 | 2.5         // card columns: 280, 420, 560 or 700 px (Q2 D, round 2)
  layout : CardLayout                // v2 (an emptied face is written as v1 with no slots and reads back empty)
  header : MacroFaceHeader           // icon, title size, between the ports; written only when changed
```

The width step lives on the face (`MacroFace::widthStep`, saved shape unchanged). Built-in module cards now
store theirs in `CardLayout::widthStep`, and both use the one step set, px mapping and snap rules in
`Source/Modules/CardWidthSteps.h` ([card-width-steps.md](../layout/card-width-steps.md)); Edit Layout drags
both by the same edge.

Rules on `layout` when it is a face:

- Every `ParamItem.node` is set: in a project, the uuid of a **descendant** member
  (`MacroSet::descendantMembers`) that is not a port node (`memberIsPort`); in a snippet or clipboard
  payload, that member's snippet node id.
- `hidden` is always empty and there is no **More** row. A face is "listed = shown": the v2 rule "absent
  = More" would put every parameter of every member (hundreds) in More. A parameter not on the face
  keeps its value, automation, MIDI Learn and modulation inside the macro.
- An item's `when` condition names a parameter of the item's own node. A section's `visibleWhen` cannot
  name its node yet, so a face refuses one; `Condition` gains an optional `node` when the editor needs it.
- `ViewItem` gains an optional `node` the same way. Views on a face (an ADSR's envelope, a filter
  response) are a later step; the first version accepts param items only.
- `basedOn` is unused.

JSON: `"face": { "width": 1.5, "layout": { "version": 2, "sections": [ ... ] } }` inside the
macro's entry in the project's `"macros"` list and in a snippet's `macros` array. Written only when
set, so every faceless macro saves byte-identical. An older build ignores the key, loads the macro as a
plain macro, and drops the face if it saves the project again (stated in the release note, nothing to
guard: `MacroSet::fromVar` must keep ignoring unknown keys, which a test pins). A malformed face drops
only the face: the macro, its ports and the rest of the load are kept.

---

## The face validator (built)

`validateMacroFace(face, faceNodes, paramsOf)` (`Source/MacroFace.h`) runs on every untrusted path: a snippet file insert, an imported
module file, and the AI path. It never relaxes `validatePatch`; it is a separate gate for a separate key.

- The layout parses with the existing v2 reader (version, known widget/view/presentation names, number
  ranges), and `width` is one of the four steps. No `hidden`, `basedOn`, view items or section conditions.
- Bounds: at most 16 sections and 96 items; labels and section titles at most 40 characters; section
  ids at most 32. Free positions keep the reader's 0..4000 bound.
- Every `node` names a member of this macro (or a descendant) that is a built-in module and not a port
  node; every `paramId` (and an XY pad's `yParamId`, and an item condition's `param`) exists on that
  node's module (`macroFaceParamsInGraph`).
- A failure on a file drops the face only (the modules and macro still load; the user is told "The
  module's face could not be read, so it shows as a plain macro"). A failure on the AI path refuses the
  whole request, so the generation side retries.

---

## Rendering and editing

- **The faced card (built).** `MacroCardComponent` draws the face instead of its preview boxes when `face` is
  set and the macro is collapsed. Jacks move from the side strips to module-card jack rows at the top
  (inputs left, outputs right, body below every jack, `getContentTopY`'s rule), so a single-width face
  keeps three knobs per row (Q3 A). Its height is measured from the layout, as
  module cards are, and makes room through the existing macro make-room path. How it is built:
  [macro-cards.md](../layout/macro-cards.md#a-folded-macro-with-a-face).
- **`CardBody` needs a parameter source (built).** Each `CardBodyItem` carries its own processor and node
  (`module`, `node`), so conditions, dim rules, the per-widget extras and every per-control call follow the item,
  not one module. `CardBodyPlan::forFace(layout, resolver)` resolves each item's `(node, paramId)` to a member's
  processor and parameter (an unresolved item is dropped; a face item is keyed by member and id, since two
  members can both have "cutoff") and `CardBody` has a constructor for it. What the body asks of its
  component is the `CardBodyHost` interface: `ModuleCardBodyHost` answers for a module card, the macro card
  will be the other host. Knob-bound CV jacks do not exist on a face (its jacks are the macro's ports).
- **Cable dropped on a face knob.** Recommended: it creates an inlet port wired to that parameter's
  CV input through the existing auto-port path ([auto-ports.md](auto-ports.md)); a parameter with no CV
  input refuses the drop (**pending founder pick**; not on the board, small).
- **Editor (built).** "Edit Layout..." on a folded macro's menu opens the on-card editor
  (`CardLayoutOnCardEditor`, the one module cards use) over the card, with `MacroFaceLayoutSource` as its
  `OnCardLayoutSource`; the card answers as an `OnCardSurface`. Differences from a module card: the edit bar has
  Cancel and Done only (a face belongs to one macro); "+ Add control" lists every control of every member module,
  nested ones too, grouped by module and searchable by control or module name, then "+ New knob of your own" (pinned under the scrolling list, so it is always in view and is the last stop of the arrow keys),
  which puts the next unused Macros knob on the face (raising `macroCount`, or adding a Macros member first) as one
  undo step. Every control goes by its item key (member and parameter id, `CardItemKey.h`), so two members'
  "Waveform" stay two controls. Every write goes through `setMacroFace` with a face `validateMacroFace` accepts.
- **First open (built).** A suggested face (Q1 B): the Macros bank's shown knobs, then the members' main controls
  (those on their own cards, not in More), members in signal order with the ones that shape the others (LFO,
  ADSR, Envelope Follower) after them, one control each in turn, at most 12. A module's
  knobs and choices go before its switches (the LFO's Rate before Bipolar), and a control that trades places with
  another goes on with it as one place: the Rate in Hz, the Rate in note lengths and the Sync button in their caption,
  each with the condition the module's own card gives it. A Segmented control becomes a dropdown. Under
  its module's title a caption drops the module's name ("Type" under "Filter"). A knob's caption stands over its
  dial, as on a module's card; a dropdown's leads its box. The macro
  is not changed until something is edited: the suggestion is a transient `Macro::previewFace` that is never saved.
  The first edit writes the suggestion and the change as one step; Done with no edits writes the suggestion as one
  step; Cancel puts the macro back as it was, as one more step when it differs: the opening face (none for a macro
  that had none), the Macros knobs' names, polarity, curves and count, and no Macros module that "New knob" added.
- **Grouped by module (built).** The suggestion opens as columns: the macro's own knobs across the top, untitled, then
  one titled group a module, side by side with a hairline between them, on the card width that shows them so (1, 1.5 or
  2 card widths for one, two, or three and more modules). A macro of one module has no title. The **Rows | Columns**
  switch in the edit bar arranges the controls already on the face the other way, one module to a line, as one undo
  step; it never changes the width or brings a removed control back, is not there with one module, and lights neither
  side once a control was moved by hand; the lit side slides over as the controls glide. Which side is lit is read from the layout (`arrangementOf`), not stored. A
  saved face is never rearranged until the switch is pressed. In the saved layout each group is a `row` section with
  `"flow": "columns"` or `"lines"` (`CardRowFlow`; written only when set, ignored by older builds, which draw the
  groups packed in rows). `CardBodyFlow.cpp` lays them out: how many columns stand side by side follows the card's
  width (one at 280 px, two at 420, three from 560), and the cells of a column wrap.
- **The header (built).** Edit Layout's **Header** button opens a panel for the strip across the card's top:
  [The header](#the-header).
- **Moving a control on such a face (built).** It takes a place, not a spot: while it is dragged the others show the
  face with it there, and the release writes that. Left and Up move the focused control one place earlier, Right and
  Down one later, on into the next group at the end of its own. A titled group keeps its title when its last control
  leaves.
- **Width.** (Q2 D, round 2.) The width follows the controls: the face grows to the next step when a row
  needs room and shrinks when controls are removed, and the right edge drags between 1, 1.5, 2 and 2.5
  columns (Left/Right step it by key, 160 ms ease), shown live while it is held, the same Edit Layout behaviour every module card gets.
- **Poly.** Recommended (Q4 A, decided): the face footer shows one Poly pill when any
  member is poly-capable. State: on (all poly-capable members poly), off (none), mixed (some). A click
  sets the new value on the voice graph of every poly-capable member as one undo step (seed
  `PolyChainController` with all of them, unioning their voice graphs; the track question is asked once).
  The pill never toggles itself, as today.
- **Fold motion (built).** Folding a faced macro flies each member into the bounding box of its own controls on
  the face, or the card centre if it has none (`macro_preview::boxes` gains a face mode).

---

## The header

`MacroFaceHeader` (`Source/MacroFaceHeader.h`) is part of the face, so it saves, pastes, travels in a snippet and undoes
with it. A new card has no icon, a normal title and nothing between its ports; an older project opens with the same.

| Field | Choices | What it does |
| --- | --- | --- |
| `icon` | `none`, `wave`, `bolt`, `star` | A 14 px picture before the name, in the name's ink |
| `title` | `small`, `normal`, `large` | The name's size and with it the strip's height: 28, 32 or 42 px, the only thing that changes it |
| `between` | `empty`, `knobs`, `wave` | What stands between the port names |

JSON: `"header": { "icon": "wave", "title": "large", "between": "knobs" }` beside `width` and `layout`, each field only
when it is not the default. An unknown word reads as the default and never costs the macro its face.

- **My knobs.** The face's first Macros knobs, two at one card width and four from 1.5 up, are drawn between the port
  names instead of in their row. The saved layout does not change: `CardBodyItem::inBand` marks them, the rows skip them
  and `MacroCardFace.cpp` places them, so "Empty" puts them back where they were. In Edit Layout such a knob opens its
  panel but is not dragged.
- **Live wave.** The macro's first audio output, drawn by the `ScopeComponent` the module cards use. A macro with no
  audio output reserves no room for it, and the panel says why.
- **Room.** While something stands there the port names keep 72 px a side, the body starts under whichever is lower, the
  last jack or the band, and `faceCardHeight` measures the same from the plan alone.
- **The panel.** Icon, Title and Between ports are `CardSegmentedSwitch` rows, Colour opens the macro's own colour
  picker. Each pick is one undo step, written like any other edit of the open editor, so the card, its jacks and its
  cables glide (160 ms; at once under Reduce Motion). Cancel puts the header and the colour back too. Keys: Tab to Header,
  Return opens, Left and Right pick, Esc closes and returns the keyboard to the button.
- **One clock.** While a title-size change glides the card's height, the strip, the jacks and the header line are read
  from the height drawn now (`MacroCardComponent::titleStrip`), so nothing has a timer of its own to fall out of step.

---

## Library, saving and sharing

- **Saving.** (Q5 A, decided, built.) A faced macro is saved with the existing macro-menu "Save as Snippet..." (name prefilled
  from the macro when the selection is exactly one macro) as a `.agsnip`. Recommended (Q5 A, decided, built): it stays in the Snippets
  section, with a card glyph on rows whose snippet holds exactly one top-level faced macro and nothing
  else (`SnippetManager::isCustomModuleSnippet`); that row's drag ghost is the folded card's size (the standard card
  width by the macro card height), and it lands collapsed with its face, as one card where the outline showed
  (`GraphEditor::insertSnippetAt`; paste, duplicate and track presets keep the macro's own fold state). The row is
  spoken "Wobble Bass, custom module, snippet" and its tooltip lists the modules inside. The drag ghost is still the
  standard card size, not the faced card's. Alternatives: a patch
  preset (rejected on the board: a preset replaces the whole patch) or a separate "My modules" listing
  of the same files.
- **Copies are independent** (Q6 A, decided, built): no link from a placed copy back to the
  library file; the copy gets a fresh macro id and its face's controls resolve to the copy's own modules.
- **Non-parameter state.** (Q7 C, decided, built for audio.) Pack sounds are saved by name (pack id, never a raw
  path) and the user's own recordings are copied into the saved module when they choose ("Include recordings (3 files,
  12 MB)", on by default); left out, the card names them and offers "Find in sound browser". A saved module with
  recordings exports as a bundle (the description plus the copied audio, size-capped, names checked). Details:
  [sounds in a snippet](../layout/snippets-clipboard.md#sounds-in-a-snippet). Drawn state travels too (a filter's and
  an LFO's shapes, a Macros bank's curves and names, a macro jack's shape, a cable's curve); which module types keep
  their other state in a file is [a short allow-list](../layout/snippets-clipboard.md#non-parameter-state).
- **Ready-made cards.** The app ships a few custom modules of its own (`assets/ready-made-cards/*.agsnip`, embedded
  by `cmake/Assets.cmake`; `ReadyMadeCards`), listed under their own library section
  ([module library](../layout/module-library.md#ready-made-cards)). They are read only and insert through the same
  untrusted path as a saved one. A new card is made in the app (group, design the face, Save as Snippet), its file
  copied into that folder and added to the asset list; `ReadyMadeCardsTests` loads every one.
- **Sharing.** (Q8 A, decided, built.) Export... on a snippet row (every snippet row, since a snippet file is the same
  thing) and Import... on the Snippets header (also its right-click and menu-key menu) copy a `.agsnip` out of and into the snippets folder.
  Import runs the full untrusted insert path (`validatePatch` strict, then `validateMacroFace`, as an insert into a
  scratch graph) before the row appears: a file that is empty, over 2 MB, not JSON, truncated or hand-edited into
  something invalid is refused whole with a plain message and nothing is added; a bad face alone is cut from the stored
  copy and the user is told "The module's face could not be read, so it shows as a plain macro". A name already in the
  library is never overwritten: the import takes "Name 2". `SnippetManagerShare.cpp`.

---

## AI authoring

Q9 A, built: the AI can build a whole custom module, face included. As built, the request is the edit plan's
`"module"` key; its exact shape, bounds and gate are in [patch-format.md](../ai/patch-format.md#the-module-request).

- **No `"macros"` key from the model**, ever ([macros.md](macros.md#ai-authorability)). A new root key
  (working name `"module"`) is a request the app carries out: `{ name, members: [patch node ids],
  face: { width, rows: [ { title, items: [ { node, param, widget?, label? } ] } ] } }`.
- **Separately gated**, the timeline's two-door shape: `validatePatch` still refuses `"macros"`, and the
  new key gets its own validator (members are nodes this same patch creates; every `node`/`param` pair
  exists; the face bounds above). Refused requests go back through the existing retry.
- **Reduced face form.** The model sends titled rows of controls only: no positions, ranges,
  conditions or views. The app turns rows into grid sections and lays them out, so the model never
  authors geometry.
- **Applying.** After the patch phase creates the nodes, the app groups them with the existing grouping
  path (auto ports splice the crossing cables), collapses the macro and sets the face, all in the patch's
  one undo step. The plan card words it ("Adds a custom module with 6 modules and 4 controls on its
  face").
- **Measuring.** The schema grows; measure the pass rate with `Tools/AIPatchHarness` before and after,
  and advertise the key only on the request types that need it if it costs pass rate elsewhere. As built, neither
  schema offers it yet: the hosted server's is the backend's to change, and the local grammar stays as it was until a
  measured run shows the key costs nothing.
- **As built,** the members must be nodes the patch created (checked on the graph after the patch phase, so a merge's
  edit of a live node is refused), at least two of them; the grouping runs after the plan's new modules are placed,
  folds the macro at the members' top-left and does not make room for a tall face (the plan's modules were just placed
  beside what they connect to). Edit plans have no automatic retry: a refused request shows its reason on the card.

---

## Choices

The founder's picks on the Custom Module Design board (round 2, 2026-10-18).

| # | Choice | Pick |
|---|---|---|
| Q1 | How a new face starts | B: a suggested face you trim (your own knobs first, then each module's main controls, up to about 12); the macro looks unchanged until Edit Layout, Done; Cancel reverts |
| Q2 | Face width | D: width follows the controls, drag the edge between 1, 1.5, 2 and 2.5 columns |
| Q3 | Jacks on a face | A: along the top like any module |
| Q4 | Poly with disagreeing members | A: one Poly switch on the face, which can show mixed |
| Q5 | Where a saved one lives | A: Snippets, marked with a small card icon |
| Q6 | Linked copies | A: no, each copy is independent |
| Q7 | Sampler recordings | C: pack sounds by name, your recordings copied in when you choose |
| Q8 | Sharing | A: Export and Import a file |
| Q9 | AI | A: builds a whole custom module, face included |
| - | Cable dropped on a face knob | Auto-creates an inlet port (recommended, not on the board) |
| - | Views on a face | A later step (recommended, not on the board) |

---

## Risks

- **`CardBody` generalisation** is the largest piece: it is written around one module (conditions, dim
  rules, the Poly pill, modulation rings, the size estimate). The per-item source and the `CardBodyHost`
  interface keep the single-module path byte-identical (the card-body goldens pin it).
- **Stale references.** Any membership change that forgets to prune leaves an item pointing at a node
  outside the macro. Mitigation: prune in `MacroSet` itself whenever members change, and have the reader
  drop items whose node is not a descendant (a test per membership path).
- **Older builds drop the face** on re-save. Acceptable; noted in the release note.
- **Lost extra state** in saved modules (a Channel Strip's sends and solo, a Drum Kit's pad table without
  recordings) can surprise users.
- **AI pass rate.** A larger schema can lower the pass rate of ordinary patches; measured, and the key
  can be offered only when asked for.
- **Face height.** A double-width face with many controls can be very tall; the make-room path handles
  it, but the suggested face caps at 12 controls.

---

## Tests

Built (the face data):

- `Tests/Macros/MacroFaceTests.cpp`: round trip through `MacroSet::toVar`/`fromVar`; a faceless set and a
  fixture project's macros save byte-identical; a malformed face drops only the face; an empty face round
  trips; membership changes, ports and `retainOnly` prune items, a nested child's member stays on the
  parent's face.
- `Tests/Macros/MacroFaceValidatorTests.cpp`: every refusal (unknown node, port or hosted node, unknown
  paramId, over-long text, too many items or sections, a view, a section condition, a bad width) and a
  valid face; `macroFaceParamsInGraph` on a real graph.
- `Tests/Project/SnippetManager/SnippetManagerMacroTests.cpp`: the face survives copy/paste and
  snippet insert with `node` remapped to the copies (twice, independently, and nested); a partial
  selection carries no face; hand-edited faces drop the bad item or the whole face, never the modules.
- `Tests/Macros/MacroGroupController/MacroGroupControllerTests.cpp`: one undo step per write, none for
  an unchanged write, and a member removal drops its items in the same step.

Built with the card: `Tests/Macros/MacroFaceCardTests.cpp` (the fixture's face validates; the face shows after a load
and nothing moves; measured height equals built height at width steps 1 and 2; a faceless macro keeps its strips and
size; jacks along the top and each cable end on its painted jack; a face knob turns the member's parameter and undo
restores it; a member delete and an ungroup; the fold boxes in face mode).

Built with the editor: `Tests/Macros/MacroFaceEditorTests.cpp` (the menu item; the suggestion writes nothing; one
step for the first edit, for Done and for Cancel; same-id members; the Add list and search; a new knob; a knob rename
and its undo; a member deleted or the macro expanded while open; Escape; the width handle), `MacroFaceSuggestionTests.cpp` (the groups and the
places for 1, 3 and 5 modules, one Rate with Sync on and off, the switch and its undo, a saved face untouched, the
columns at each width) and `MacroFaceMotionTests.cpp` (the edge drag with its neighbours, Escape, a control dragged and
moved by key).

Built with the AI path: `Tests/AI/ModuleRequestTests.cpp` (the request refused for every rule, a valid one read, the
card sentence), `Tests/AI/AIIntegrationService/AIIntegrationServiceProjectEditModuleTests.cpp` (the plan card, a
member the merge only edits, an unknown parameter, `"macros"` beside it, a host without custom modules, a host whose
grouping fails, and through the real host: modules grouped,
folded and faced in one undo step, redo, save and reopen).

## Accessibility

Every face control follows the card rules ([module-card-layout.md](../layout/module-card-layout.md#accessibility)),
with its owning module in the accessible description ("Wobble, knob, Macros knob 1"). The width switch is
one Tab stop (Left/Right), titled "Face width" with a tooltip. The Poly pill reads its mixed state ("Poly,
mixed, 2 of 3 modules", with the module names after it when there are three or fewer) and its tooltip names every
module it switches with its state and what a click does ("Poly: Oscillator on, Filter off. Click to switch both on";
a long list is cut to "and N more"). The card header's Edit button ("Edit Layout", a pencil) is the last Tab stop on
the face, opens the same Edit Layout as the menu item and is reached from the card by the Open Card Editor key
(E, rebindable; on a focused Macros knob the key opens [that controller's settings](../layout/macro-controller-settings.md)); the expand chevron's tooltip reads "Show the modules inside". Add control rows read "<name>, <module>,
N of M". The app's accessibility coverage check passes with no new exemption.

## Docs updates (when built)

`macros.md` (the two lifted limits), `macro-cards.md` (the faced card), `module-card-layout.md` (face
rules on `ParamItem.node`, `Condition.node`), `snippets-clipboard.md` (the face remap),
`../ai/patch-format.md` (the module request key), and this doc moves from design to "as built".
