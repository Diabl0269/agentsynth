# Module card layout — data-driven cards for built-in modules

Agent reference. The design for giving every built-in module a card drawn from layout data instead of
type-specific code: a hand-designed default per module type, a user override per instance or per
type, knob/fader/switch widgets, and room for a future user-built "custom module".

**Status:** model, store, override, `CardBody`, the new widgets, the right-click quick path and the
layout editor built; every card draws the automatic layout until the user changes it. Built: `CardLayout`
v2 and its reader/writer, the shared layout store with its `ModuleCardLayouts` root (the app owns one and
every card resolves its per-type default against it), the per-instance `cardLayout` node property with
its undo, the pure resolver with an empty code-default registry, `CardBody`, which builds and lays out
every built-in card's body from the resolved layout, with the folded More row, section header rows,
label overrides and the Threshold and Envelope views in its view registry, the `knobLarge`, `faderV`, `faderVLong`, `faderH`,
`segmented` and `stepper` widgets, Hide from card / Show on card / Show as fader / Show as knob on every
control's right-click menu, the **Edit Layout...** editor shared with the hosted plugin's picker,
conditions read live (dim, swap groups, conditional sections, code dim rules), the footer row with the
small toggle pill, `presentation: tab` sections drawn as one tab strip, and the code-default registry
split into one unit per module family ([What exists](#what-exists)). Everything else (spans, the default layouts themselves) is designed and
decided (see [Decisions](#decisions-2026-10-01)), not built. Nothing here describes
current behaviour unless it says "today" or "built".
Where the card is drawn today is [module-card.md](module-card.md); the hosted-plugin half of the
same idea, which is built, is [plugin-card-layout.md](../control/plugin-card-layout.md).

---

## Today

- Every built-in card's body is built by `CardBody` (`Source/UI/Graph/CardBody/`): one widget per
  parameter by JUCE type (choice → `ComboBox`, float/int → `CardKnobSlider`, bool → toggle), in
  declaration order. No module has a code default, so every card draws the **automatic layout**: all
  combos, then all toggles, then the Threshold view, then a 3-column knob grid, each group in
  declaration order, pixel for pixel the card that existed before `CardBody`. A stored layout (the
  node's `cardLayout` override, else the type's stored default) is honoured for order, grid columns,
  hiding, widget choice (where the widget suits the parameter), section titles (a header row) and
  label overrides (the caption), conditions and the footer row; spans are drawn only by a mode-row pill (Release Sound), not by knob cells. The user changes it from a
  control's right-click menu or the layout editor ([Editing a layout](#editing-a-layout)).
- Exceptions are hard-coded: skip rules for the ADSR curves/divisions/tempo-sync and the threshold
  parameter and the Wavetable's Table choice (`CardBodyPlan.cpp`'s `isEditedElsewhere`), the LFO
  custom-wave editor, the Sampler/Wavetable chrome, and fully bespoke bodies for MIDI Keyboard, Attenuverter, Parametric EQ and External MIDI. The Macros card is layout data. The Wavetable's
  tab strip is layout data (`tab` sections in its code default).
- Dual-mode modules show both modes' controls at once (LFO Hz and Sync Rate; Sample & Hold Rate with
  an external clock; Sampler grain knobs in Sample mode; Pitch Shifter semitones and Hz).
- `CardLayout` (`Source/Modules/CardLayout.h`): hosted-plugin cards use the flat version 1 slot list;
  built-in cards resolve a version 2 layout through `CardBody` ([What exists](#what-exists)).

---

## What exists

| Piece | Where |
|---|---|
| `CardLayout` v2 (sections, items, conditions, `hidden`, `basedOn`), `upgradeV1`, `usesV2Features` | `Source/Modules/CardLayout.{h,cpp}`, `CardLayoutJson.cpp` |
| Store with two roots: `PluginCardLayouts/` and `ModuleCardLayouts/<ModuleType>/` | `Source/Plugin/Hosting/CardLayoutStore.*` (shared), `Source/UI/Graph/CardBody/ModuleCardLayoutStore.*` |
| Instance override: node property `cardLayout`, get/set with one undo step | `Source/UI/Graph/CardBody/CardLayoutOverride.*` |
| Resolver (instance, type default, code default, automatic) and the empty `DefaultCardLayouts` registry | `Source/UI/Graph/CardBody/ModuleCardLayoutResolver.*`, `DefaultCardLayouts.*` |
| `CardBody`: builds, binds and lays out a card's body; the folded More row | `Source/UI/Graph/CardBody/CardBody.*`, `CardBodyLayout.cpp`, `CardBodyMoreRow.cpp`, `CardBodyMoreButton.h` |
| The plan (which widget per parameter, the skip rules, placement, More) and the run layouts | `CardBodyPlan.*`, `CardBodyGeometry.*`, `CardBodyLayoutWalk.h` |
| The view registry (`threshold`, and the ADSR's `envelope`) | `CardBodyViews.*` |
| Conditions read live: `when` (dim, swap groups), `visibleWhen`, code dim rules, the parameter listener | `CardBodyConditions.cpp` |
| The footer row (`CardSection::kFooterId`) and the small toggle pill | `CardBodyFooter.cpp`; `Source/UI/Graph/CardWidgets/CardTogglePill.h`, `AppLookAndFeel::paintTogglePill` |
| Tab groups (consecutive `tab` sections) and their strip, the selected tab | `CardBodyPlan.*` (`TabGroup`), `CardBodyLayout.cpp`, `CardBodyTabs.cpp` (the strip is a `CardSegmentedSwitch`) |
| One registration unit per module family, and the `cardlayout::` builders | `Source/UI/Graph/CardBody/DefaultLayouts/` |
| The size estimate for a card before it exists, measured from the plan | `CardBodyMeasure.*` (`GraphEditor::estimateModuleSize`) |
| The widgets: `CardFader`, `CardSegmentedSwitch`, `CardStepper`, and `CardControlGestures` (the gestures a knob and a fader share) | `Source/UI/Graph/CardWidgets/` |
| The right-click quick path (the explicit layout, the edits, the undoable write and rebuild, the menu items) | `CardLayoutQuickEdit.*`; the stale-card rebuild in `GraphEditorCanvas.cpp` (`CardBody::isStaleFor`) |
| The app's store, bound to the GraphEditor's cards; a default written or cleared rebuilds that type's cards | `ModuleCardLayoutBinding.*` (owned by `MainComponent`) |
| The layout list: the panel, its rows, its working model, and the two sources (built-in module, hosted plugin). Only a hosted plugin's "Edit Layout..." opens it now | `Source/UI/Graph/CardLayoutEditor/`; `ModuleComponentHostedPluginCard.cpp` opens it |
| The on-card editor ("Edit Layout...", the editor of every built-in card): the overlay, one outline per control (a grip on the movable ones), the edit bar (Preset, Apply to, Cancel, Done), the drag, drop and free placement, and its owner on the GraphEditor | `Source/UI/Graph/CardLayoutEditor/OnCard/` (`CardLayoutOnCardEditor*.cpp`, `CardLayoutOutline.*`, `CardLayoutEditBar.*`, `OnCardEditorOwner.*`) |
| The ADSR "Controls" switch: the pure Shared/Separate conversion of the stages group, and the strip switch that writes it | `CardBody/DefaultLayouts/AdsrTimeTempo.*`; `OnCard/CardLayoutOnCardEditorTimeTempo.cpp` |
| The swap of controls in place when a condition flips (Sync), and the alternative group that keeps the card's size | `CardBody/CardBodySwapMotion.*`; `CardBody/CardBodyLayout.cpp` (`layoutAltGroup`); `CardBody/CardBodyPlan.cpp` (`groupAlternatives`) |
| Apply to and Preset: the two menus, the scope every write follows, Save as (the shared name prompt), Reset | `OnCard/CardLayoutOnCardEditorScope.cpp`; `CardLayoutEditor/PresetNamePrompt.*`; the writes are `BuiltInCardLayoutSource` |
| "+ Add control": the strip under the card, the searchable panel and its rows, the click and the drag-out drop, and the pure list, search and layout edit behind them | `OnCard/CardLayoutOnCardEditorAdd.cpp`, `...AddDrop.cpp`, `CardLayoutAddPanel.*`, `CardLayoutAddRow.*`, `OnCardAddControlModel.*`, `findFreeSpot` in `OnCardLayoutMath.*` |
| The per-control panel (Show as, Size or Direction, Label, Range, Hide from card): its fields, how they open in a call-out and stay anchored to the control, and the pure edits and range rules behind them | `OnCard/CardLayoutControlPanel.*`, `CardLayoutOnCardEditorPanel.cpp`, `OnCardControlOptions.*` |
| Snapping to guides, the row model (`rowsOf`, `dropIntoRow`, `repackRow`), pushing a crowded neighbour aside and sending a pushed one home, as pure functions on rectangles | `OnCard/OnCardLayoutMath.*` |
| The "Drop to hide" area under the card during a drag, and the motion onto, into and out of it | `OnCard/CardLayoutHideZone.*`, `CardLayoutOnCardEditorHideDrag.cpp` |
| Which controls are outlined (read off the plan's real widget bounds), and the free positions written back | `OnCard/OnCardCells.*`; `CardBodyPlan::Section::cellTop` / `cellBottom` (set by every live layout pass) |
| A fader's modulation bar and drop outline beside the knob rings | `Source/UI/Graph/ModuleComponent/ModuleComponentModRings.cpp` |

As built: the card resolves its layout once, when it is built (instance override, then the type's
stored default, then code default, then automatic). `MainComponent` owns one `ModuleCardLayoutStore`
(the real `<settings>/ModuleCardLayouts`) and binds it to its GraphEditor with a
`ModuleCardLayoutBinding`, which hangs the store on the editor's property set (no `GraphEditor` member)
and listens to it: a default written or cleared bumps the store's in-memory revision for that type, and
`updateComponents` rebuilds every card built from an older revision (`CardBody::isStaleFor`, which never
reads the disk), each rebuilt card then making room for its new height. A card on an editor with no
binding (most tests) skips the per-type step. The size estimate for a card before it exists
(`CardBodyMeasure`) measures the type's code default (or the automatic layout) with its conditions read
at the fresh module's values, so it never sees a stored default: a type with one is placed at its
code-default height and re-flows once built. A stored layout is honoured only for the cards drawn from layout data; the bespoke ones (Parametric EQ, Attenuverter, macro ports) always build from the
automatic plan. The fold state of the More row is per card and not saved; a card opens folded.
A card builds its body once; when its node's `cardLayout` changes (a quick-path click, its undo or
redo), `GraphEditor::updateComponents` sees that the card was built from a different override and
rebuilds that card in place (same canvas order; the old card lets go of the processor first). Making
room is the quick path's own, inside its undo record; a restore takes positions from its snapshot.
A layout whose only content is one untitled grid section of Auto/Knob/Toggle/Choice items is still
stored in the v1 form (the writer's rule below); the resolver upgrades it on read.

Reader rules as built: a layout is either the flat v1 `slots` list or v2 `sections`, never both. Reading
v1 fills `slots` (the flat form is the implicit single untitled grid section) and `upgradeV1(layout,
allParamIds)` turns it into one section plus a `hidden` list of every parameter it did not name; call it
once, where the parameter list is known (the resolver does when handed one). Unknown keys are ignored,
a version above 2 is refused, and an out-of-range number (`columns`, `span`, `indexHint`) or an
unrecognised widget, view, presentation or effect name refuses the whole layout rather than quietly
changing it. `ParamItem` also carries the v1 `indexHint`, so a hosted plugin's rescue key survives.

---

## The layout model

`CardLayout` grows to version 2. It stays a plain value type in `Source/Modules/` with no UI or
plugin knowledge.

```text
CardLayout (v2)
  version  : 2
  basedOn  : string | null      // "<ModuleType>@<defaultRevision>" the user started from
  sections : Section[]
  hidden   : string[]           // paramIds the user hid; they render in the "More" row
Section
  id       : string             // stable within the layout ("pitch", "user-1")
  title    : string | null      // null = no header
  columns  : 1..6               // grid columns; a Double card doubles them
  presentation : grid | tab | row | lane  // consecutive "tab" sections render as one tab strip; consecutive "row" sections sit side by side; consecutive "lane" sections are one lane grid
  visibleWhen  : Condition | null
  smallKnobs   : bool           // a lane only: its knobs are small and stack in the whole band from the top (JSON key only when true; see [lane options](lane-options.md))
  items    : Item[]
Item = ParamItem | ViewItem
ParamItem
  paramId  : string
  node     : string | null      // a macro face only: the member that owns the parameter (see below)
  widget   : auto | knob | knobLarge | faderV | faderVLong | faderH | toggle | choice | segmented | stepper
  label    : string | null
  span     : 1..6               // grid cells taken
  when     : Condition | null   // dim or swap, never resize (see below)
  x, y     : 0..4000 | null     // free position of the item's cell, both or neither (see Rendering); `nudge`: [dx, dy] | null, lane items only, a pixel offset off the lane slot, whole numbers within 2000 per axis (JSON `"nudge": [dx, dy]`); the card cuts it so the cell stays on it
  min, max : number | null      // narrows a knob or fader, in the parameter's own units; both or neither, min < max
  underColumns : bool           // a lane item only: its cell sits under the lane's columns, centred on them (JSON key only when true; see [lane options](lane-options.md))
ViewItem
  view     : scope | response | spectrum | envelope | lfoShape | lfoCurve | waveform
           | wavetable | eqCurve | threshold | gainReduction | stepGrid | drumGrid
  open     : bool               // collapsible views: open by default or not
  x, y     : 0..4000 | null     // free position, as a param item's; the on-card editor writes it for every view of an edited group so it stays put
Condition
  param    : string             // a choice or bool parameter of the same module
  is       : string[]           // choice VALUE strings ("Granular"), or "true"/"false"
  effect   : show | dim         // show = swap in place of a sibling; dim = greyed out
```

**Hidden, not shown.** A layout lists what it *hides*, not what it shows. Every parameter that is
neither placed in a section nor listed in `hidden` is appended to an implicit, folded **More** row at
the bottom of the card; parameters in `hidden` also render there. So a parameter a later release adds
to a module appears on every user-customised card automatically, in a known place, rather than being
silently missing.

**Why.** The v1 rule "absent from the layout = hidden" is safe for hosted plugins, whose automatic
default is recomputed, but not for built-in modules whose saved layouts outlive a release. It also
made a hidden parameter unreachable for a new modulation cable, because the cable-drop target lives
on the widget.

**Conditions never change the card's height while a value is being dragged.** `effect: show` is only
allowed where the swapped widgets occupy the same cell (LFO Rate in Hz vs a note division), or where
the condition's parameter is a mode switch the user sets deliberately (Sampler Sample/Granular,
Pitch Shifter mode, Sample & Hold clock). `effect: dim` greys a control out and keeps its space
(Detune while Unison is 1, LFO Smooth unless the shape is S&H). Numeric conditions are not part of
the model; a dim rule over a number is expressed in the default layout's code, not in stored JSON.

**Why.** Card height drives canvas make-room ([layout.md](layout.md)); a card that grows while a
knob turns would shove its neighbours around under the cursor.

**Versioning.** Adding an optional key never bumps `version`; only a change of meaning does. The v2
reader keeps reading v1 (a v1 layout is one untitled grid section plus the v1 "absent = hidden" rule,
applied once on read and written back as v2). Hosted-plugin cards keep **writing** v1 unless a layout
uses a v2-only feature, so a project opened in an older build keeps its plugin cards. The writer picks
the version from `usesV2Features()`: one untitled grid section at the default width, holding only plain
parameters with the Auto, Knob, Toggle or Choice widget, and no `hidden`, view, condition, span, position,
range, `node` or `basedOn`, writes v1. Choice
conditions match value strings, not indices, so appending a choice value never breaks a layout.

**Section titles.** A code default's titles are plain English strings in code (the app has no string
table). A user layout stores a title only when the user renamed or added the section; `basedOn` lets
**Reset to default** and a later "update to the new default" diff against the default it started
from.

---

## Where a layout comes from

First hit wins, per node:

1. **Instance override**: a graph-node property `cardLayout` (JSON), stored and emitted like the
   custom card title `displayName`, not inside the module's extra state.
2. **Per-type user default**: `<settings>/ModuleCardLayouts/<ModuleType>/default.json`, presets as
   sibling `<name>.json` files, the same store shape as `PluginCardLayouts` (one generalised store
   class with two roots).
3. **Code default**: `DefaultCardLayouts.cpp` (UI side, keyed by `ModuleType`), one hand-designed
   layout per type, with a `defaultRevision` bumped whenever it changes.
4. **Automatic layout**: for a type with no code default, one grid section reproducing today's order
   (combos, toggles, knobs, in declaration order), so nothing regresses before a type is designed.

A layout saved on an older design is skipped: [a saved layout never hides a redesign](module-card.md#a-saved-layout-never-hides-a-redesign).

**Why a node property and not extra state.** A built-in module's extra state is the module's own
(`ModuleBase::getExtraState()`, overridden per type), and `applyExtraStateIfChanged` compares the
whole blob: a UI key inside it would make every layout undo re-apply the module's state, and the
Sampler and Wavetable reload their files from disk when that happens. A node property has no such
coupling, and the title property already round-trips through `graphToJSON`, `applyJSONToGraph`
and undo (`GraphEditorNodeActionsTests` pins a rename's undo). `applySnapshotPreservingNodes`
restores only position and uuid by name today, so the implementation checks that a node-preserving
undo restores `cardLayout` and adds it to that path if not. Hosted plugins keep their existing
extra-state key; nothing migrates.

A card's width is its content's width (per type, [module-card.md](module-card.md#width-buckets)) unless its layout
stores a width step (1, 1.5, 2 or 2.5 card columns), which Edit Layout sets by dragging the card's edge or by fitting it
to the controls: [card-width-steps.md](card-width-steps.md). Hiding parameters shortens a card, never narrows it.

---

## Rendering

A new collaborator class, `CardBody` (`Source/UI/Graph/CardBody/`), owns the widgets of a
layout-driven card: it resolves the layout, builds one widget per item, and lays them out with a
single `layout(bool apply)` function (the measure-and-apply rule from `layoutDefaultContent`).
`ModuleComponent`'s generic branch hands its body to `CardBody`; the bespoke branches are untouched.
Views are created through a small registry (`view id → factory`) so the existing scope, response,
envelope, LFO curve and threshold components plug in unchanged.

- **Host and parameter source.** A body asks its component for everything through `CardBodyHost` (`ModuleCardBodyHost` answers for a module card; a macro face supplies its own), and each `CardBodyItem` names the processor and node that own its parameter, which its conditions, dim rules and per-widget extras read; `CardBodyPlan::forFace` builds a plan from items that each name a member node.
- **Bindings do not change.** Every parameter keeps its attachment, MIDI Learn registration,
  modulation-amount gesture and knob-bound CV jack exactly as today; `CardBody` only decides which
  widget and where. Widgets are looked up by `paramId` (`CardBody::findWidget`, and a modulation
  target resolves its knob through its bound parameter), not by display-name component ID; the
  component ID stays the display name for the bespoke cards and tests that read it.
- **Free sections.** A section with an item that has `x`/`y` is placed by position, not in runs:
  each cell (caption and widget) sits at that offset from the content edge and the section's top,
  kept inside the content width, and the section is as tall as its lowest cell. Items without a
  position flow after the positioned ones, left to right in rows below them. `min`/`max` narrow the
  widget only (the parameter keeps its full range), applied after the slider's attachment so the range
  survives. Both ride the same measure-and-apply function, so the measured card size matches the card.
- **Hidden parameters stay whole.** They keep their value, stay in the patch `params` map, stay
  automatable, MIDI-learnable and model-authorable. A cable dragged over the folded More row opens
  it, so a hidden parameter can still take a new cable.
- **Heights are measured.** `GraphEditor::estimateModuleSize()` asks `CardBody` to measure the
  resolved layout instead of its hard-coded table, and
  `ModuleComponentTest.EstimatedModuleSizesMatchTheRealComponents` keeps pinning the two together.
- **Conditions (built).** A card listens only to the parameters its conditions read (a
  `juce::AudioProcessorParameter::Listener` per watched parameter; the callback, which may run on the
  audio thread, only triggers an `AsyncUpdater`), re-reads them on the message thread, and re-lays out
  only when a result changed. A `dim` keeps the cell and marks the control dimmed (painted greyed by the
  look-and-feel, still enabled, focusable and operable, with an "Inactive in this mode" description and
  tooltip hint); consecutive `show` items testing one parameter are one **swap group** in one cell (a
  member repeating a condition already in the group starts the next group, so the ADSR's four
  time/division pairs, all testing `tempoSync`, are four groups),
  laid out in the run of its tallest member, every member fitted to that cell at its own height, so a
  swap never moves anything and a swapped-out knob keeps its knob-bound jack (`CardBody::isSwappedOut`);
  a lone `show` item is a group of one whose cell stays empty while it is off. A swapped-out item is
  not hidden and never joins More. A section's `visibleWhen` may change the card's height, which then
  goes through `GraphEditor::handleModuleResized` (make room, give it back). Choice conditions match
  value strings, bool ones "true"/"false"; a condition on a parameter the module lacks, or on a number,
  never applies its effect. Inside the More row conditions are ignored, except dim.
- **Code dim rules (built).** A `DefaultCardLayouts` entry may carry `CardDimRule`s (`paramId`, the
  watched parameter ids, a predicate on the module) for numeric tests the JSON cannot express. A rule
  describes the module, not the layout, so it applies to every layout the card resolves (instance
  override, stored type default or code default; `ResolvedModuleCardLayout::dimRules`) whenever its
  parameter is on the card: a card the user has edited keeps them.
- **Joined jacks disable Pan and Width (built).** A `CardDimRule` with a `disabledHint` also disables its control
  (not draggable, no focus, still named, dimmed) and shows the hint as tooltip and description; the tooltip it had comes
  back with the control. `CardBodyPlan::forModule` adds two such rules to every split-block module (Oscillator,
  Wavetable, Filter, ...) while its Dual I/O is off and its one collapsed jack carries a single mono leg (a Filter, a
  VCA, a poly Oscillator or Wavetable): Pan ("Split the Left/Right jacks to pan") and the unison Width ("Split the
  Left/Right jacks to spread the voices"). A mono-mode Oscillator or Wavetable's collapsed jack owns both legs
  ([width on a single cable](../modules/oscillator-voice.md#width-on-a-single-cable)), so both stay live there.
  Effect modules keep their raw legs and are untouched. The state follows the `dualIO` and `poly` parameters and a
  loaded project. Tests: `JoinedJackDisable.*` in `Tests/UI/Graph/CardBody/DefaultLayouts/SourcesDefaultLayoutTests.cpp`.
- **Footer row (built).** A section with the reserved id `footer` is laid out last, under the card's
  chrome panels and above More, as one compact row (wrapping when full): toggles as the small pill,
  anything continuous as `faderH`, the rest as their own widget with an inline caption. On such a card
  `poly` joins the row unless the layout places or hides it. No picture toggle does: Show Scope is a chip in the card header ([header buttons](module-card.md#header-buttons)), the others are icons over their picture ([the Filter picture](filter-picture.md)). On a card with a footer, an open response or scope panel sits `kPanelGap` (6 px) below the controls above it, and the gap fades with the panel.
  Show on card never puts a control into the footer. Details in
  [module-card.md](module-card.md#the-footer-row).
- **Tab strips (built).** A run of consecutive `presentation: tab` sections (the footer never counts)
  is one **tab group**: one strip across the content width, `kRowHeight` tall with a `kTabStripGap`
  above it, then the selected tab's section after another `kTabStripGap`, laid out where the run's first section stands. Each tab is labelled
  with its section's title (its id when untitled) and draws no header row. The group takes its tallest
  tab's height whichever is selected, measured by the same walk, so a tab switch never resizes the card;
  the other tabs' widgets are hidden (`CardBodyPlan::isOnCard` is false for them), keep their bounds,
  take no modulation ring or cable drop, and stay in the parameter arrays, bound, learnable and
  automatable. A knob on a tab, selected or not, never binds its CV jack
  (`ModuleComponent::getModTargetKnobAnchor`, and the size estimate's same rule): the jack stays in the
  gutter, so the jack layout is the same on every tab, while a cable dropped on the knob still lands on
  its jack. The strip is a `CardSegmentedSwitch`, one bordered control (1 px `border`, `pillRadius`, hairline dividers, 13 px labels,
  every title centred in its tab, a long title cut with an ellipsis, and a title on a tab too narrow to keep clear of a parked cable's dot on its right (`CardBody::setParkedTabDots`, fed by `GraphEditor::reanchorCablesToKnobTargets`) glides aside only while the dot is there (`CardSegmentedSwitch::setSegmentDotParked`, kind `reserved-room-off-centre`), the chosen tab the accent mixed 16% into the surface): one Tab stop,
  Left/Right step through the tabs and stop at the ends, Home/End jump, the accent focus ring inside the border, titled "Control tabs" with a tooltip naming its keys, a group of radio buttons named after
  the tabs to a screen reader. The strip is created after every parameter widget, so the controls' child
  and screen-reader order stay the declaration order. The selected tab is the card's own (a rebuilt card
  opens on its first tab) and is never saved, as the Wavetable's page never was. A tab section's
  `visibleWhen` hides its controls, not its tab. Details in [module-card.md](module-card.md#tab-strips).
- **Row sections (built).** A run of consecutive `presentation: row` sections (the footer never counts) is one **row
  group**: each section is a block (its header row over its cells in one line), and the blocks flow left to right,
  wrapping to a new line only when the card is too narrow. A cell's width is fixed per kind, not measured from the
  font, so the estimate and the real card agree: knob 56, toggle 60, choice 96, stepper 104, horizontal fader 124
  (large knob 64, segmented 124, vertical fader, short or long, 40; a sequencer's Key field 184); blocks are 14 px apart with a 1 px rule in the theme's border colour centred in the gap (as tall as the controls, none at the start of a line), cells 4 px, lines 6 px. A toggle in a row
  is a pill; a cell shorter than its line sits at the line's vertical middle. A swapped-out member keeps its cell. Each
  cell is placed by the same run layouts as a freeform cell (`placeFreeCell`), so a widget looks the same in a row as
  in a grid. The Sequencer and Poly Sequencer defaults are the `stepGrid` view on top, a mode row with Run and Follow transport, and the Pitch, Shape and Time lanes (Time: BPM, then Rate over Steps)
  ([sequencer-design.md](../modules/sequencer-design.md#card)).
- **Views whose height moves.** A view that folds parts of itself in and out while the card is up implements
  `CardAnimatedHeightView` (`CardBodyViews.h`): the live layout asks it for the height of this pass, where the static
  measure (and so the size estimate) asks the factory for the final height. The `stepGrid` and `drumGrid` views are the two such views.
- **Parametric EQ card.** Top to bottom: a row of Show Spectrum and Open EQ Window as small `CardIconToggle`
  chips above the curve, flush with its right edge (`kChipRowTop`; outside the plot, so they cover none of its labels or dots, and Tab stops with a title and tooltip, like the Filter's picture icons), then the curve; Open EQ Window draws the shared detach glyph (`Glyph::Detach`, a box with an arrow leaving it) like the dock tabs and the modulator row; the band strip
  (`EQBandStrip`, wrapping rows; its height comes from `heightForWidth`, so measure equals apply and a row appearing
  resizes the card through `onPreferredHeightChanged`); then two lanes drawn by `ModuleComponent::EqBandRow` with the lane
  grid's constants and `LaneHairline` rules (`kLaneClear`, `kLaneRuleWidth`, the lane title style): the Main lane,
  titled after the selected band, holds Freq / Gain / Q right under its title (on/off, solo and type live on the
  selected chip); a hairline; and the Out lane with Mix, Pan and Output in one row, the "Out" title centred over them and their dials on Freq, Gain and Q's centre line.
  The lanes are one fixed height (`kLaneZoneHeight`), so a selection never resizes the card; only chip rows do. Tab
  goes the icons, the strip (the open chip's power and headphones), Freq / Gain / Q, then Out (`eqLaneStop`). No scope.
- **Macros card.** A layout card (`DefaultCardLayoutsMacros.cpp`): the Controllers count in a section of its own, then the sixteen knobs in macro order, a grid of four across by default (two rows of four for the standard eight). Edit Layout works on it like any module, and its Preset menu offers four built-in presets before the user's own: **Row** (eight across), **Grid** (four across), **Faders** (vertical faders, eight across) and **XY** (macros 1 and 2 as one XY pad, the others as knobs); picking one is one undo step. The Controllers count (1-16) never touches the layout: a knob above the count is hidden and takes no cell (the code rule `macroCountRules` in `CardBodyPlan.cpp`), and growing the count brings it back in place (the card's height and its output jacks glide and fade with the count, `docs/layout/animation.md`, Macros count); the card's height follows the layout (measure equals apply). The card is double width (`kDoubleWidth`, 560, like the Sequencer), so a body of eight across has room; the body starts under the header, beside a 68 px right-edge gutter (`kMacroJackGutter`, `BodyGeometry::rightGutter`) that holds the output jacks, one per visible macro in macro order, whatever the preset. The height floors at the lowest jack, so a short body never leaves a jack outside the card. Picking a preset glides the controls to their new cells like Undo does (reduced motion: they jump). Each knob's Name, Polarity and response curve are set in its per-control panel, in place of Label, or in one step from the card ([a controller's settings](macro-controller-settings.md)) (the curve is the shared small curve box, one undo step per gesture, tabbed after Range and before Hide; Enlarge closes the panel and opens the window), and a bent curve shows as the thin ring round the knob's output jack (no glyph beside the value; [cables](cables.md#shaped-outputs), docs/modules/modules.md, Macro Control Module).
- **Bespoke cards.** MIDI Keyboard, Attenuverter, Parametric EQ
  and External MIDI keep their own bodies; their editable surface is at most hide/reorder of a plain
  knob row they expose. No built-in default layout uses tabs now (the Wavetable, Pluck and Mallet are lane cards); a stored layout can still carry
  `presentation: tab` sections. ADSR, LFO and Sampler become ordinary layouts with views.

---

## Widgets

| Widget | Use | Notes |
|---|---|---|
| `knob` | the default for continuous values | today's `CardKnobSlider` |
| `knobLarge` | the one control a module is "about" (Cutoff, Drive, Delay Time) | same widget, 60 px dial, spans one cell |
| `faderV` | levels and stages compared side by side (ADSR stages, Limiter Input/Ceiling) | new `CardFader` |
| `faderVLong` | the same vertical fader, half again as tall (144 px against 96); a size choice, never a kind of its own, and appended last in the widget name table so older files parse unchanged | `CardFader` |
| `faderH` | a single level across the card (VCA Gain, Voice Mixer Level, footer output trims) | new `CardFader` |
| `segmented` | a choice with up to about 6 short values (waveform, filter family, clock source) | new; the ADSR MS/BPM control is the precedent; a bool parameter draws as two segments, its off and on texts (the ADSR's Tempo Sync reads "Time" and "Tempo") |
| `choice` | longer choice lists | today's `ComboBox` |
| `toggle` | booleans | today's toggle; footer toggles are the small pill |
| `xyPad` | two of the Macros card's own macros as one pad (X and Y); the Macros card only | `CardXYPad`: the morph map's plot, 4 x 4 grid and ring cursor (`MorphPlot`), no trail; the item is the X macro and carries `yParam`, the Y macro's own item is hidden and takes no cell, and the pad is a knob to an older reader. See below |
| `stepper` | a small integer with a musical reading (MIDI Keyboard octave) | `CardStepper`, one number field: a bar with a range fill, `<` `>` arrows and the value centred, as wide as its widest value; click, hold, drag, type-in and Cmd-click reset ([module-card.md](module-card.md#faders-switches-and-steppers)) |

`CardFader` is a `juce::Slider` in a linear style, painted by `AppLookAndFeel::drawLinearSlider`,
with the shift-fine and reset gestures of `MixerFaderSlider` and **every** gesture `CardKnobSlider`
carries: MIDI Learn, the modulation-amount drag, the cable-drop target and the right-click menu. A
fader shows modulation as a 3 px bar beside the slot from the base value to base + CV, in
`mod-ring-positive` / `mod-ring-negative`.

As built: `knob`, `knobLarge` (the same `CardKnobSlider`, 80 px tall in its cell), `faderV`, `faderVLong`, `faderH`,
`segmented` and `stepper` are drawn; a widget that does not suit its parameter (a fader on a choice, a
segmented switch over more than 6 values or a value over 10 characters, a stepper on a float or over
more than 24 steps) falls back to the automatic one. The knob and the fader share their gestures through
`CardControlGestures` and one wiring call (`ModuleComponent::wireCardControlGestures`); the fader's own
drag, sizes, bar and the switch's and stepper's behaviour are in
[module-card.md](module-card.md#faders-switches-and-steppers). The footer row and the small toggle pill
are built ([module-card.md](module-card.md#the-footer-row)).

### The XY pad

The Macros card's `XY` preset, or Show as `XY pad` in a macro knob's Edit Layout panel (with a Y macro choice), draws two macros as one pad. The pad moves both macros as one gesture: a mouse drag or one arrow press (Shift for fine, while dragging too) is one undo step, and each macro keeps its own MIDI Learn, automation and cables (the right-click menu has a submenu per macro). The pad maps each axis as its macro does, 0..1, or -1..1 for a macro set to Bi, and its readout shows both values (`X 0.50  Y 0.80`); a strip above the plot names the Y axis and one below names the X axis, each with its Uni / Bi chip ([polarity mark](polarity-mark.md#flipping-it)); Tab reaches it and its screen-reader title names both. The plot stands in from the plate by the cursor's reach (`morphplot::kCursorReach`), the focus ring's thickness in the theme and 1 px, so the cursor at any edge or corner stays inside the ring (`PanelEdgeContrastTests.cpp`); the pad's outer size does not change. Showing the pad as anything else brings the Y macro back as a knob beside it. While a macro sits under a pad its own Name, Polarity and curve are set by showing it as a knob first.

Every card has the same **footer** row: Poly (where the module has it), the Scope / Spectrum
toggles, and an effect's output Level as a small horizontal fader. The **More** row sits under it.

---

### The button

Show as `Button` in a macro knob's Edit Layout panel draws that macro as a small switch under its name, reading On or Off and lit with the accent while on (`CardButton`, the app's own text button). A `Mode` switch under Show as picks `Toggle` (a click, Space or Enter flips the macro between 0 and 1) or `Momentary` (on while pressed, back to 0 the moment it is let go: the mouse released anywhere, the key released, keyboard focus lost, or the button hidden). A macro set to Bi reads -1 when off and +1 when on. The mode is stored per knob in the layout (`"widget": "button"`, and `"mode": "momentary"` only for Momentary), so it is saved with the project and reloaded with the card. A click is one undo step; a Momentary hold is one gesture (automation records it, and undo has nothing to take back because the value ends where it began). Tab reaches it; its screen-reader title is the macro's name and its state, and its tooltip says how it behaves. Each button keeps its own macro's MIDI Learn (so MIDI Remote can map a controller button to it), Automate and cables; a right-click offers Automate and MIDI Learn without pressing it. Only a Macros knob offers Button; showing it as anything else drops the mode.

## Lane presentation

A run of consecutive `presentation: lane` sections (JSON `"lane"`; the footer never counts) is one **lane grid**: the
module's controls in vertical lanes by role, side by side, with a 1 px rule between lanes and a lane title over each.
Used by the effect cards (Delay, Reverb, Chorus, Flanger, Phaser, Distortion, Bitcrusher, Ring Modulator, Pitch Shifter), the source cards (Oscillator, Noise, Sampler, Drum Kit, Pluck, Mallet, Wavetable, LFO), the envelope and utility cards (ADSR, Amp Env, Filter Env, VCA, Envelope Follower, Sample & Hold, Math, Voice Mixer, Poly MIDI) and Filter, Compressor, Multiband Compressor, Limiter and Gate. A lane section with a condition that is hidden takes no room: no column, no rule, no title. Every Out control (Output, Gain, Makeup, Level, Ceiling) carries one shared tooltip sentence, `cardbody::kOutputControlTip`: "Output, Gain, Makeup and Level do the same job here: the module's final volume."

- **Packing.** One untitled lane of only boxes and pills (the Hardware card) is as high as its stack, box captions centred. Else the grid is a band 176 px high (`kLaneStackBand`: two knob cells of 22 caption + 58 knob and a gap; a taller control grows it), and 242 px (`kLaneBandHeight`) when the Out lane stacks three small knobs, each a 16 px caption box, a 4 px `kSmallKnobCaptionGap`, then a 50 px dial and value box. Lanes of ordinary cells pack against the 176 px stack height, so the taller Out band never stacks a fader under a knob, with `kLaneCellGap` (16 px) between cells stacked in a column and `kLaneColumnGap` (16 px) between columns; a pill's slot has more room above and under it (`kPillTopRoom`, `kPillSlotRoom`), because it has no caption and a caption's Sync button stands above its cell, so no two outlines in a column cross after a move (`CardBodyOverlap.EveryLaneCardKeepsItsOutlinesApartAfterADropUndoRedoAndAltArrows`); mode-row and footer neighbours sit `kFooterGap` (16 px) apart and a footer row `kFooterRowGap` (16 px) under the body. Edit Layout's outline hugs each control's caption and widget ink with 7 px of room (`kCaptionRoom`), so neighbouring controls need 2 x 7 + 1 = 15 px or more between their contents; `CardBodyOverlap.EveryCardsEditLayoutOutlinesClearTheirCaptionsAndEachOther` holds every card to it. Every caption is drawn at its full width: a lane cell is at least as wide as its widest caption's words plus 2 x 6 px, and its label never squeezes the glyphs (`setMinimumHorizontalScale(1.0f)`); `CardBodyOverlap.EveryLaneCaptionIsDrawnAtFullWidth` holds every card in every theme to it. A control alone in its lane sits on the lane's centre (a horizontal fader by its painted ink, whose cap stands off the left end; any other by its bounds) and its Edit Layout outline is symmetric round it; `CardBodyOverlap.EveryLoneControlLaneIsCentredAndItsOutlineIsSymmetricInEditLayout`.
  A lane's cells fill a column top to bottom while the next cell still fits, then a new column starts; a lane of several columns is then balanced, so the tallest column is as short as it can be (the Sequencer's Time lane is BPM beside Rate over Steps, not BPM over Rate beside Steps), a tie keeping the first columns fullest. **Every column's block is centred vertically in the band**, a lone knob, a stack of two and a partial Out column alike (the Mallet's lone Level sits at the band's middle, not its bottom), so all the columns of a lane share one centre line; a column that fills the band (the Out lane's three small knobs) sits on both edges. A Choice and a Stepper cell are the same width (96 px), so a Rate choice stacked over a Steps stepper share both edges. `CardLaneGrid` and `CardLaneTitles` (`CardLaneTitleSweepTests`) hold it for every card type in every theme. A swap group is one cell, sized to its tallest member. A shorter member (the LFO's Sync Rate choice, the Delay's Time division, under a hero dial) keeps its caption on the cell's top edge and is centred in the rest, so a Sync flip leaves no empty band (`LaneGridGaps`).
- **Width.** Spare width is shared evenly among the lanes. The card widens to fit the lanes (their content, 6 px clear
  beside each rule, and the rules) plus the side margins, rounded up to a multiple of 4, never under 280. The one rule is
  used by both `cardWidthFor` and `ModuleComponentLayout`, so the estimate and the live card agree. Controls stay
  at least 6 px from a rule, never touch, and no spare block wider than one knob cell is left in a lane. A lane whose last column is a menu, stepper, segmented switch or horizontal fader (ink across the whole cell) keeps 4 px more before the Out lane, whose small knobs draw past their cells, so a selected control's focus ring never crosses its neighbour (`CardBodyLaneGeometry.AFullInkColumnBeforeTheOutLaneKeepsMoreRoom`).
- **Lane titles say what the controls do.** The first lane (id `hero`, the role name in the design notes) is titled by its main control: Delay "Time", Reverb "Size", Chorus, Flanger, Phaser, LFO and Sample & Hold "Rate", Distortion and Ring Modulator "Drive", Pitch Shifter "Pitch", Filter "Cutoff", Compressor, Limiter and Gate "Threshold", Multiband Compressor "Depth", Envelope Follower "Sensitivity", Wavetable "Position". No lane is titled "Hero" (`CardLaneTitles.NoDefaultLayoutTitlesALaneHero`).
- **Reserved ids.** A section with id `out` is the **Out lane**: small knobs, centred in the band like every column (a full stack fills it), always the last lane
  (Mix, Pan, then the module's output control in that order, only those it has, none in the More row: the output control is `outputLevel` on an effect, `level` on a source, `makeupGain` on a compressor, `ceiling` on a limiter; a source and a Limiter have no Mix). A section with id `mode`, in a layout that has lanes, is the
  **mode row** above the grid: its selectors (a Segmented control, the Oversampling choice) sit in zones, a choice at
  the right end with an inline caption, and Poly (a bool placed in the row) and swap groups of pills (the Sampler's Loop and Reverse, Release Sound and Mono) are pills at the right end. No card chrome toggle joins it: Show Envelope Graph, Show Response and Show Spectrum are icon toggles over their picture's top right corner (the ADSR's takes no height of its own: it stands in the free end of the last jack row and keeps its place while the graph is folded), and Show Scope is a chip in the card header. A layout with nothing for the mode row has none (Drum Kit, Pluck), guarded by `NoDefaultLayoutHasAnEmptyModeRow`. The Wavetable card is at least double width and the others at least 280, wider when the lanes or the mode row need it (a Wavetable 4 px multiple). Other families keep using `mode` as an ordinary id when they have no lanes.
- **Tab rule.** Tab goes column first: down a lane's column, then the next column, then the next lane, the Out lane last;
  the mode row comes before the grid (its pills and combos read as one line: left to right). A module-design-language guard test
  (`ModuleDesignLanguageGuardTests`) checks every built-in default layout for zone order, Out contents, rule clearance,
  spacing and this Tab order (the Out lane is the in-order subset of Mix, Pan and the output control that the module has; a card with one lane, the Drum Kit, is exempt from the spare-block check); a type that is a lane grid by no means is exempt there with a reason, and that list never grows (it holds only Macros, a numbered controller bank whose grid would put Macro 2 under Macro 1; an exempt type must have no lanes). The guard also keeps every control box (value boxes included) off every lane title and the rule under it. A card whose module has no output control (ADSR, Envelope Follower, Math, Poly MIDI) has no Out lane, and a single-lane card (Drum Kit, VCA, Voice Mixer, Math, Poly MIDI) is exempt from the spare-block check. The guard also lets a card start with a picture (the Filter's response view or the dynamics meter) and checks the Filter's mode row sits exactly one `kBlockGap` (13 px) under the picture.
- **The Sync button on a lane's title.** A Sync button that switches several controls belongs to the lane, not to one of them, so it stands at the right end of the lane's title (`cardbody::laneTitleSyncOf`, `CardBodyLaneTitle.cpp`): on ADSR, Amp Env and Filter Env it ends the Time lane, above Atk to Rel. The title strip of every lane in that grid is then `kLaneTitleButtonBand` (36 px), so 8 px show between the pill and the rule, and titles and rules stay on one line. The count is taken over the whole card, so moving a fader to another lane never moves the button, and flipping it moves nothing. Tab reaches it just before the lane's first control. In Edit Layout it follows its lane's right end, not a control. A lane without a title, and a Sync that switches one control (LFO, Delay), keep the caption button below. Guard: `EnvelopeSyncOnTitle`. The Song key switch stands on a title the same way ([pitch-in-key.md](../modules/pitch-in-key.md#the-switch)): that title moves to the lane's left end, every title of the grid lifts 4 px and the strip keeps its height.
- **Even spacing.** Drawn gaps are even (4, 6, 8, 12, 16, 24), measured on what is drawn, not on component bounds: stacked rows 16, columns 16, title to first control 6. Guarded by `EvenSpacingScan` (`Tests/UI/Layout/EvenSpacingTests.cpp`), which fails an odd spacing constant under `Source/UI` that it does not list with a reason.
- **The Sync caption button.** A bool placed as `param(id, CardWidget::Sync)` is a small toggle showing `Glyph::Sync` (a note between two beat lines) at the end of the caption of the control after it in the same lane section (`CardBodyPlan::bindSyncHosts`; `CardBodyItem::isLaneSync`): the caption and the button read as one centred unit above the control, and the cell grows to fit both when the control is narrow. Lit means synced, and the readout then shows the note value. It has no cell of its own, so toggling it leaves no gap. In Edit Layout it is part of its host: it travels with the control through a drag, a nudge, a key move, the hide-below-card picture and the grow and shrink of an undo (`OnCardCell::riders`). It is a Tab stop (accessible title "Sync", tooltip "Sync: the speed follows the song tempo") with the accent focus ring, and replaces the Free/Sync `segmented` switch on the Delay and the LFO (`mode`). Outside a lane section a Sync item stays an ordinary pill toggle. Its place was checked against other synths in December 2026: Serum 2 and Logic's Alchemy do sync envelope times (Operator, Vital and Retrologue do not), and where a synth syncs an LFO the toggle sits beside the rate control, so on Delay and LFO the button stays beside the control it syncs. In a cell with a length knob (the LFO's Rate, the Delay's Time) Tab reads Sync, the knob, then S | T | D; elsewhere the button follows its control.
- **Sizes with lanes** (width x height, px, measured in the app at the default zoom): LFO 316 x 325, ADSR 372 x 568, Delay 280 x 351, Sample & Hold 372 x 367, VCA 280 x 259, Envelope Follower 280 x 347, Voice Mixer 280 x 319, Poly MIDI 280 x 285, Math 280 x 235.
- **Vertical fader readouts keep the space before the unit** ("12 ms", "0.0 dB"): `CardFader::compactValueText` shortens the number, never the space, until the text fits the fader width. A vertical fader's cell is as wide as its caption (so a Threshold fader reads "Threshold", not "Thresh").
- **No mode row on the dynamics cards.** Compressor, Multiband Compressor, Limiter and Gate have no mode selector (and keep no visual buffer, so no scope chip), so nothing would stand in a mode row; they start with the meter (Compressor, Limiter; the Multiband Compressor's band meters) or the Threshold lane (Gate). The Filter has the Type menu and Poly, so it has one.
- **Layout editor.** A lane card's controls move in the on-card editor. Drag a control to a lane slot (the Time, Motion or any other lane): it snaps there, a dashed slot and a chip ("Motion lane") show where it lands, the lane under the pointer spreads to make room ([drop target](edit-layout-drop-target.md#a-group-keeps-its-title)), the other cells dim, and the lane's packer repacks the rest, so no two controls overlap. A control dropped on a lane's edge can widen the card (the card widens as the control is held; the chip stays "Motion lane"); one Cmd+Z puts the width back. Hold Shift while dragging to **place the control freely** instead: it follows the pointer 1:1 anywhere on the card below the title and jacks, is held so its caption and widget stay on the card (`cardbody::clampFreeNudge`), and may overlap its neighbours (automatic layout never does), and is then drawn above them and the lane titles, live while it is placed and on every rebuild of the card (child order only, so Tab order is unchanged; `CardBodyRaise.h`). The offset from its slot is stored as `nudge` (x, y) on the control's layout item, and the card applies the same clamp whenever it lays out, so a card that later changes size never loses the control. Shift+Alt+arrows do the same from the keyboard, Shift+Alt+0 puts the control back at its slot (the only reset besides moving it to another slot; a right-click opens the control's options panel, not a menu). In the editor a freely placed control's outline sits above the others, so it can always be picked up again. A control may leave the Out lane for a normal lane, drawn at its normal size, and come back; the Out lane itself never moves, stays last and takes only small knobs. An emptied lane keeps its title and stays a drop target. Keys: Alt+Left/Right moves the focused control one slot, Alt+Up/Down one cell up or down, Shift+Alt+arrows place it freely (1 px, 4 px once held), Shift+Alt+0 returns it to its slot (the rebindable `layoutEditorLane*` actions, [shortcuts-layout-editor.md](../control/shortcuts-layout-editor.md)). A drag, a key move or a free placement is one undo step, Esc ends a drag and writes nothing. **The whole card moves with the controls**: each lane's title, divider and rule, the views and loose widgets and the card's own right and bottom edge glide on the same 160 ms frames, in the drag preview (a card that will widen widens while the control is held, drawn over its neighbour; the neighbours are made room for on the drop), on Esc, and on a drop, an Alt+arrow, an undo and a redo; Reduce Motion and Animations Off land at once. While the card is drawn at a size other than its laid-out one its layout is held (`ModuleComponent::setLayoutHeld`) and the canvas's picture glide skips it (`CardGlideAnimator::setCardExempt`), so it is never a stretched picture of the end state (`CardLayoutOnCardEditorLaneDrag.cpp`, guard `OnCardLaneChromeGlide`). The mode row, footer buttons and tabs stay outline-only: the mode row is one line of mixed pills and menus that reads as a unit, and the footer and tabs are fixed card chrome, so a slot would have no meaning there. Lane groups cannot be renamed, and Add control never lands in the mode row. Hiding a lane's control still works and the lane re-packs.

- **Lane options** (`smallKnobs` on a lane, `underColumns` on an item): [lane-options.md](lane-options.md).
- **The Filter picture** (the response view on top of the Filter card): [filter-picture.md](filter-picture.md).

## Default layouts

The hand-designed default per type. "New" marks a parameter that does not exist yet; a default
layout only ever names parameters that exist, so each one joins its default when (and if) it is
added.

| Module | Sections, top to bottom | Contextual rules |
|---|---|---|
| Oscillator | Lane grid (revision 4, no footer): mode row: Waveform `segmented`, Poly; Pitch: Octave, Coarse, Fine, Glide (the Fixed rate knob takes Glide's cell while Rate is Fixed); Shape · Voice: Pulse Width, Unison, Detune, Blend, Width; Out: Pan, Level | Detune, Blend and Width dim at 1 voice (code dim rules); Pulse Width dims unless Square. Phase, Rand, Glide Mode, Glide Curve, Legato and Rate wait in the More row (a deliberate exception to "no library card has a More row"). The card is 408 px wide |
| Filter | Lane grid (revision 9): the icon row and the picture on top ([the Filter picture](filter-picture.md)), 16 px above the mode row: Type `choice`, Poly; Cutoff: Cutoff `knobLarge`; Shape: Resonance, Drive, and Shift, Depth (a second column) and Resonance Mode (a choice, `underColumns`) only while Type is Custom; Motion (`smallKnobs`): Key Track, and Morph X, Morph Y only while Type is Custom; Out: Mix, Pan, Output | Key Track does not dim on an unplugged Pitch input yet: CardBody has no cable knowledge. Show Response and Show Spectrum are icon toggles in a row above the picture, so there is no `response` item and no footer. In Custom the card adds, under the controls, the Edit shapes row, the Show Morph Map and Show Curve pills, the morph map and the curve view ([Custom filter](../modules/custom-filter.md#card)); the map coming or going never changes the card's width |
| VCA | Level `faderH` (the `gain` parameter, labelled Level since FRO1084); footer | — |
| ADSR | `envelope` view open; Free/Sync `segmented`; A H D S R `faderV`; (new Velocity) and the `threshold` view; footer | Tempo mode swaps each stage's time for its division in place. As built: Velocity is a `faderH` row; the Free/Sync switch is captioned "Sync"; captions Atk, Hold, Dec, Sus, Rel; Poly is in the mode row, Sync on the Time lane's title and Show Envelope Graph an icon over the graph; the same entry is registered for Amp Env and Filter Env; the card is 372 x 568 px |
| LFO | Shape; Sync switch; Rate `knobLarge` on its own row; Phase, Fade in, Level, Smooth (one row of four); footer: Bipolar, Retrig | Rate swaps Hz and the division in one cell on Sync; Smooth dims unless S&H. As built: Shape stays a combo (six values do not fit one switch); the Sync control is a Free/Sync `segmented` switch on the `mode` bool (its own off and on texts); no `lfoShape` view (no component to wrap); the custom-wave editor stays card chrome and opens under the body on Custom, so Draw needs no `lfoCurve` view in the body |
| Noise | Lane grid (revision 2): mode row: Type `segmented`, Poly; Shape: Color; Out: Level | A source has no Mix or Pan on this card |
| Sampler | chrome above the body: the waveform and Load Sample row, or in Instrument mode the instrument picker and key strip ([sampler-instruments.md](../modules/sampler-instruments.md#the-card)); lane grid (revision 6): Start and End are handles on the waveform ([region handles](../modules/modules.md#sampler-region-handles)), not body items; mode row: Mode `segmented`, Loop and Reverse (Mono and Release Sound, which spans two cells, in Instrument mode), Chords; Pitch: Pitch, Root (Glide in Instrument mode), Fine, Pitch Spread (caption "Spread"); Shape: Grain Size, Density, Spray, Scan (Tone, Feel, Attack, Release in Instrument mode, with Voices in Spread's cell); Out: Level; More row: Grain Shape `choice`, Stereo Spread ([sampler-granular.md](../modules/sampler-granular.md)), Unison, Detune, Blend, Width and Glide ([sampler-unison.md](../modules/sampler-unison.md); in Instrument mode Glide is on the card) | Each mode fills the same cells, so a mode switch never resizes the card: every pair is a `show` swap group on `playMode` (in a lane cell, or in a mode-row pill cell as wide as the wider pill). The grain controls dim unless Mode is Granular (a code dim rule, since a swap member carries no second condition, so their CV jacks keep a knob to land on in Sample mode). Pitch Spread, Scan and Chords dim the same way (a layout `dimUnless`); Grain Shape and Stereo Spread, unplaced, by code rules; none of them moves in any mode. The card is 404 px wide in every mode (stored width step 420); a layout saved with revision 5 is upgraded in place (`SamplerRegionUpgrade`). At that width Grain Shape has no lane cell or mode-row room and Stereo Spread no lane cell (the Out lane takes only Mix, Pan and the output control), so both wait in the More row with the unison knobs and Glide, whose button makes the card 39 px taller than it would be without one (an exception to "no library card has a More row"). The Instrument-only CV jacks (Attack, Release, Tone, Feel, Voices) are `knobOnly`: no gutter row while their knob is swapped out. Root stays a knob (an int over 24 steps); no `waveform` view in the body (it is chrome already) |
| Drum Kit | chrome above the body: the instrument picker, its caption and the Drum machine button; lane grid (revision 4): no mode row, and the Out lane: Level; under the body, the pads area ([drum-kit.md](../modules/drum-kit.md#the-card)): the Pads row (title, Show all chip, count stepper), the pad grid, a caption and the picked pad's controls | Every other Drum Kit parameter is `isEditedElsewhere` (the pads area edits the pads; the group parameters stay for automation and the AI). The pads area is `InstrumentChrome::layoutAfterChrome`, and `CardBodyMeasure` adds `DrumKitPadsSection::height`, so the estimate matches at any pad count. The one single-lane card: the pads carry it |
| Wavetable | chrome above the body: the scanned frame view, the Table selector, the load row; lane grid (revision 4, at least double width): mode row: Warp `choice`, Sync In, Sub Oct, Sub Wave (inline choices), Poly; Position: Position `knobLarge`; Pitch: Octave, Coarse, Fine; Shape: Warp Amt, Phase, Rand (caption "Rand", full name Random Phase in the tooltip), FM (four knobs in a 2 x 2 block, so the card keeps its width); Voice: Unison, Detune, Width, Blend, Spread, Sub; Out: Pan, Level | FM Ratio (dims while FM is 0), Stack and the File settings (Import, Interp) wait in the More row (an exception to "no library card has a More row"). The old five tabs (Tune, Unison, Phase, Sub, File) are gone |
| Pluck | Lane grid (revision 2): no mode row; Pitch: Tune, Fine, Body, Decay Trk; Shape · Time: Brightness, Stiffness, Decay, Release; Voice: Pick Pos, Pick Hard, Vel Bright; Out: Level | Three tabs (String, Pick, Tune) became lanes; long captions are shortened to fit a knob's cell, the full names stay in the tooltips |
| Mallet | Lane grid (revision 2): mode row: Material `choice`; Pitch: Tune, Fine; Shape · Time: Brightness, Damping, Decay, Release; Voice: Hardness, Vel Bright, Resonator, Tremolo; Out: Level | Three tabs (Bar, Mallet, Tune) became lanes |
| Delay | Lane grid (revision 5, no footer): Time: Sync, Time `knobLarge`; Motion: Feedback, Ping Pong; Out: Mix, Pan, Output | Sync swaps Time for a division in one cell (a Free/Sync `segmented` switch on the boolean) |
| Reverb | Lane grid (revision 5, no footer): Size: Size `knobLarge`; Shape · Time: Damping, Pre-delay; Voice: Width; Out: Mix, Pan, Output | One Mix knob like every other blending effect, now in the Out lane |
| Chorus, Phaser, Flanger | Lane grid (revision 4, no footer): Rate: Rate `knobLarge`; Time · Motion (Chorus, Flanger: Delay, Depth, Feedback) or Shape · Motion (Phaser: Centre Freq, Depth, Feedback); Out: Mix, Pan, Output | Chorus and Flanger caption Centre Delay as "Delay" (the full name stays in the tooltip) because the full caption ellipsises at a knob's width. Distortion (mode row: Type, Oversampling; Drive: Drive), Bitcrusher (Shape: Depth, Rate, Dither), Ring Modulator (mode row: Oversampling; Drive: Drive; Shape: Character) and Pitch Shifter (mode row: Shift mode; Hero: Pitch or Shift Hz; Pitch · Motion: Fine, Window, Feedback) follow the same grid, each ending in the Out lane |
| Distortion | Type `segmented`; Drive `knobLarge`, Mix; footer: Quality (oversampling), Level | As built: Quality is the Oversampling choice, drawn as a combo with its caption in the footer |
| Bitcrusher | Bits, Downsample, Mix; footer: Dither, Level | As built: Dither is continuous, so it is a footer fader, not a pill |
| Ring Modulator | Drive, Character, Mix; footer: Quality, Level | As built: Quality is the Oversampling choice, as for Distortion |
| Pitch Shifter | Mode `segmented`; Pitch `knobLarge`, Fine, Mix; Window, Feedback; footer: Level | Frequency mode swaps Pitch+Fine for Shift (Hz). As built: a swap group holds one cell and two controls swap for one, so Pitch and Shift swap in one cell and Fine dims in Frequency mode (two conditional sections would hide knobs whose CV jacks stay knob-bound, and resize the card on every flip); the card never changes size on the mode |
| Compressor | Lane grid (revision 3, no mode row): the gain-reduction meter; Threshold: Threshold `faderVLong`; Shape: Ratio, Knee; Time: Attack, Release; Out: Mix, Pan, Makeup | Threshold is captioned "Thresh" ("Threshold" ellipsises in its cell; the full name stays in the tooltip). The card is 316 x 421 |
| Multiband Compressor | Lane grid (no mode row): the band meters; Depth: Depth `knobLarge`; Shape: Threshold, Upward, Downward; Time: Time; Bands: Low Gain, Low Split, Mid Gain, High Split, High Gain; Out: Pan, Output | The Bands lane (section id `bands`) holds the controls in the order of the spectrum, a split between the gains of the bands it divides; `bands` is a lane role of its own, after `custom` and before `voice` in `ModuleDesignLanguageGuardTests`' zone order. No Mix: Depth is the amount, and a dry mix would comb at the split points. The card is 660 x 369 |
| Limiter | Lane grid (revision 3, no mode row): the gain-reduction meter; Threshold: Threshold `faderVLong`; Shape: Input Gain; Time: Release; Out: Pan, Ceiling | No Mix: a limiter has no dry path. The card is 320 x 335 |
| Gate | Lane grid (revision 3, no mode row): Threshold: Threshold `knobLarge`; Shape: Range; Time: Attack, Hold, Release; Out: Mix, Pan, Output | Threshold is a knob, because the Gate publishes no live level for a `threshold` view yet. The card is 384 x 371 |
| Sample & Hold | Source, Mode `segmented` side by side; Clock `segmented`; Rate, Slew; Level, Offset | External clock swaps Rate for the `threshold` view. As built: Source, Mode and Clock stack (spans are not drawn); the first knob cell swaps Rate for the Threshold knob (Threshold keeps its CV jack in the cell) and the `threshold` meter opens above the knobs (a section's `visibleWhen`, since a view cannot join a swap group), so only the Clock switch changes the card's height; the knobs are two columns (Rate or Threshold, Slew; Level, Offset) |
| Envelope Follower | Detection `segmented`; Attack, Release, Sensitivity; footer | — |
| Voice Mixer | Level `faderH` | As built: no footer (the card has no Poly or Scope) |
| Poly MIDI | Voice Steal `segmented`; footer: Velocity sets gate | As built: Voice Steal stays a combo, because "Round-Robin" is longer than a switch's 10 characters (the value strings are the patch contract) |
| MIDI Keyboard | bespoke keys plus an Octave `stepper` row (the parameter exists today, with no control) | As built: the row sits above the keys (card 560x160), the stepper is one Tab stop titled "Octave", the card listens to it for the right-click and MIDI Learn menu; it is card code (`ModuleComponentMidiKeyboardCard.cpp`), not a layout entry |
| Math | Clip `segmented`; footer | — |
| Comparator | unchanged (`threshold` view) | — |

As built, the shared `mix` and `pan` of the output stage ([fx-modules.md](../modules/fx-modules.md#mix-and-pan-shared-stage)) are placed in the Out lane of the Filter, Compressor, Gate and Limiter (the Limiter has no Mix). On Parametric EQ and the FX with their own Mix they are left unplaced, so those cards show "More controls (N)"; `CardBodyLayout.NoLibraryCardShowsAMoreRowWithoutAHiddenParameter` lists them as the allowed exceptions.

Adding a parameter to a built-in module needs no change in `synth-platform/packages/contracts`: a
patch node's `params` is an open record there, and per-module ranges come from the client.

As built: `DefaultCardLayouts::builtIn()` calls one registration function per module family, each in
its own unit under `Source/UI/Graph/CardBody/DefaultLayouts/` (`DefaultCardLayoutsSources.cpp`:
Oscillator, Noise, Sampler, LFO, Wavetable; `DefaultCardLayoutsEnvelopes.cpp`: ADSR, Amp Env, Filter
Env, VCA, Envelope Follower, Sample & Hold, Math, Voice Mixer, Poly MIDI, MIDI Keyboard;
`DefaultCardLayoutsFilterDynamics.cpp`: Filter, Compressor, Limiter, Gate; `DefaultCardLayoutsEffects.cpp`:
Delay, Reverb, Chorus, Phaser, Flanger, Distortion, Bitcrusher, Ring Modulator, Pitch Shifter), all
empty so far (the envelopes and utilities family has its entries, below). An entry is `defaults.add(type, layout, revision, dimRules)`, written with the
`cardlayout::` builders in `DefaultCardLayoutsFamilies.h` (`param`, `showWhen`, `dimUnless`, `view`,
`section`, `tab`, `footer`). A family's goldens (`Tests/fixtures/card-body/<Type>.golden`) are recaptured with
`CARDBODY_WRITE_GOLDEN=<Type>,<Type>`, and its heights live in its own table in
[module-card.md](module-card.md#body-layout), so no two families edit the same file. The MIDI Keyboard
builds no data-driven body today, so an entry for it has no effect until its card does.

The envelopes and utilities family, as built. The ADSR draws its graph as the card body's `envelope`
view (the `CurveEditorComponent` unchanged, built by `CardBodyViews.cpp`); the card wires it to the
parameters (`ModuleComponentEnvelopeCard.cpp`) and its **Show Envelope Graph** toggle closes and reopens
it through `CardBody::setViewOpen` (a view item's `open` is the initial state, not persisted; a closed
view takes no height). The old card-owned MS|BPM buttons, knob-hiding and division combos are gone: the
Sync button on the Time lane's title is the layout's `CardWidget::Sync` item on the `tempoSync` bool, and each stage's time and its
division are a swap group, so the one mechanism is the card body's conditions. A layout that leaves the
envelope view out draws no graph and no toggle.

The stages come in two modes, picked by the on-card editor's **Controls** switch (below). **Shared** (the default
above) is one set of controls for both looks: each stage shows once, its time while the card's Sync (Time/Tempo)
button is off (Time), its note division while it is lit (Tempo). **Separate** gives each look its own controls and
positions, starting as a copy of the other: two sections in the same area of the card, `stages-time` (Atk, Hold,
Dec, Sus, Rel faders) shown while Sync is Time and `stages-tempo` (the four divisions as faders with the same
captions, and Sus) shown while it is Tempo, each by its `visibleWhen` on `tempoSync`. Only the active look's controls
show, on the card and in Edit Layout. The two sections form an **alternative group** in the plan
(`CardBodyPlan::AltGroup`, found by `groupAlternatives`: consecutive sections whose `visibleWhen` test one parameter
for values they do not share): they take the same area, `layoutAltGroup` measures every member and reserves the
tallest, and places only the one that holds, so the card keeps its size whichever look is on (a knob in the look not shown stays knob-bound, `CardBodyPlan::isInAltGroup`, so the port gutter never changes either). A parameter named again
in the other look of an alternative group (Sustain, which has no division) is the one widget standing in both looks,
each at its own `at` (`CardBodyItem::alsoIn`); anywhere else a second naming is ignored, as before. Sync flipping
swaps the controls with a motion ([animation.md](animation.md#controls-swapping-in-place)); under Reduce Motion
it is instant. `withAdsrTimeTempo` (`AdsrTimeTempo.cpp`) converts either way in place, keeping each control's label,
span and range, and going Shared, Separate, Shared returns the default group exactly. A layout saved by the first
Separate form (both groups always shown, each dimmed while the other mode was on, Sustain in the Time group only) is
read in the current form when it is resolved (`withAdsrSeparateLooks`, called from `resolveModuleCardLayout`): each
group gets its look's `visibleWhen`, the dims go, and the Tempo group gets Sustain.

Every editor write to a control in Separate looks lands in the look that shows (`visibleLayoutSection` resolves it
from the plan): the panel's Show as, Size, Label, Range, a drag and a keyboard nudge, so the other look's items and
what it draws stay as they were, and one undo restores the visible look. **Hide from card is the exception, by
design:** `hidden` lists parameter ids, not looks, so hiding Sustain in one look takes it off the card in both; both
looks keep their items, so Add control and one undo bring each back as it was. The looks have no title row, so
no group move reaches them. `OnCardSeparateLooks` in `OnCardTimeTempoTests.cpp` runs every write path.

### Decisions (2026-10-01)

- **New controls: the full candidate list.** Oscillator pulse width and glide; LFO phase and fade-in;
  ADSR velocity; Delay tempo sync and ping-pong; Reverb pre-delay; a gain-reduction meter on
  Compressor and Limiter; Limiter ceiling; Compressor knee; Sampler end point, fine tune and reverse;
  the MIDI Keyboard's existing octave parameter on its card. Each starts at a value that leaves an
  existing patch sounding the same.
- **Filter: Key Track, no Env Amt.** An envelope amount knob would duplicate what a cable already
  does: dropping an ADSR cable on the Cutoff knob inserts an attenuverter whose signed amount is set
  on the knob itself (Alt-drag, or a drag on the ring; [modulation.md](../modules/modulation.md)),
  and the envelope's shape is the ADSR's. A built-in filter envelope would be a second ADSR with its
  own gate input and poly handling, so it is not added either. Key tracking cannot be built from
  cables, because pitch CV is in Hz and the cutoff input clamps to −1..1, so the Filter gains a
  **Pitch** input (Hz, per voice in poly) and a **Key Track** amount: cutoff moves by
  `keyTrack × log2(pitch / 261.63 Hz)` octaves, and does nothing while the input is unplugged.
  Discoverability of the filter envelope is a smart-connection question, not a knob.
- **ADSR stages are faders** by default (`faderV`), switchable per card.
- **Hidden controls go to the folded More row.**
- **A card that grows makes room, and gives it back.** Unfolding More, opening a view or a mode
  swap that changes a loose card's height pushes the neighbours it now covers out of the way
  (the [make-room rules](layout.md#making-room-when-something-grows) macros already use) and returns
  them when the card shrinks, unless they were moved meanwhile. Today a loose card's growth only
  pushes neighbours down and never brings them back; this lands before hiding controls does.
- **Sequencers** were left as they were in this round; they are lane cards now (the step grid, a Run mode row, Pitch, Shape and Time). Scales, step count and richer patterns are a
  separate piece of work that shares one scale engine with the piano roll's scale assist
  (`Source/Music/MusicalScale.h`).
- **Canvas pieces follow the design system.** New widgets (fader on a card, segmented switch,
  stepper, section header, More row, the layout editor) match the AgentSynth design system's values
  and are added to it by the work that builds them; card titles and section headers are never in
  capitals.

---

## Editing a layout

- **Quick path, on any control** (the edit runs in the undo bracket, `CardGlideAnimator::Scope(restore)`, so the card glides, the controls and jack rows it changed fade and the cards it pushes slide, as its Cmd+Z does): the right-click menu gains **Hide from card**, **Show as No hover tooltip shows over a held drag: a control's outline and a group's title hold the app's tips off (`HoverTipBlock`) from the first drag event to the release.
  fader / Show as knob** (for a continuous parameter) and **Edit Layout...**. On a
  control in the More row, **Show on card** puts it back where the default had it. Built: each click edits the layout the
  card draws now (the automatic layout written out as explicit items when the node has none), and Show
  as fader picks `faderV` ([module-card.md](module-card.md#hide-or-show-from-the-right-click-menu)).
- **Edit Layout... (built): the card is the editor, and the only editor of a built-in card.** From a control's menu or the module menu (in the
  block after Bypass Module), the card gets one accent outline over its own edge and corners (`OnCardSurface::cardOutline`) and an edit bar (**Preset**,
  **Apply to**, **Cancel**, **Done**) floating as its own chip 4 px above the card's top edge (`CardLayoutEditBar` in
  `CardLayoutEditTab`): 30 px tall, all four corners round, its own closed accent outline, filled with the colour the
  card's header band paints, and an accent glow that fades to nothing before the card and the overlay's sides. It never
  covers the card's title (`CardBodyOverlap.EveryCardsEditLayoutOutlinesClearTheirCaptionsAndEachOther`, every theme at
  1x and 2x, also with a long custom title). It fades with the overlay and, with its glow, grows out of the card's top edge (the shared `PopupMotion` grow, 230 ms)
  and shrinks back into it on every way of closing (170 ms; fade only under Reduce Motion, instant under Animations Off;
  guard `OnCardEditTab.*`). While it fades, the frame, bar and strip stay on the card as drawn, and the outlines of a card that Cancel changed go in the same frame as their controls (`MacroFaceMotion.CancelLeavesNoOutlineWithoutItsControlInAnyFrame`). Only the bar answers the mouse above the card; a press beside it reaches the canvas. Replacing the session by opening Edit Layout on another
  card destroys the old overlay at once, with no fade. The overlay reaches `kTabRoom` above the card, so
  card pixels are overlay pixels less `cardOffset()`; it is a child of `GraphEditor` just above the canvas, wearing the
  canvas's transform, so a card at the canvas's top wall still shows a bar that can be clicked. Opening pans down, eased,
  when the bar would be cut off at the top of the view, and the mini map slides away while it would lie over the bar (the
  user's choice is kept). Opening also moves every card that overlaps the edited one, or is within the 12 px clearance,
  clear of it (`clearCrowding`, the [make-room rules](layout.md#making-room-when-something-grows)). That is no undo step
  and Done and Cancel keep it, so undoing a change made here never puts a card back under the one being edited
  (`OnCardEditorNeighbours`). Under the card is also a strip with a **+ Add control** button; on an ADSR, Amp Env or Filter Env card
  that strip also holds a "Controls" switch with **Shared** and **Separate** segments, left of Add control
  (it shows only while the layout still has its stages) and rewrites the stages group at once,
  like any other edit of the session, so Cancel undoes it, and it is one undo step. The card's own Sync switch
  stays usable under the overlay (its outline lets the mouse through, and Space on it flips it) and picks which look you
  are editing: only that look's controls are outlined, and Done or Cancel puts Sync back as it was when the editor
  opened (not an undo step). Every control
  of a grid group gets a dashed accent outline (4 px corners, drawn just inside its cell so neighbouring
  outlines never touch; where a caption needs it the outline is the cell grown to the caption's letters plus
  `CardLayoutOutline::kCaptionClear` (4 px) of clear room on all four sides, counted from the letters to the stroke and
  round its rounded corners, while the mouse still hits only the cell; a caption squeezes before it would leave the
  cell too little room, `fitCaptionInsets`; the outline hugs the caption, the widget and, on a lane card, the lane Sync button
  at the end of the caption, with one even gap on every side; that button has no outline of its own) and a small grip in its bottom-right corner (the grip's own bottom-right corner is rounded to the outline's arc, `kCornerRadius`); a titled group's outline holds
  its title the same way and a small grip in its bottom-right corner; section titles stay outside every
  outline; the footer row and tab groups are outlined panel-only (below). A swap group is one outline, on its shown
  member. The outlines are an overlay (`CardLayoutOnCardEditor`) that sits over the card as a sibling in
  the canvas, never a child of it: every write rebuilds the card, so the overlay holds the GraphEditor and
  the node id, and after each write re-finds the card and re-syncs its bounds and outlines.
  - *Moving.* Press anywhere on a control, or on its grip, and drag: the real widget and its caption move
    with the outline. A group's controls form **rows**: cells whose vertical extents overlap are one row,
    ordered by x. The row under the pointer takes the control, at the index the pointer's x gives among that
    row's cells, its top on the row's top; the other controls move live to where the drop would leave them
    (planned from where everything stood at the press, so a control that made way returns the moment the
    dragged one leaves). The row is swept left to right (no cell closer than the gap to the one before it,
    or closer than a default layout's flush cells already stand), back from the right edge if that runs out
    of room, and the trailing cells that still do not fit wrap into a new row below. A row spaces its cells with
    the widest gap, down to none at all, at which they all fit the content width: three 85 px boxes of a
    3-column group (255 of 256 px) join one row flush, from an 8 px start or a drop from another group, and
    a cell wraps only when the boxes do not fit side by side with no gap. Rows the result
    collides with move down, and so do rows the changed row now reaches lower into; flush rows that are not hit stay put. Rows keep `kRowGap` (16 px, the card's own gap between rows) between them: each outline is drawn past its cell, so with less than that two outlines would touch. Side by side the gap is `kControlGap` (8 px). So a control dragged out of a full row
    and back leaves one row. A control that was pushed off its row (a style change wrapped it) comes back to
    that row when a drop lands there and the row has the width for it. A row the move leaves empty closes up:
    the rows under it take its place and no other row moves; a control dropped on the band it left stays where
    it stood. A control from another group is spaced with the gap on a flush row while that fits, and flush when it does not. The pointer below a group's last row (the upper half of the next group's header
    counts, as groups stand flush), between two rows, or above the first makes a **new row** there, `kRowGap` under the row above: an accent
    guide line marks it while dragging. An accent guide also appears when the control's left, centre or
    right (or top, centre, bottom) lines up with another control's of the same group, and pulls the control
    onto the line within 4 px (only while the row result leaves it there); hold Cmd to place it freely. The
    release writes exactly what the last preview showed. While the drag runs the controls it pushes aside glide to their planned places (160 ms, each on its own clock, retargeted from where it is drawn so a quick back and forth never jumps; at once under Reduce Motion) and the release goes on from the drawn places, with no second jump. Esc during a drag sends everything home the same way and writes nothing. Arrow-key nudges and Add control drops still use the push model (`pushAside`, `returnHome`): a
    pushed control remembers its **home**, where it stood before any push, and returns there when the home
    is free; only the user's own drag or nudge of a control gives it a new home. The pure functions are
    `rowsOf`, `dropIntoRow` and `repackRow` in `OnCardLayoutMath`.
    Dragging a control to another group also plans the group it leaves (`leaveGroup`): the controls it had pushed
    aside return home where that is free and a row it empties closes up, all in the same write, so dragging it
    back is one undo step and leaves nothing displaced. A control let go inside the spot where the layout first put
    it lands exactly there and sends every displaced control home. Homes and origins are measured from their
    group's top, so they follow the group when the groups above it grow or shrink.
  - *A cell is its box.* The editor's cell for a control is the box the card gives its kind (a knob's or
    fader's grid cell, `cardBodyCellSize`), not just the widget in it: a position written for a cell puts that box
    there and centres the widget in it, so a fader (narrower than its box) must not be taken for the whole box.
    The ADSR's five stages are five 51 px boxes, which fit the 256 px content width flush. The card's width is
    its content's (280, or 560 on a double-width card) or its stored width step ([card-width-steps.md](card-width-steps.md)), so a row that truly has no room for another
    box wraps it to a row below; a control is never placed past the content's inner edge. Boxes that fit the
    content width flush (three 3-column boxes, the stages) are never refused for the 8 px gap alone.
  - *Changing a control's style.* "Show as" (fader, knob) in the per-control panel changes the control's
    size, and the control glides to it (with the row it repacks) instead of popping
    ([animation.md](undo-glide.md#edit-layout-writes-glide)). In a positioned group the control's row is repacked with the same sweep (`repackRow`): the cells
    that abutted it follow a smaller control left, a bigger one pushes its row along and wraps what no
    longer fits. The change and the repack are ONE undo step (`BuiltInCardLayoutSource::beginGroupedWrite`).
    A flowing group re-flows by itself and needs no repack: knobs and faders that follow one another share one
    grid, so changing a control's style never leaves a row of one.
  - *Drag below the card to hide.* While a control is being dragged a dashed **Drop to hide** area fades in
    over the strip under the card (120 ms; no fade under Reduce Motion), drawn in the outline's own accent
    dashes. With the pointer below the card's bottom edge the area gets a stronger wash and no slot is lit (every group dims, see [the drop target](edit-layout-drop-target.md)), the control stays
    where it last was inside the card, and releasing hides it exactly as Hide from card or Backspace does
    (it shrinks away from where it was, goes to the More row, is listed in Add control, is announced
    "Cutoff hidden" and is one undo step). Moving back above the edge cancels that and the control follows
    the pointer again; in-card positions keep the group clamp. Esc cancels as always
    (`CardLayoutHideZone`, `CardLayoutOnCardEditorDrag.cpp`). A control, group or Add control row held at the edge of
    the canvas view scrolls the canvas, so a card cut by the view edge, and the hide area under it, still take the
    drop; the scroll stops once the card's far side (with the hide area) meets the view's edge, so the pointer held
    there rests on the hide area (`CardLayoutOnCardEditorFollow.cpp`; [Every drag follows the
    view](layout.md#every-drag-follows-the-view)).
    The motion
    (`CardLayoutOnCardEditorHideDrag.cpp`, on screen only; under Reduce Motion, Animations Off or off-screen the
    control stays in the card and the usual hide fade plays where it was):
    the card clips its own children, so a picture of the control (the hide proxy, a `ShrinkGhost`) glides from
    where the control was to the zone's centre (140 ms, `easeOutCubic`, through `startGlide`) and follows the cell
    and outline from then on, while the real control hides behind it. Moving back above the edge drops the picture
    and the usual drag preview takes over from the control's place in the card (one plain snap onto the pointer:
    a dragged thing follows the pointer, nothing eases it); Esc glides the picture back with the control. Letting
    go shrinks the picture into the zone's centre (150 ms), the outline staying on it, and writes the hide once it
    has gone, with the cell first put back where it stood in the card, so nothing is written from the zone. The
    zone is the control's origin (`hiddenFrom_`): Cmd+Z brings it back rising out of the zone (`fadeInControl` with
    a start point, so the grow also travels from the zone's centre) and Cmd+Shift+Z shrinks it back into it
    (`ShrinkGhost::travelTo`). A control hidden any other way (Backspace, the panel) has no entry and comes back
    in place.
  - *Following the card.* When an undo, a redo or Auto-arrange moves the card being edited, editing goes on and
    the view pans to it, only if the tab, the card or its Add strip would leave the visible area, and by the least that
    shows it whole with a 24 px margin (eased over 220 ms with `easeInOutCubic`; at once under Reduce Motion or
    Animations Off). Nothing pans while a mouse button is down, and the pan stops if something else moves the
    view (`CardLayoutOnCardEditorFollow.cpp`, using only the public view calls of `GraphEditor`). Starting an edit
    on a second module ends the first one's edit with no dialog: its changes stay, one Cmd+Z each.
  - *Moving between groups.* Drag a control over another group (the pointer is what counts; that group becomes the
    [drop target](edit-layout-drop-target.md), its controls' guides show) and drop: the control, with its widget, label and range, leaves its
    group's items for the target's, free-positioned where the row plan above lands it, sized as the target group
    sizes it, with the target's cells placed by the same plan (a full group wraps its trailing cell into a new
    row, never overlaps; the groups beneath [make room](edit-layout-drop-target.md#the-groups-beneath-make-room)). A control from another group joins the row under the pointer whenever the row's boxes and
    its own fit the content width side by side, flush if need be: the Filter card's large Cutoff knob dropped on
    the Level row (Key Track, Level) or the Pan row (Mix, Pan) sits on that row, between or after the controls as
    aimed, and only a row that has no room even flush wraps it below. While the drag lasts the group it left keeps
    its hole (the cards below do not move under the pointer); the release closes it. Both groups are written positioned, so nothing else
    moves. It is one write, so one undo step, and is announced ("Level moved to Unison")
    (`CardLayoutOnCardEditorGroups.cpp`).
  - *Moving and renaming a group.* A titled group's title row is its handle (`CardLayoutGroupHandle`, one per
    group the editor can move: a titled grid group that is shown, outside tabs, alternative looks and `row`
    groups; the footer and untitled groups have none). The handle spans the whole group but only its title row
    takes the mouse, so the controls' outlines inside stay reachable. Hover or focus draws a faint accent outline
    and wash round the whole group with a grip at the title's right end, and the grab cursor (`dragGrabCursor()`).
    Dragging the title moves the whole group up or down among the **run** it can trade places with (`groupRunOf`:
    the movable groups standing flush against it); never sideways. The drag is a `ReorderDragSession` over the run's
    blocks (title row down to the last row): the group follows the pointer, the others make room with the shared
    reorder motion, and cells, title and views move together (`placeGroups`). Release writes
    `oncard::withGroupsReordered` (the run's sections swapped into the same layout slots, each keeping its items and
    positions, which are measured from the group's own top) as ONE write, so one undo step; the preview and the
    write both come from the animator's new order and `oncard::stackedTops`, and nothing overlaps afterwards and
    the card keeps its height. A drop where it began, or Esc, writes nothing. Alt+Up and Alt+Down on a focused
    title do the same one place at a time ("Unison moved below Output"; at an end "Pitch is already first").
    The write then glides every cell, title and view from where it stood to where the card put it (`Move` keys
    `group:<id>` and `view:<n>` beside cell keys). Double-click, Return on the title, or **Rename group** in its
    right-click menu opens the app's inline label editor (`NonModalLabel`) over the title: Return or leaving the
    field keeps the text, Esc cancels, an empty or unchanged text writes nothing; a rename is one write
    (`oncard::withGroupTitle`, announced "Group renamed to Voices"). The handle is a button named "<title> group"
    with a tooltip naming its keys. On a card with no explicit layout yet the first write materialises it as a
    control move does (`CardLayoutOnCardEditorGroupMove.cpp`, `...GroupRename.cpp`, `OnCardGroupMove.cpp`).
  - *Writing.* A drop writes at once: the group's section gets a free position (`at`) on every control it
    outlines (relative to the group's content origin, so a layout with positions survives a width or
    theme change), through `BuiltInCardLayoutSource` (the same live write the list uses), which rebuilds
    the card. The rebuilt card starts where everything was, then glides: pushed controls 160 ms, the
    dropped one settles in 140 ms, none under Reduce Motion. A drop that changes nothing writes nothing.
    The first drop turns a flowing group into a positioned one, with every control exactly where it was
    and the group exactly as tall, so the groups under it do not move.
  - *Keys.* Tab and Shift+Tab walk the session (bar, width handle, controls, Add control) round both ends, not the app's
    regions; Done and Cancel give the keyboard back to the canvas. Each control's outline is one focus stop (accent ring,
    solid outline and a faint wash on hover or focus). The arrow keys move the focused control 1 px, Shift+arrow 8 px;
    the control moves at once and the write waits until the keys stop for 250 ms, so a held arrow is one write. These are the rebindable **Layout Editor** actions
    `layoutEditorNudgeLeft`/`Right`/`Up`/`Down` and `...Big` ([shortcuts.md](../control/shortcuts.md#layout-editor)).
    Backspace (or Delete) removes the focused control, as the panel's Hide from card does (any outlined control,
    panel-only ones too; `layoutEditorRemoveControl`, rebindable): it shrinks away, goes to the More row, is announced
    ("Cutoff removed") and is one undo step. Esc ends a drag, else cancels the session. Return on a control opens its options panel (below). Each move is announced ("Cutoff moved right 8").
  - *Ending.* **Done** keeps the layout; **Cancel** or Esc writes back the layout the card opened with
    (the node's raw stored value, or none; a Macros card also gets its knob names, polarity and curves back) and records nothing. The editor also closes if its card's
    module is removed or the canvas goes. One session at a time: opening it on another card ends the
    running one as Done, and the ended one stays alive until its close has played, so its tab and outlines fade out
    instead of vanishing. The sessions hang on the GraphEditor's property set
    (`OnCardEditorOwner.cpp`, the way `ModuleCardLayoutBinding` hangs the store) and dies with it. The
    overlay fades in over 160 ms and out over 110 ms (a plain 80 ms either way under Reduce Motion).
  - *The per-control panel (built).* Right-click, double-click or Return on a control opens one small panel
    with every option at once, in a `juce::CallOutBox` beside the control with its arrow pointing at it (so
    it never covers the control; it eases in and out like every popup, [animation.md](animation.md#popup-windows)).
    **Show as** is a row of joined buttons (`CardSegmentedSwitch`) naming only the kinds of widget that suit the
    parameter (Knob, Fader, Toggle, Menu, Segmented, Stepper; the list's `widgetChoicesFor` folded by
    `widgetKindOf`), hidden when there is one kind. A knob also gets a **Size** row, Small | Large (`knob` or
    `knobLarge`: the large one draws a 60 px dial in a taller cell, the small a 38 px dial under a 4 px caption gap), and a fader a
    **Direction** row, Vertical | Horizontal (`faderV` or `faderH`); a vertical fader also gets a **Size** row
    (titled "Fader size"), Short | Long (`faderV` or `faderVLong`: 96 or 144 px of travel), hidden once the fader
    lies down (Horizontal from a long fader gives `faderH`, Vertical from `faderH` gives the short `faderV`). Only
    the rows that apply show, between Show as and Label, and a size or direction change is one undo step like any
    other field. A long fader is a vertical fader everywhere (`CardBodyItem::isVerticalFader`), and a footer still
    draws it as a horizontal one. A Choice (the Tempo look's note divisions) may also be drawn as a stepped fader
    in a look of an alternative group, so its panel offers the same Show as, Direction and Fader size rows:
    `steppedFaderAllowed` (`CardBodyPlan`) is the one rule, asked by the plan (`kindOf`) and by
    `readControlOptions`, which appends the fader widgets to that item's choices; a division in a swap group whose other
    member is a vertical fader (the Shared look's time and division) qualifies by the same rule: the Shared default
    sets it to `faderV`, so the Tempo look is the same faders as Separate's, and Show as can still pick Menu. The plan
    decides it from the group (`settleSwapFaders`), so an older save with an Auto division gets the fader too, and the
    Shared/Separate conversion keeps every item's own widget both ways. The widget names are "Small knob",
    "Large knob", "Vertical fader", "Long vertical fader" and "Horizontal fader" in the list editor's and the hosted-plugin layout's
    widget menu (`cardLayoutWidgetName`); never two sizes both called "Knob". **Label** renames the
    caption; empty or the parameter's own name clears the override (the list's rule, `labelOverrideFor`),
    and the full name stays as the caption's tooltip. **Range** (Minimum and Maximum, in the parameter's
    own units) shows only for a float parameter drawn as a knob or fader: blank both clears it, one blank
    leaves that end at the parameter's own, each end is clamped to the parameter's range, and anything not a
    number or with a minimum not below the maximum is refused (the fields revert and a hint line says why).
    **Hide from card** adds the control to `hidden` (it goes to the More row) and closes the panel; on screen the
    control first shrinks away in place and only then does the card close the gap
    ([animation](animation.md#controls-arriving-and-leaving-a-card)). Every
    change is written at once through the session's source, like a drop, so the card rebuilds and the panel
    stays open, re-anchored to the control's new outline on the side it first opened on (Show as Fader never carries it from the
    control's right to its bottom: `oncard::areaKeepingSide` points the call-out at an area that only that side fits, so the
    pointer never chases it; bug kind popup-jumps-on-rebuild), until Esc, a click outside, or Hide. Esc closes
    the panel first; a second Esc cancels the session. The panel is owned by the editor, which closes it
    when the session ends or the control leaves the card; each field's change is its own undo step.
  - *Apply to (built).* The bar's **Apply to** opens a menu: **This module** and **All <Type> modules**, the
    one in force ticked, and a disabled note under them saying how many cards a write changes now ("Changes
    1 card", "Changes 2 cards": the GraphEditor's cards of that module type). Choosing **All** writes the
    layout being edited as the type's default and clears this module's own override at once
    (`BuiltInCardLayoutSource::apply(layout, true)`), and every later write of the session (a drop, a
    nudge, a panel field, a preset, an added control) goes the same way, so the other cards of the type
    re-lay out live. Choosing **This module** again writes the layout to this module's own override and
    leaves the default as written. Cancel puts the type's default back as it was at open, as well as this
    module's own layout; Done keeps it, and undo gives this module its own layout back while the per-type
    file stays (it is a setting, see Undo below).
  - *Preset (built).* The bar's **Preset** opens a menu: **Save as...** (a small window asks for a name,
    the same one the hosted list uses; the card's layout as it is now is saved in the type's
    `ModuleCardLayouts/<Type>/` folder), **Reset to default** (removes the scope's layout, so the card goes
    back to the type's default or the code default; with **All** chosen the stored default goes too), then
    the saved presets, a tick on the one whose layout equals the card's now. Choosing a preset writes it to
    the scope in force and the overlay re-syncs to the rebuilt card. A name the store refuses (the reserved
    "default") is announced and saves nothing. Deleting a preset is not offered here.
  - *+ Add control (built).* A **+ Add control** button (full width, less the switch on an ADSR card) sits in a 30 px strip under the card: the
    overlay reaches that far past the card's bottom edge, so no neighbouring card moves and the card keeps
    its size. It is off while every control is on the card. It opens a call-out panel (the same kind as the
    per-control panel) with a search field, a count line ("3 hidden controls"; "2 of 3 hidden controls"
    while searching; "No control matches"), one row per control the card does not show (the More row's: hidden
    ones, which keep their settings, and parameters the layout never placed; `CardBodyPlan::more`), and the
    hint "Click to add, or drag onto the card". A row shows the control's name with the letters the search
    matched in the accent colour and semi-bold (matching is the app's one `searchMatches`, best match
    first); if the control has a custom label, the row shows the parameter's original name followed by the
    custom label in brackets (e.g. "Cutoff (Brightness)"), and search matches either name. Up and Down choose
    a row, Return adds it, typing searches, Esc closes the panel.
    - *Click or Return.* The control goes back to the group it belongs to: the one that still lists it (hiding
      keeps an item in its group), else the one the module type's code default lists it in, else the last grid
      group that is not the footer (`homeSectionIndex`; the quick "Show on card" places an unplaced control
      the same way). It keeps its widget, label and range, leaves `hidden`, and keeps its place in the group.
      If that group has free positions
      the control gets one: the highest, then leftmost, place inside the group that overlaps nothing and
      keeps the 8 px gap (`findFreeSpot`, sized by the cell size the group's own layout gives that kind,
      `cardBodyCellSize`); a flowing group just takes it at the end of its flow. The write is the session's
      source's, so the card rebuilds and the overlay re-syncs; the panel stays open for the next control
      and closes when nothing is left.
    - *Drag out.* Pressing a row and dragging past 3 px lifts a ghost of the control's cell onto the card
      (the panel fades back so the card shows through); on release over the card the control lands there,
      centred on the pointer, in the group under it, and the group is written as positioned (the
      neighbours the drop crowds are pushed aside and glide, as a drop of a control on the card does).
      Released outside the card or over the panel, nothing is added.
    - *Motion and speech.* The added control fades in at its spot over 160 ms (80 ms under Reduce Motion);
      "Drive added" is announced. The panel eases in and out like every call-out.
    - *Keys.* Tab order in the bar is Preset, Apply to, Cancel, Done; then the outlines, then (on an ADSR card) the Controls switch and the Add control button. Each has the accent focus ring, an accessible name ("Preset", "Apply to", "Add control") and a
      tooltip ("Save, load or reset this card's layout", "Choose which cards this layout changes", "Add a
      hidden control"). The panel's rows are named buttons but not Tab stops: the search field keeps focus and
      Up and Down announce the chosen row ("Drive, 1 of 2").
  - *Footer and tab controls (built, panel only).* The footer's controls and the selected tab's controls get
    an outline too, with the same dashed look and focus ring, but no grip: they cannot be dragged or nudged
    (a press does nothing, the arrow keys are left alone), so the tooltip is "Backspace removes. Right-click for options" and
    the accessible title is "<name>, layout: Return for options". Right-click, double-click or Return opens
    the same per-control panel (Show as, Label, Range, Hide from card), and Hide, Label and the rest write
    through the same layout edit; a control the footer draws by itself (the Poly toggle) is listed in the
    footer section the first time one of its fields is changed. A tab section stays a tab section. Switching
    the tab strip while editing re-reads the outlines (`CardBody::onTabSelected`): the old tab's outlines go and the
    new tab's appear. The tab strip itself, the group headers and the card's icon toggles (Show Envelope Graph and the like)
    get no outline, and a tab's controls cannot be moved, nor tabs added, renamed, reordered or removed.
  - *Not built yet:* adding or removing groups, renaming or reordering tabs, moving a group sideways (groups
    are a vertical stack), and rebinding the group keys (Alt+Up and Alt+Down are fixed).
- **The list editor (built, hosted plugins only).** A hosted plugin's **Edit Layout...** opens
  `CardLayoutEditorComponent` in a
  `juce::CallOutBox` beside the card; built-in cards no longer have a list, the on-card editor replaced it. It lists
  every control the card can show, grouped by section under a header row per group: a tick (shown, or
  hidden in the More row; a hidden row keeps its place), a grab handle to drag it (the shared reorder
  drag; a row dropped under a group's header joins that group), its name (click to rename; an empty
  name, or the control's own, clears the override), and a widget choice listing only the widgets the
  card would really draw it as (`cardBodyKindFor`, the automatic one first; a toggle, or a choice too
  long to segment, gets none). A header's title is renamed the same way; an untitled group is listed by a name from its id (`cardSectionDisplayName`: "Footer", "Controls" for `main`, "Group 2" for `group-2`, "Trigger meter" for `trigger-meter`), never "Untitled group", and the card still draws no header row for it. Above the list: **Apply to**
  (this module / all <Type> modules), **Presets** (save as, load, delete, in the type's
  `ModuleCardLayouts/<Type>/` folder), **Reset to default**, a search (it hides rows, never group
  headers, so a drop can still land in any group) and **+ Add group** (a titled "New group" at the end).
  Every edit writes at once and the card re-lays out live; there is no OK button. A `tab` section is
  listed as a group like any other, its header titled "Tab: <title>" (built): its controls can be
  hidden, moved within it or onto a neighbouring tab, and the tab renamed by renaming its header, and
  every edit keeps the section a tab. Not built: adding or removing a tab, reordering tabs, turning a
  group into a tab or back, and choosing which tab a new card opens on (+ Add group always adds a grid
  group at the end).
- **Two sources.** What the list (hosted) and the on-card editor (built-in) edit comes from a `CardLayoutEditorSource`:
  `BuiltInCardLayoutSource` (the card's own parameters, the node's `cardLayout`, the type's default
  in the bound store) and `HostedCardLayoutSource` (a hosted instance's parameters, its extra-state
  layout, written as the flat v1 slot list). The hosted plugin's **Edit Layout...** is this list
  (`PluginKnobPickerComponent` adds touch-to-add); its module-menu item is named **Edit Layout...**
  too. The hosted source has no groups and no widget choice, and an unticked row leaves its layout
  (it lists after the ticked ones), as before. The on-card editor writes through the built-in source too
  (it adds `restoreOpeningLayout()` for Cancel).
- **Undo:** one step per quick-path click, and one per change made in the on-card editor of a built-in card (a
  drop, a settled nudge, a panel edit, an add or hide, a preset, a reset, an Apply to, a Controls switch):
  each write records the graph before against the graph after (`AppUndoManager::recordGraphChangeSince`, the
  "before" taken at the write), so the layout, its label and widget edits and the neighbours a taller card
  pushed aside undo together, and Cmd+Z while the editor is open steps back one change, never the earlier
  work on the canvas first. Cmd+Z and Cmd+Shift+Z are the app's: the overlay leaves them to bubble (a nudge
  still waiting is written first, as its own step) and re-syncs to the card the restore rebuilds, writing
  nothing; undoing past the module's own creation closes the editor with the card. The controls, and the titles and outlines of the groups, glide from where they were to the restored place and a control that comes or goes grows in or shrinks out ([animation.md](animation.md#undo-and-redo-glide)). **Apply to all** writes the
  per-type file and clears this module's override inside its step; undo gives the override back, but the
  per-type file is a setting, not part of the project, and stays. A write that changes nothing records
  nothing. Cancel puts the opening layout back as one more step (when it differs), so Cmd+Z after Cancel
  brings the cancelled edits back.
  The hosted editor keeps one step per edit (`recordNodeExtraStateChange`), as the picker did.
- **Small swaps fade.** The control panel's Size/Direction/Range rows and the range hint, the list editor's "parameters
  missing" line and the ADSR strip's Controls switch fade with their heights following
  ([animation.md](animation.md#fading-things-in-and-out)); headless runs land the final state at once.
- **Later:** the list's built-in-only parts (groups, widget choice, tab rows, unticked rows staying in place) have no
  entry point now and can go once nothing needs them.

---

## Trust boundary and the AI patch format

`graphToJSON` emits a node's `"cardLayout"` only when it is set, so every other node's JSON stays
byte-identical. `applyJSONToGraph` applies it on the **trusted path only** (undo snapshots, presets,
projects, the in-app clipboard); untrusted apply ignores it, and `getPatchSchema()` never advertises
it, so a provider is never invited to emit one. A `.agsnip` written to disk drops it, like extra
state. Layout is presentation only: it never changes a parameter's value, id, range or binding, and
the patch `params` map always carries every parameter, hidden or not.

**Why trusted-only for now, though a layout is display-only like `displayName`.** A hostile layout
could hide every control of an authorable module. Accepting it untrusted needs a validator (known
`paramId`s only, bounded sizes, whitelisted keys), which the custom-module work needs anyway; the
model stays validatable so that path can be opened later without a format change.

---

## Custom module (a folded macro's face)

A user-built "synth in one card" is a folded macro with a **face**: any macro may get one, and its
items point at member parameters through `ParamItem.node` (a member uuid in a project, the member's
snippet node id in a snippet or clipboard payload). The face is stored on the macro record
(`Macro::face`, `Source/MacroFace.h`), not on a node; module cards never set `node`. The design (data
model, the face validator, snippet remap, undo, poly, library saving, the editor over the face and AI authoring) is in
[custom-module-design.md](../macros/custom-module-design.md).

---

## Accessibility

Every widget kind follows the app's accessibility rules: a Tab stop in card
order (section by section, then the footer, then More), the accent focus ring via
`Source/UI/Layout/FocusRegion.h`, `setTitle` with the parameter's display label and its value, and a
tooltip naming the full parameter name when the label was shortened or renamed.

- `segmented`: one Tab stop; Left/Right move the selection; role radio group; each segment titled.
- `faderV` / `faderH`: arrow keys step, Shift+arrow fine, Home/End to range ends; value text as the
  accessible value.
- `stepper`: ONE Tab stop titled after the parameter; Up/Down step; one element, value text as its value.
- More row: a button titled "More controls (N)", Enter/Space unfolds it.
- Tab strip (built): one Tab stop; Left/Right switch tabs and stop at the ends, Home/End jump to the
  first and last; the accent focus ring; titled "Control tabs" with a tooltip naming those keys; a
  group of radio buttons titled with the tab names, each with a tooltip.
- On-card editor (built): a titled group's title row is one focus stop (a button named "<title> group", accent focus ring, tooltip "Drag the title to move the group (Alt+Up and Alt+Down move it, Return renames it). Double-click or right-click to rename"): Alt+Up and Alt+Down move the group, Return renames it, and each move or rename is announced; the edit bar's Cancel and Done are named by their text with tooltips; each
  control's outline is one focus stop (the shared accent focus ring, a faint wash and a solid outline on
  hover or focus), a button titled "<caption>, layout: drag to move, Return for options" with the tooltip
  "Drag to move (arrow keys nudge, Shift for 8px, Backspace removes). Right-click for options"; the arrow keys
  nudge, Backspace removes the control, Esc cancels, and each move is announced. The per-control panel is titled "<caption> options"; its fields are
  titled "Show as", "Size" (a knob) or "Direction" (a fader), "Label", "Minimum", "Maximum" and "Hide from card", each with a tooltip, in that Tab order
  (the text fields and buttons carry the shared accent focus ring); Esc closes it (focus returns to the control, or to Add control from its list).
- List editor (built): each row (a control or a group header) is one focus stop with the accent focus ring,
  a title and a tooltip naming its keys as bound now. Up/Down move between rows (fixed list keys);
  Space shows or hides, Cmd+Up/Down moves (across a group's edge into the next group), Enter renames:
  the rebindable **Layout Editor** actions (`layoutEditorToggleShown`, `layoutEditorMoveUp`,
  `layoutEditorMoveDown`, `layoutEditorRename`, [shortcuts.md](../control/shortcuts.md#layout-editor)).
  The widget choice is a Tab stop of its own; the tick and name take no focus (the row's keys reach
  them). Escape is left to the CallOutBox, which closes the panel. Every button and combo has a title
  and tooltip; the search field has no hidden Tab stops.
- The app's accessibility coverage check passes with no new exemption.

---

## Tests

- `Tests/UI/Graph/CardBody/CardBodyWidgetKindTests.cpp` (its `CardButton` tests): the button layout through JSON and a saved project, the plan (Macros only), real mouse presses and releases (inside and outside) and key presses in both modes, one gesture and one undo step per click, the bipolar -1/+1 mapping, an outside change lighting it, the title and tooltip, MIDI Learn registration, right-click, the pure Show as / Mode edits and the panel's Mode row.
- `Tests/UI/Graph/CardBody/CardBodyWidgetKindTests.cpp` (its XY pad tests): the XY layout through JSON, the plan (pad item, consumed partner), a real mouse drag and key steps moving both macros as one undo step, outside changes moving the dot, the bipolar readout, the pure Show as / Y macro edits and the XY preset in the menu.
- `Tests/Modules/CardLayoutTests.cpp`: v2 round trip; v1 read → v2 with the absent-means-hidden rule
  applied once; unknown keys ignored; newer version refused; conditions match value strings;
  `hidden` plus unplaced parameters both land in More; a hosted layout without v2 features still
  writes v1.
- `Tests/UI/Graph/CardBody/CardBodyGoldenTests.cpp` (built): every card's size, every child's kind,
  bounds, visibility, title, tooltip and focus order, and every jack centre, against one file per type,
  `Tests/fixtures/card-body/<Type>.golden` (the type name with every run of other characters made one
  "-"), captured from the card before `CardBody`. `CARDBODY_WRITE_GOLDEN=1` rewrites them all, a
  comma-separated list of types only those; every type has its file and no file is stray.
- `Tests/UI/Graph/CardBody/CardBodyConditionsTests.cpp` (built): a dim greys the control and its caption
  and keeps its bounds; an LFO Rate / Sync Rate swap on the Sync switch keeps the card's and a
  neighbour's bounds; swapped-out items are never in More; a `visibleWhen` section grows the card,
  pushes a neighbour and gives it back; a code dim rule follows its predicate and comes only with the
  code default; choice and bool conditions match value strings and "true"/"false".
- `Tests/UI/Graph/CardBody/CardBodyFooterTests.cpp` (built): the footer row places a Poly pill, a
  horizontal Level fader in one row under the body and above More, with Show Scope a header chip, never in the row; a card
  without a footer has no Show Scope row; the Filter keeping its picture icons with a footer; and the
  size estimate equals the real card for layouts with a swap, conditional sections, More and a footer.
- `Tests/UI/Graph/CardBody/CardBodyLayoutTests.cpp` (built: order, measure == apply, estimate, More
  row, no height change on a knob drag): automatic layout reproduces today's order and
  heights for every type without a code default; each code default builds with no missing
  `paramId`; measure and apply agree; a `show` swap and a `dim` rule change no height;
  `estimateModuleSize` matches every library type.
- `Tests/UI/Graph/CardBody/DefaultLayouts/WavetableDefaultLayoutTests.cpp` (built): the five tabs in
  order as one strip, Position and Warp pinned on every tab, Pan on Tune and Sync In on Phase, a tab
  switch that moves nothing outside the tab's own controls (card, jacks, pinned controls, chrome,
  footer), only the pinned knobs taking their jacks, the estimate equal to the real card with measure ==
  apply on every tab, the strip's keys and accessibility, the tab kept per card and never saved, and the
  layout editor listing the tabs and hiding, moving and renaming within them. The family files beside it
  pin each family's designed layout the same way.
- `Tests/UI/Graph/CardBody/CardBodyBindingTests.cpp` (built for knob, toggle and choice) and
  `CardBodyLoadTests.cpp` (project load with stored layouts and LFO/ADSR macro members): every widget kind drives its parameter,
  registers for MIDI Learn and accepts the modulation-amount gesture; a hidden parameter keeps its
  value, stays in `graphToJSON`'s `params`, and takes a cable dropped on the More row (real
  synthesized drag).
- `Tests/UI/Graph/CardWidgets/CardFaderTests.cpp` (built): drag, Shift-fine, reset, keyboard steps,
  right click, the design-system sizes (software-image paint), learnable and a modulation target on a
  card, a real cable drop, Alt-drag and bar-drag adjusting the amount, the modulation bar's pixels.
  `CardSegmentedSwitchTests.cpp` and `CardStepperTests.cpp` beside it (built): keys, clicks,
  accessibility roles and titles, one undo step on a card, a right click opening the control menu.
- `Tests/UI/Graph/CardBody/CardBodyWidgetKindTests.cpp` (built): the plan honours or falls back per
  widget, each kind's size, measure == apply with a never-built plan, no value change resizes the card,
  and the automatic layout written out builds the same card on every library type.
- `Tests/UI/Graph/CardBody/CardLayoutQuickEditTests.cpp` (built): the real right-click path (a
  synthesized right click on a real card control, the item picked from the menu the card built) for
  Hide from card, Show on card, Show as fader / Show as knob with make-room, and one undo each.
- `Tests/AI/CardLayoutTrustTests.cpp`: `cardLayout` round-trips on the trusted path and through a
  node-preserving undo (`applySnapshotPreservingNodes`); untrusted apply ignores it; `.agsnip` on disk drops it; the in-app
  clipboard keeps it; not in `getPatchSchema()`.
- `Tests/UI/Graph/CardLayoutEditor/` (built): `CardLayoutEditorBuiltInTests.cpp` opens the editor
  through the real right-click path (a control's menu and the module menu) and covers tick, rename,
  widget choice (only suitable kinds), + Add group with a header row on the card and measure == apply,
  a real drag across a group header, search, one undo step per change (and none for a session that
  changes nothing), Apply to all clearing the override in its step with another Filter re-laid out,
  a per-type default written elsewhere rebuilding only that type's cards, presets and reset;
  `CardLayoutEditorKeyboardTests.cpp` a keyboard-only session, the rebindable keys and the
  accessibility audit with no gaps; `CardLayoutEditorModelTests.cpp` the working model in both modes.
  The hosted source keeps `Tests/UI/Graph/PluginKnobPicker/` (search, tick, reorder, label, scope,
  presets, reset, touch-to-add, the entry points).
- `Tests/UI/Graph/CardLayoutEditor/OnCard/` (built): `OnCardLayoutMathTests.cpp` snapping (4 px, centres,
  Cmd), pushing (shortest way, clamped, cascading, a flush neighbour left alone) as pure functions, with a pushed cell returning home (`returnHome`), and the rows (rows from y overlap, insert and wrap, out and back, new row, repack after a resize, an emptied row closing up, a displaced cell returning to its row, never overlapping, and a row of boxes that fit the width flush taking one more whichever way it is spaced);
  `OnCardEditorDragTests.cpp` also has the row model through the real handlers: out of a row and back, a new row with its guide, a drop into a full group, the commit equal to the last preview, a style change repacking in one undo step, the ADSR's Sustain knob dragged back into the stage row bringing Release with it (five boxes on one row inside the card), a row left empty closing up, a cell being its box, and a positioned group being no taller than the flowing one;
  `OnCardEditorTests.cpp` opens the editor through the real module and control menus over a Filter with
  one titled, tooltipped outline per control, free placement leaving every control where it was, the
  overlay following the rebuilt card, closing and a vanished module, and the accessibility audit with no
  gaps; `OnCardEditorDragTests.cpp` real mouse events: a 60 px drop writing positions, the widget following
  the pointer, guides and Cmd, a drop onto a neighbour, a pushed neighbour coming back to its rect when the control is dragged back, Esc mid-drag, a third knob joining a row of two on the saved Osc 1 layout; `OnCardEditorGroupTests.cpp` a hidden control added back to its own group, a drag between groups with its undo, and the Filter's Cutoff dropped on the Level, Pan and Resonance rows plus a walk of every built-in card's control dropped on every other group's first row; `OnCardEditorHideDragTests.cpp` the drop zone, a release below the card hiding (and its undo), moving back up, Esc below; `OnCardEditorKeyboardTests.cpp` the
  nudge (1 px, Shift 8 px, one write), Backspace and Delete removing a control, Esc, Return and the actions; `OnCardEditorSessionTests.cpp` Done keeping per-change steps, Cancel restoring the opening layout as one more
  step; `OnCardGroupMoveTests.cpp` the group plan as pure functions, `OnCardGroupMoveEditorTests.cpp` the oscillator's Unison dragged below Output through the title row's mouse events (one write, controls keep their place, nothing overlaps, the plan the drag held equals the write, one Cmd+Z, and the title gliding back on undo and redo), Alt+Up/Down, Esc and the hover and hit areas, `OnCardGroupRenameTests.cpp` double-click, Return and the menu opening the inline editor (Return keeps, Esc cancels, empty reverts, one undo each); `OnCardEditorUndoTests.cpp` Cmd+Z/Cmd+Shift+Z with the editor open (one change at a time, repeated, past the
  module add, and the glide back). Motion is off in them
  (`setReducedMotionForTest`); the glide and fades need a window and are not exercised headless.
- E2E (built, `CardLayoutEditorE2ETests.cpp`): add a Filter, hide Drive, rename Cutoff to Freq, make
  Level a fader, save (`graphToJSON`), reload into a fresh canvas (`applyJSONToGraph`, trusted), and
  the card matches; Apply to all and a Filter added later shows it.

---

## Docs Updates

When each part lands, in the same PR: this doc's **Status** line and the section it built;
[module-card.md](module-card.md) (body layout, measured heights, footer, More row);
[plugin-card-layout.md](../control/plugin-card-layout.md) (shared editor, v1/v2 writing rule);
[patch-format.md](../ai/patch-format.md) (the `cardLayout` node field);
[visualizers.md](visualizers.md) (new views: LFO shape, gain reduction);
[modules.md](../modules/modules.md) and [fx-modules.md](../modules/fx-modules.md) for any parameter
added; `Source/UI/CLAUDE.md` for the `CardBody` invariants (bindings unchanged, no height change on a
value); [macros.md](../macros/macros.md) when the custom module lifts its limits; and the design
system's component list for every new widget.

---

## Related

- [module-card.md](module-card.md) — card geometry today · [layout.md](layout.md) — make-room
- [plugin-card-layout.md](../control/plugin-card-layout.md) — `CardLayout` v1 and the picker
- [macros.md](../macros/macros.md) — the container a custom module builds on
- [patch-format.md](../ai/patch-format.md) — the trusted/untrusted apply paths
