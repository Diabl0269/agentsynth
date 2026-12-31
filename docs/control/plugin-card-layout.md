# Plugin card layout — which hosted-plugin parameters show as knobs

A hosted VST3/AU plugin's module card today shows **no parameters** — only "Open Editor". This doc
decides how a user picks the parameters a plugin card shows as knobs, how that choice is scoped
(this instance vs. every instance of that plugin), how it is saved as presets, and why the
data type it introduces — `CardLayout` — is the seed of the "edit any module's layout" feature,
now built on the same editor (see [Future: editing any module's layout](#future-editing-any-modules-layout-built)
and [module-card-layout.md](../layout/module-card-layout.md#editing-a-layout)).

**Status:** built. The data layer (FRO126): `CardLayout`, the precedence resolver, the automatic
default, `PluginCardLayoutStore`, the per-instance `"cardLayout"` extra-state key and its undo seam.
The card unit and `HostedParameterAttachment` (FRO128), described in
[Card rendering as built](#card-rendering-as-built-fro128). The picker (FRO132), described in
[Choosing knobs as built](#choosing-knobs-as-built-fro132) -- touch capture has both a gesture
path and a burst-filtered value-change fallback (FRO241). Add by moving a control in the plugin (FRO653),
described in [Add by moving a control in the plugin](#add-by-moving-a-control-in-the-plugin). MIDI Learn / Forget / Edit assignment and
"Automate..." on a plugin-card knob (FRO137), described in
[Interaction with Controllers and automation](#interaction-with-controllers-and-automation).

---

## Today

- `HostedPluginModule` (`Source/Plugin/Hosting/`) owns a `juce::AudioPluginInstance`. The
  instance's parameters are `juce::HostedAudioProcessorParameter`s (a sibling hierarchy to
  `RangedAudioParameter`: no `NormalisableRange`, native domain always 0..1, text via
  `getText`). The module's own `getParameters()` holds only `muted`.
- `HostedPluginModule::getInstanceParameters()` returns `{index, paramId, displayName}` per
  parameter — `paramId` is the plugin's stable id or a synthetic `"legacy:<index>"` — built for
  the automation lane picker. `findInstanceParameter(paramId)` /
  `findInstanceParameterByIndex` / `getInstanceParamIndexFallback` back
  `synth::resolveLaneParameter`'s hosted rules (exact id → index hint rescue → drift orphans).
- Before FRO128, `ModuleComponent::createControls()`'s `HostedPluginModule` branch built one "Open
  Editor" button and nothing else; it now calls the card unit described below. Per-type card units already exist as the precedent for a bespoke body
  (`ModuleComponentEQCard.cpp`, `ModuleComponentEnvelopeCard.cpp`, `ModuleComponentWavetable.cpp`).
- Plugin identity for persistence is `PluginIdentity {format, name, uid}` (no path), carried in
  the node's extra state with the plugin's opaque state blob; extra state is applied on the
  **trusted path only** and `HostedPlugin` is never authorable by a model
  (`AIStateMapper::kNonAuthorableModuleTypes`).
- There is **no per-plugin-type store** anywhere: `PluginScanService` persists only the scan
  list and blacklist (`UserSettings::kPluginScanListSettingKey`).

---

## Goals

1. A plugin card shows a **small, chosen set of its parameters as ordinary knobs** (and toggles /
   choice combos where the parameter is discrete), bound live in both directions.
2. Choosing is **simple**: tick parameters in a searchable list, or **touch them in the plugin's
   own editor** and they appear (Ableton "Configure").
3. The choice can apply to **this instance only** or to **every instance of that plugin**
   (Bitwig device pages / "save as default"), and can be **saved and loaded as named presets**.
4. Those knobs are first-class: MIDI Learn, automation lanes and undo treat them exactly like a
   built-in module's knobs.
5. A sensible default exists before anyone chooses anything.

---

## The `CardLayout` type and where a layout comes from

```text
CardLayout
  version : 1
  slots[] : Slot
Slot
  paramId : string          // the hosted parameter's stable id (or "legacy:<index>")
  indexHint : int           // captured at creation, the same rescue rule as an automation lane
  label   : string | null   // user override; null = the parameter's own name
  kind    : knob | toggle | choice | auto   // auto = derived from the parameter (isDiscrete/isBoolean/getNumSteps)
```

`CardLayout` is a plain value type in `Source/Modules/CardLayout.h` (Core), deliberately
**not** plugin-specific — [Future: editing any module's layout](#future-editing-any-modules-layout-built) reuses it for built-in modules. A hosted card's live layout is
resolved by precedence, first hit wins:

1. **Per-instance override** — the node's extra state, key `"cardLayout"` (next to the plugin
   identity and state blob). Trusted path only, like everything in extra state; scrubbed by
   `HostedPluginModule::getExtraState` when writing an untrusted-apply-carrying format is never
   a concern because the key is simply absent from provider output.
2. **Per-plugin-type user default** — a file
   `<settings>/PluginCardLayouts/<format>-<uid>/default.json` (uid is the stable plugin
   identifier; the plugin's name is stored inside for the picker's display). Presets are
   sibling files `<name>.json` in the same directory.
3. **Automatic default** — the first **8** parameters of the instance for which
   `isAutomatable()` is true, skipping `getBypassParameter()` and any parameter whose name is
   exactly "Bypass". Never persisted: it is recomputed, so a plugin update that reorders
   parameters just yields a different automatic set rather than a stale file.

The automatic default (rule 3) is **shown** on the card as knobs before the user chooses
anything — there is no separate "unconfigured" state distinct from "showing the automatic set"
(the automatic default is always shown, never a separate blank state). The "empty layout" case (Open Editor + the add-controls split button as the
whole card body) therefore only occurs when the plugin has no automatable parameters at all.

A slot whose `paramId` no longer resolves on the live instance is **hidden from the card
entirely**; the picker instead shows a line, *"N parameters missing in this plugin version"*,
listing them, and they are dropped from the layout the next time the user saves it — the same
"degrade visibly, repair explicitly" rule as automation lanes, except the "visibility" half of
that phrase now lives in the picker's missing-params line, not in a greyed knob on the card.

A layout's slot count is uncapped in the model; the card shows them in the ordinary knob grid
(the card body's run layouts in `CardBodyGeometry.cpp`, width buckets from [`layout/module-card.md`](../layout/module-card.md#width-buckets)),
growing the card's height like any module with many parameters. An empty layout shows the "Open Editor" button and the add-controls split
button as the whole body.

---

## Data layer as built (FRO126)

- `Source/Modules/CardLayout.{h,cpp}` (Core): `CardLayout`/`CardSlot`, `toVar`/`fromVar`
  (`ParseStatus::UnsupportedVersion` for a newer file, `Malformed` for anything else, including a
  slot with no `paramId` or an unknown `kind` — refused whole, never partly loaded), and
  `deriveSlotKind` / `effectiveSlotKind`.
- `Source/Plugin/Hosting/HostedPluginCardLayout.{h,cpp}` (AppUI, beside the store):
  `resolveHostedCardLayout(node, store)` returns a `ResolvedCardLayout` — the source
  (`Instance` / `PluginDefault` / `Automatic`), the layout as stored, and each slot bound to its
  live parameter. Binding goes through `resolveLaneParameter` itself, so a slot rescues and orphans
  exactly like an automation lane. An override or stored default that does not parse is skipped, not
  fatal, and left untouched. While no instance is live a slot is *unresolved*, not orphaned (the
  plugin may still be loading); `layoutWithoutOrphans()` is what a save writes.
- `Source/Plugin/Hosting/PluginCardLayoutStore.{h,cpp}` (AppUI): one directory per plugin,
  `<format>-<uid>` (a uid of 0 falls back to `<format>-name-<name>`), holding `default.json` and
  `<preset>.json`. Each file is the layout plus the plugin's identity, so the picker can show a name
  for a plugin that is not loaded. `default` is a reserved preset name, compared case-insensitively.
  The `Listener` fires after `setDefault` / `clearDefault` only, never for presets.
- Per-instance override: `HostedPluginModule::getCardLayoutOverride` / `setCardLayoutOverride`
  (stored as opaque JSON, so the module needs no knowledge of `CardLayout`), in
  `HostedPluginModuleCardLayout.cpp`.
- Undo: `AppUndoManager::recordNodeExtraStateChange` takes before/after **layout-only patches**
  (`HostedPluginModule::makeCardLayoutPatch`), never a full `getExtraState()` — that carries the
  plugin's state blob and would make undo re-load the plugin.

---

## Rendering: `ModuleComponentHostedPluginCard.cpp`

A per-type card unit (the EQ/Envelope precedent), taking the `HostedPluginModule` branch **out** of
`createControls()` rather than growing it (that function is at the function-size ratchet ceiling —
`Source/UI/CLAUDE.md`). Per resolved slot it creates the same widget the generic path would for that
kind (rotary `juce::Slider`, `ToggleButton`, `ComboBox` from the parameter's value strings), labelled
with `label` or the parameter's name, and binds it with a **`HostedParameterAttachment`**
(`Source/UI/Graph/ModuleComponent/HostedParameterAttachment.h`):

- slider range 0..1 normalised; text via `param.getText(value, 1024)` / `getValueForText` (not a
  max length of 0: the VST3 wrapper truncates to it and would return an empty string). Some plugins ignore
  the value asked about and describe where the parameter is, catching up only a moment after a change, so the
  number is read again for 0.2 s after each one;
- a combo's items are `getAllValueStrings()` (or, for a slot forced to Choice on a parameter with none,
  its steps when there are 2..64) and index `i` of `N` items is normalised `i / (N - 1)` — the item
  count, never `getNumSteps()`, which is `0x7fffffff` for a parameter that does not override it;
- writes: `beginChangeGesture` / `setValueNotifyingHost` / `endChangeGesture` on the hosted
  parameter. A drag is one gesture; any other change (typed text, a click, a wheel notch) wraps its own
  begin/end pair around its single set;
- reads: an `AudioProcessorParameter::Listener` **per bound parameter** (not an instance-wide
  `AudioProcessorListener`) whose `parameterValueChanged` may arrive on any thread and only stores the
  value and triggers an `AsyncUpdater` (the `HostedPluginModule::InstanceListener` idiom); the widget is
  updated from `handleAsyncUpdate` with `dontSendNotification`, so a widget-driven write never echoes.
  Automation writes a hosted parameter with a plain `setValue` that no listener hears, so
  `ModuleComponent::reflectParameterValue` also feeds the attachment that owns the parameter.

### Card rendering as built (FRO128)

- **What is drawn.** Every slot whose parameter resolves. An **orphaned** slot, and a slot with no live
  parameter yet (the plugin is still loading), renders nothing; only the picker will mention them. Each
  widget is added to the card's existing `sliders` / `comboBoxes` / `toggles` arrays (with a null entry
  in the index-parallel `sliderParams` / `comboParams`: a hosted parameter is not a
  `RangedAudioParameter`), so the generic layout places them and the card grows like any many-parameter
  module; after a rebuild the card re-measures and asks the canvas to accept the new size
  (`refreshPortLayout`). Component ids are `hostedKnob:<paramId>` / `hostedToggle:` / `hostedChoice:`.
  A Choice slot with fewer than two entries is drawn as a knob.
- **Chrome.** One row at the top of the body, each half of the narrow band: **Open Editor** and the
  add-controls split button (id `addControls`, `synth::ui::SplitButton`, the same one the mod dot panel
  uses). Its list half (icon only, id `addControlsFromList`) fires
  `ModuleComponent::onChooseKnobsRequested`, which opens the picker; its hand half (id
  `addControlsByMoving`) toggles [Add by moving a control in the plugin](#add-by-moving-a-control-in-the-plugin).
  With no automatable parameters the two controls are the whole body.
- **Snapshots.** The header has the [Snapshots button](../modules/snapshots.md#a-hosted-plugins-card), off while no plugin
  is loaded. While snapshots drive a parameter, `SnapshotKnobDisplay` writes its control and the attachment does not.
- **Rebuild triggers.** The instance going live (a card is built before an async load publishes, so it
  starts with the buttons only), the per-instance override changing (`HostedPluginModule::onCardLayoutChanged`,
  a single slot the card owns), and `PluginCardLayoutStore::Listener::layoutChangedForPlugin` for this
  module's identity. The store is owned by `MainComponent` (declared before the `GraphEditor`) and
  injected with `GraphEditor::setPluginCardLayoutStore`; a null store is fine (`resolveHostedCardLayout`
  accepts one).
- **Undo.** Hosted parameters are **not** routed through `ModuleComponent::parameterGestureChanged`: it
  keys on an `int` index into the module's own parameter array, where a hosted index 0 would collide with
  `muted`. The attachment forwards every gesture on its parameter (the card's own widget, the plugin's
  editor, a controller) to `ModuleComponent::handleHostedGesture`, which captures the graph at the first
  start and pushes the snapshot at the last end: one begin/end pair, one undo step, and overlapping
  gestures still make one.
- **MIDI Learn and Automate (FRO137).** Every slot's widget registers with `ModuleComponent`'s MIDI
  Learn registry via `registerHostedMidiLearnable` (the hosted counterpart to `registerMidiLearnable`,
  which takes only a `RangedAudioParameter*`), and gets a mouse listener the same way a generic
  auto-UI control does, so right-click reaches `ModuleComponent::mouseDown` at all. A knob's
  right-click menu is "Automate '<Param>'" (mirroring a built-in knob's own menu) plus the shared
  MIDI Learn block; a toggle/choice control gets MIDI Learn only. See
  [Interaction with Controllers and automation](#interaction-with-controllers-and-automation).

### Instance lifetime and unbinding

An attachment holds a listener on a parameter that belongs to the plugin instance, so it has to be
removed **before** that instance is freed. `HostedPluginModule` gained a multi-observer for the two edges
of `hasInstance()`, `HostedPluginModule::InstanceObserver` (`hostedInstanceGone` / `hostedInstanceLive`),
fired from the same two sites as `onInstanceChanged` and with the same ordering guarantee: the gone edge
fires while the instance is still alive and before `reapRetired()` can free it, and the module's
destructor fires it too, before it frees the instance. A poll could not win that race. The card is the
observer (`ModuleComponent::HostedCardBinding`): gone unbinds every attachment synchronously and empties
the body, the snapshots' display included (the re-measure is deferred one loop turn, because a node delete fires this edge from the
module's destructor with the node already out of the graph); live rebuilds from `resolveHostedCardLayout`.

`detachFromProcessor` leaves the observers first and unbinds, reaching the module only through a
`WeakReference`; if the module or the bound instance is already gone the attachments are abandoned rather
than detached, so no freed parameter is ever touched. Which paths reach which half:

- Load, New Patch, AI apply, and the undo/redo fallback: `GraphEditor::detachAllModuleComponents` calls every
  card's `detachFromProcessor` before the nodes are freed; an ordinary undo/redo that frees nodes calls it on
  just those nodes' cards (`GraphEditor::detachModuleComponentsFor`), also before they are freed;
- `deleteSelection`, `requestDeleteModule`, `replaceModule` ("Replace with..."): these fire
  `onBeforeDetachAllModuleComponents` (the mixer's seam) but free the node **before** the card is torn
  down in `updateComponents()` and do not call the card's `detachFromProcessor` first; the module's own
  gone edge, fired from its destructor, is what unbinds the card there.

---

## Choosing knobs

Entry points: the **Add from list** (list icon) half of the split button on the card body (next to Open Editor)
and **Edit Layout...** in the card's right-click menu (`buildModuleContextMenu`). It opens `PluginKnobPicker`
(`Source/UI/Graph/PluginKnobPicker/`), a popover anchored to the card:

```text
┌ Knobs for "Serum" ──────────────────────────────────────────────┐
│ Apply to:  (• This instance)  ( All Serum instances )           │
│ Preset:  [Default ▾]  [Save as…] [Delete] [Reset to automatic]  │
│ ┌ search ─────────────┐                                          │
│ │ filt                │                                          │
│ └─────────────────────┘                                          │
│  ☑ Filter Cutoff        ≡     label: [Cutoff   ]                 │
│  ☑ Filter Resonance     ≡     label: [          ]                │
│  ☐ Filter Drive                                                  │
│  ☐ Filter Type                                                   │
│  …  (all 512 parameters, checked ones first, drag ≡ to reorder) │
└──────────────────────────────────────────────────────────────────┘
```

- **Apply to** decides which store the picker edits: *This instance* writes the node's
  `"cardLayout"` extra state (undoable via `recordParameterChange`-style snapshot of the node's
  extra state — a new `AppUndoManager::recordNodeExtraStateChange`); *All <plugin> instances*
  writes `default.json` for the type and **clears** this instance's override so it follows the
  default. Every open instance of the type without an override re-resolves and rebuilds its
  card (a `PluginCardLayoutStore::Listener` broadcast on the message thread).
- **Preset** lists the type's saved layouts; *Save as…* names the current slot list; loading a
  preset copies it into whichever scope *Apply to* selects; *Reset to automatic* removes the
  chosen scope's layout so precedence falls through.
- Changes apply live to the card as they are made (no OK button); closing the popover keeps
  them.

### Add by moving a control in the plugin

The hand half of the card's split button (tooltip *Add by moving a control in the plugin*, screen-reader name
the same, with *, on* while it is on) turns on a mode: the plugin's own window opens, and each control the user
moves or clicks there is added to the card. **No popover is built**, so nothing covers the plugin's controls. It
stays on, with the hand half lit, until it is turned off by **Done** on the window's tab, **Esc** (focus in the
plugin window or in the card), the hand half again, or closing the plugin window; all four un-light the hand
half. The mode also ends when the plugin instance goes away (an unload or a swap).

- **What is added.** A parameter that reports a **gesture start** on the instance
  (`parameterGestureChanged(index, true)`) is added at once -- a gesture is always a deliberate touch. For a
  plugin that never emits one, a **value-change fallback** (FRO241) also counts: a `parameterValueChanged` on a
  parameter NOT already on the card is a fallback candidate, but it is **debounced against a burst** --
  candidates are collected for 200 ms from the first one, and only committed once that window closes
  *without* exceeding 3 distinct parameters (an automation sweep or a preset load can move many parameters
  near-simultaneously; a deliberate touch moves one, or a couple in quick succession, not four-plus). A value
  change on a parameter already on the card is ignored outright. One known remaining edge: nothing
  distinguishes the plugin editor's own touch from some other in-process code calling
  `setValue`/`setValueNotifyingHost` on a not-yet-added parameter for an unrelated reason. Each add is
  `HostedCardLayoutSource::showParameter` (scope "This instance"), one undo step.
- **The tab.** While the mode is on, `HostedPluginEditorFrame` (the window's content) grows a thin strip above
  the plugin's editor, holding **Adding controls** and a **Done** button (name *Done adding controls*, tooltip
  naming Esc, keyboard reachable with the accent focus ring). The strip grows the window rather than covering
  the plugin: the editor keeps its size and sits below it. The tab slides down from the window's top edge over
  190 ms with `easeOutBack` (a small bounce) and back up over 120 ms with `easeInCubic`; it lands at once when
  the window is not on screen or under Reduce Motion ([Motion rules](../layout/animation.md#motion-rules)).
- **Wiring.** `ModuleComponent::setPluginTouchToAdd(bool)` owns the mode: it creates `PluginTouchToAdd`
  (`Source/UI/Graph/PluginKnobPicker/`, the touch capture mapped onto the card's layout), which opens the editor
  window through `GraphEditor::onOpenPluginEditorRequested`, then tells the owner through
  `GraphEditor::onPluginAddingControlsChanged` to show the tab (`HostedPluginWindowManager::setAddingControls`).
  The way back is `HostedPluginWindowManager::onAddingControlsEnded` (Done, Esc in the window, or closing it),
  which `MainComponent` forwards to `GraphEditor::endPluginAddingControls`, turning the mode off on the card; the
  card then hides the tab the same way, so the card is the single source of truth.
- **Esc** is handled directly (`HostedPluginEditorWindow::keyPressed`, `ModuleComponent::keyPressed`), like
  "Pick on canvas" on the mod dot panel; it is not a rebindable shortcut.
- The card's right-click **Add control from plugin window...** (enabled once the instance is live) starts the
  same mode.

### Add to card from the plugin window

Two more ways in, for a parameter the user is looking at:

- **Right-click a control in the plugin's own window.** A VST3 plugin that supports host context menus
  asks the host for one with the control's `ParamID` (`IComponentHandler3::createContextMenu`). The
  stock JUCE host ignores that id, so the build carries a small JUCE patch
  ([`docs/development/juce-patches.md`](../development/juce-patches.md)) that appends app items to the
  plugin's own. `HostedPluginModule` registers itself on every VST3 instance it publishes
  (`registerParameterContextMenu`) and forwards the menu to its `onParameterContextMenu` slot, which the
  card's `HostedCardBinding` owns and clears on shutdown. The item comes from
  `appendAddToCardMenuItem` (`Source/UI/Graph/PluginKnobPicker/HostedParameterCardMenu.cpp`):
  **Add to card** when the parameter is not on the card, a disabled **On the card** when it is, nothing
  for an id the instance does not have. Choosing it calls `HostedCardLayoutSource::showParameter`, the
  same model edit and `apply` the picker's tick makes (scope "This instance"), so the card rebuilds and the
  change is one undo step. Only VST3 plugins that request a context menu for the control get the item; AU
  and plugins that draw their own menus do not.
- **Add control from plugin window...** on the card's right-click menu (hosted cards only, enabled once the
  instance is live) starts [Add by moving a control in the plugin](#add-by-moving-a-control-in-the-plugin),
  the same as the hand half of the split button.

### Choosing knobs as built (FRO132)

The picker is the shared card layout editor ([module-card-layout.md](../layout/module-card-layout.md#editing-a-layout)),
`CardLayoutEditorComponent` (`Source/UI/Graph/CardLayoutEditor/`: chrome, rows, keys, the reorder drag,
Apply to / presets / reset, one `applyCurrentLayout()` write path) over a `HostedCardLayoutSource`
(the instance's parameters captured once, the extra-state override or the plugin's stored default,
written as the flat v1 slot list). `PluginKnobPickerComponent` (`Source/UI/Graph/PluginKnobPicker/`) is
that editor over the hosted source; `PluginKnobPickerTouchCapture` beside it is the gesture listener +
FRO241's value-change fallback behind [Add by moving a control in the plugin](#add-by-moving-a-control-in-the-plugin). A built-in module's card opens the same editor over its own
parameters; only the hosted source lists unticked rows after the ticked ones and has no groups or
widget choice.

- **Entry points.** `ModuleComponent::showPluginKnobPicker()` (`ModuleComponentHostedPluginCard.cpp`)
  builds the picker and opens it via a `juce::CallOutBox` anchored to the split button's list half
  (`createHostedPluginControls()` wires `onChooseKnobsRequested` to it) or the card's own right-click
  menu item, **Edit Layout...** like every card's (`ModuleComponentInteraction.cpp::buildModuleContextMenu`,
  which offers the picker when the node is a `HostedPluginModule`). The actual
  `juce::CallOutBox::launchAsynchronously` call sits behind a protected virtual,
  `launchCardLayoutEditorCallOutBox`, so a headless test can drive the real
  button-click / menu-click handler without constructing a real top-level window.
- **The row list.** Checked rows (in the layout's own order) first, then the rest in the instance's
  parameter order, both filtered by the live search text against display name. A checked row shows a
  drag handle (reordering is scoped to the checked group only) and a name that a click (or Enter) edits,
  committing on focus-lost/Return; empty text, or the parameter's own name, means no label override,
  matching the card's own fallback.
  Reordering is the shared [reorder drag](../layout/animation.md#reorder-drag): the row under the
  pointer is lifted and follows it, the other checked rows glide aside, and the release commits ONCE
  (one undo step however many rows the row passed); Esc cancels with nothing committed. The handle
  shows the grab cursor.
  Every tick, untick, reorder, or label commit calls the same `applyCurrentLayout()`, which writes
  whichever scope "Apply to" currently names and replays through
  `AppUndoManager::recordNodeExtraStateChange` with a layout-only patch (`HostedPluginModule::
  makeCardLayoutPatch`) -- the same undo shape a knob's own drag gesture already uses.
- **Apply to / presets**, built as designed above, with one simplification: the Preset combo lists
  only the plugin's SAVED presets (`PluginCardLayoutStore::listPresets`) -- there is no separate
  "Default" pseudo-entry in the combo, since "Reset to automatic" already covers falling through to
  the plugin's stored default (or the automatic set) and a combo entry for it would just be a second
  path to the same place. Switching "Apply to" immediately re-applies the picker's current working set
  to the newly selected scope (writing the new scope and, for "All instances", clearing this
  instance's own override), rather than waiting for a further edit -- so the scope switch itself is
  what the design doc's "clears this instance's override so it follows the default" sentence means in
  practice.
- **Touch capture: gesture + value-change fallback (FRO241).**
  `PluginKnobPickerTouchCapture` (owned by the card's `PluginTouchToAdd`) registers a `juce::AudioProcessorParameter::Listener` on every
  parameter of the live instance while armed. Both `parameterGestureChanged` and
  `parameterValueChanged` can arrive on ANY thread -- INCLUDING the audio thread, since automation
  drives `parameterValueChanged` from `processHostBlock` -- so every callback only queues, cheaply and
  without allocating, and calls `triggerAsyncUpdate()`; `onParameterTouched` is invoked only from
  `handleAsyncUpdate()`, on the message thread, exactly like `HostedParameterAttachment` and
  `HostedPluginModule::InstanceListener` already do for their own hosted-parameter callbacks. A gesture
  is reported immediately, same as v1. A value-change candidate goes through the owner's
  `isParameterAlreadyInLayout` check first (a value change on a parameter already checked is filtered
  out before it can even open a window), then into the **burst window**: the first surviving candidate
  starts a 200 ms `juce::Timer`; every candidate arriving before it fires joins the same window; more
  than 3 distinct parameters marks the window exceeded. The timer firing is the only thing that commits
  or discards a window -- `handleAsyncUpdate` only ever accumulates candidates into it. The
  audio-thread intake itself (`parameterValueChanged`) is a fixed-size array (`kMaxPendingValueChanges
  = 32`) guarded by a `juce::SpinLock`, never a heap allocation; an intake overflow marks the current
  window exceeded rather than trying to recover which indices were dropped. Arming also asks the owner
  to open the plugin's editor (the same `onOpenPluginEditorRequested` the card's own "Open Editor"
  button uses, which is idempotent if it is already open); disarming cancels any queued gesture, any
  queued value-change intake, and any open burst window, all before `setArmed(false)` returns.
  Tests exercise the burst filter with a **forced-close test seam**
  (`forceBurstWindowCloseForTest()`, which invokes the same `timerCallback()` a real 200 ms tick
  would) rather than sleeping past the real window -- the practical equivalent of an injectable clock
  here, since the window's own deadline is entirely owned by `juce::Timer` and nothing else reads
  wall-clock time.
- **Missing parameters.** A slot loaded from the resolved layout (or a preset) whose `paramId` does
  not match any of the instance's current parameters gets no row and no checkbox; the picker instead
  shows a "N parameters missing in this plugin version: ..." line naming them. The very next apply
  (any tick, reorder, label, scope switch, or preset load) writes only the resolvable slots, so the
  missing ones are dropped from storage at that point -- "dropped on next save" in practice means
  "dropped the moment the user touches the picker again," since every gesture here already applies.
- **Tests:** `Tests/UI/Graph/PluginKnobPicker/PluginKnobPickerTests.cpp` (the row list, scope,
  presets, missing parameters, entry points, and the gesture path), plus the sibling
  `PluginKnobPickerTouchFallbackTests.cpp` (FRO241's burst filter: a single value change past the
  window, 3-distinct-all-added vs. 4-distinct-none-added, an already-in-layout candidate ignored, the
  off-thread hop, gesture-and-fallback coexisting, and disarm cancelling a pending window) -- both
  against the same `StubPluginInstance` fake the FRO126/FRO128 tests use.

---

## Outputs panel

A plugin with more than one output bus (a drum sampler, Maschine) gets an Outputs panel instead of the card header's Dual I/O flip; a plain 2-out plugin keeps the flip. The routing button (the same fork icon, at the same place) and the card's right-click item "Outputs..." open it through `launchPopover` (a `PopoverSlot` held by `HostedOutputsStrip`, so the button toggles it).

- **Panel** (`Source/UI/Graph/HostedOutputs/HostedOutputsPanel.*`): one row per bus with a Show switch (the shared `SwitchGlide`; the main bus is locked on), the plugin's own bus name, its channel range, and a Joined | L/R `CardSegmentedSwitch` on 2-channel buses (the main bus joins and splits through Dual I/O). Footer pairs: Show all / Main only and Join all / Split all. Up/Down walk the rows, Space or Return toggles Show, Esc closes. It re-reads on undo (`AppUndoAware`).
- **One undo step per action.** `editHostedOutputs` snapshots the cables, runs the edit inside one `recordStructuralChange` and retracts the cables that went. Hiding an output removes its cables in the same step, so one Cmd+Z brings the output and its cables back. A footer action that would change nothing records nothing.
- **Fold line** (`HostedOutputsStrip`, `OutputFoldLine`): under the main jacks the card shows "+ N more outputs"; the plus turns into a minus as it opens. It is a Tab stop (Enter or Space toggles, with a focus ring), has a title and a tooltip, and toggling it is one undo step. Folded, the cables of shown aux outputs leave from the dot at the line's right end and a folded jack takes no new cable; expanded, every switched-on output shows on its own row. The fold persists in the module's extra state.
- **Motion.** `getPortCenter` asks the strip where an aux jack is. Each aux jack carries its own row and alpha, so showing, hiding, folding and undo glide and fade through `AnimationDriver` (160 ms in, 110 ms out, Reduce Motion and Animations Off honoured), the cable ends follow through `getPortCenter`, and the card grows to its final height once.
- The macro "Configure I/O" dialog does not reuse the switch: it edits the ports of a macro (name, colour, shape, order), which are not a plugin's output buses, so there is nothing to show or hide there.

## Persistence

- **Per-instance:** extra-state key `"cardLayout"` on the `HostedPlugin` node, saved with the
  project and with snippets, and restored via `setExtraState` with the rest of extra state --
  `setExtraState` is only ever called from `applyJSONToGraph`'s trusted branch
  (`AIStateMapper.cpp`), so a model can never set it. A **snippet's own** carry/drop of the whole
  `"state"` object (of which `"cardLayout"` is one key) is `includeExtraState`'s call, not
  `trustedPayload`'s -- `SnippetManager::insertSnippet` always applies on the trusted path once
  validation passes; `includeExtraState=false` (the on-disk-drop shape, `GraphEditorCommands.cpp`)
  is what keeps `"state"` out of the JSON in the first place. See
  `Tests/Project/SnippetManager/SnippetManagerCardLayoutTests.cpp`.
- **Per-type default and presets:** JSON files under the settings folder
  (`branding::kSettingsFolderName`), never inside the `PropertiesFile`; the store is an
  app-layer class (`PluginCardLayoutStore`, `Source/Plugin/Hosting/`) injected into the card
  and the picker — Core never reads `ApplicationProperties`. Import/export of a preset is a
  file copy.
- **Versioning:** `CardLayout` is read up to version 2 and a higher version is refused visibly. A layout
  is **written as version 1** unless it uses a v2-only feature (`CardLayout::usesV2Features()`:
  sections beyond one untitled grid, `hidden`, views, conditions, spans, widget kinds beyond
  Auto/Knob/Toggle/Choice, `basedOn`), so a hosted-plugin card, which uses none, stays readable by older
  builds. `layout.slots` remains the hosted card's flat view; `flatSlots()` gives it for a v2 layout.

---

## Interaction with Controllers and automation

Nothing special — that is the point of binding real hosted parameters rather than proxies:

- **MIDI Learn** on a plugin-card knob creates a project assignment targeting
  `(nodeUuid, paramId, indexHint)`, resolved by `resolveLaneParameter`'s hosted rules.
- **Automate** on a plugin-card knob calls the existing `onAutomateParameterRequested` with the
  hosted paramId. `MainComponent::automateParameter` finds no `RangedAudioParameter` for it and
  hands it to the lane picker's own hosted path (`addPluginAutomationLane`), so the lane gets the
  same 0..1 range and `paramIndexHint` as one added from the lane picker.
- A parameter removed from the layout keeps its lanes and assignments — the layout is
  presentation, never a binding.

## Modulating plugin parameters

Any parameter of a hosted plugin can take a mod cable, up to 48 at once per plugin.

- **Drop on a knob.** A cable released on a plugin card knob modulates that parameter, exactly like a built-in
  knob: the ring, the mod dot (same place, same code as every built-in card), Alt-drag on the ring and the Mod
  Matrix row all work.
- **Drop on the card's body.** A cable released on the card but not on a knob opens a search over every parameter
  (`HostedModTargetPicker`): "On the card" first, then "All parameters". The pick is added to the card as a knob
  and the cable lands on it, as one undo step. Escape or a click away changes nothing. The list costs one read of
  the layout however many parameters the plugin has, and the module asks the plugin for each name once
  (`getInstanceParameters` keeps the list until the instance or its parameter info changes).
- **Timeline.** "Add modulator..." on a plugin parameter's automation lane works for any parameter while a slot
  is free.
- **Mod Matrix.** A row's destination picker lists every plugin parameter under "Plugins", whether it is modulated
  or not (`hostedDestinations`, the one list of them; a modulated one says "Modulated"). A pick binds it with the same
  code as a drop on the card's body (`bindHostedModTarget`: knob shown, slot claimed) and re-points the routing as
  one undo step; this is also the keyboard path to a parameter that is not on the card.
- **A saved routing with no knob.** A project saved before a cable always added its knob can hold a routing on a
  parameter that is not on the card. When the project opens and the plugin loads, that parameter gets its knob
  (`ModuleComponent::reconcileHostedModKnobs`, once per publish), so the cable ends on a control. It is written to
  this card's own layout, never the plugin's shared default, and is not an undo step: a knob hidden afterwards stays
  hidden. Test: `HostedPluginCardModTests.cpp`, `ASavedRoutingOnAParameterWithNoKnob...`.
- **The cable's end.** A cable on a plugin knob shows the parameter's short name, without the plugin's, in a small
  pill beside its landing dot (`CableEndName`), so a cable always says which control it drives.
- **Replace with...** Another plugin: each cable follows its parameter id onto the new plugin's slot for it (a
  parameter the new plugin lacks is removed with the toast once it loads). A built-in module: the cables go.
- **The plugin's own window, the card knob and automation** set the **resting value**; the modulation moves the
  parameter around it. The card knob shows the resting value, never the moving one.
- **Plugin replaced or updated.** Cables whose parameter still exists stay; the rest are removed in one undo step
  and a toast says so with an Undo.

### How it works

A plugin parameter has no CV input, so `HostedPluginModule` carries `kMaxModSlots` (48) extra input channels above
its 16 audio ones (`kModChannelBase` = 16; 64 in total, the port limit of a model's patch). The three Snap inputs of
[module snapshots](../modules/snapshots.md#a-hosted-plugins-parameters) sit above them, at 64 to 66. A slot is claimed for a parameter
when a cable needs one (`bindModSlot`), and is an ordinary knob-only `ModulationTarget` from then on: the mod channel
maps to a `ModCV` port whose visible jack index is the raw channel, so no gutter jack appears. A slot with no cable
left is freed by `AudioEngine::releaseUnconnectedHostedModSlots`, run from `removeModRouting` and every
`GraphEditor::updateComponents`, which puts the parameter back at its resting value.

Every block, before the plugin renders, the audio thread (`applyModSlots`, no locks, no allocation) writes
`clamp(base + blockCV)` into each bound parameter. A value different from what it read back after its own last
write was set by something else, and becomes the new base. After any re-sync (a state restore, a new instance) the
read-backs are unknown, so nothing is mistaken for the user turning the control. While snapshots drive the parameter
they write `base` themselves just before, and a value from elsewhere goes to a snapshot instead.

The slot table (`modSlots`: slot, paramId, base) is saved in the node's extra state, so a project reopens with the
resting value, not wherever the LFO happened to be. Undo and redo of a cable restore a node whose plugin is already
live **in place** (`applyStateInPlace`: card layout, slot table, and the plugin's own state only when its bytes
differ) instead of reloading the plugin. A restored parameter the new instance lacks fires `onModSlotsUnresolved`,
which `MainComponent` turns into the cable removal and toast above.

### As built (FRO137)

- **`MidiLearnController::arm`/`assignControl`** (`Source/MidiRemote/MidiLearnController.cpp`,
  `MidiLearnControllerMapping.cpp`) first scan the node's own `RangedAudioParameter`s, exactly as
  before FRO137 (a built-in assignment's JSON stays byte-identical: `paramIndexHint` is left at its
  existing `-1` default). When `paramId` doesn't match one, they fall back to
  `synth::resolveLaneParameter(processor, paramId, -1)` — the SAME resolver an automation lane
  uses — and, only on a successful hosted resolution, capture the live index via
  `synth::captureParamIndexHint` into `Target::Parameter::paramIndexHint`. `buttonLike` comes from
  the resolved parameter's `isBoolean()`/`getNumSteps() == 2`. The engine side needed no change:
  `RemoteEngineReconcile::resolveParameterTarget` already resolves every parameter target —
  built-in or hosted — through `resolveLaneParameter`.
- **`ModuleComponent::MidiLearnableRegistry`** (`ModuleComponent.h`, `ModuleComponentMidiLearn.cpp`)
  generalised its `Entry` to hold a `juce::AudioProcessorParameter*` (the common base of a
  `RangedAudioParameter` and a hosted parameter) plus its own `paramId` string, and a `hosted` flag.
  `add()` (built-in) is unchanged in effect; `addHosted()` is the hosted-card counterpart. **A
  hosted card rebuilds its controls on every layout change** (a new/removed slot, a stored default
  changing, the instance itself reloading) — `clearHosted()` drops every hosted entry, called from
  `unbindHostedPluginCard()` BEFORE the widgets themselves are destroyed, so the registry can never
  hold a dangling `Component*` between one rebuild and the next `addHosted()` call. Built-in entries
  (created once, in `createControls()`) are untouched by it. Every reader (the right-click menu
  lookup, the mapped badge, the armed breathing outline, `collectPickCandidates`) now keys on
  `Entry::paramId` rather than `Entry::param->paramID`, since a hosted parameter has no `paramID`
  member.
- **The hosted card unit** (`ModuleComponentHostedPluginCard.cpp`) gives every slot's widget a
  mouse listener on the card (`addMouseListener(&card_, false)`, the same wiring a generic auto-UI
  slider gets in `createControls()`) — without it a right-click never reaches
  `ModuleComponent::mouseDown` at all, which is why a hosted control was inert to right-click before
  this. A knob's right-click ("Automate '<Param>'" + the shared MIDI Learn block) and a
  toggle/choice's right-click (MIDI Learn only) both route through `showContextMenuHook_`, same as
  a built-in control's menu. The card body's own right-click offers the picker as **Edit Layout...**.
- **Badges and the armed outline** paint on hosted controls the same way as built-in ones — both
  read the same registry, keyed the same way.

---

## Future: editing any module's layout (built)

Built since: right-click → **Edit Layout...** on any card drawn from layout data edits it on the card itself
([module-card-layout.md](../layout/module-card-layout.md#editing-a-layout)); the list editor stays the hosted
plugin's. The rest of this section is
the reasoning it started from. Right-click → **Edit layout…** on *any* module was parked as its
own epic because a built-in card's controls are created by type-specific code, not from data,
and turning that into a data-driven layout is a larger refactor of `ModuleComponent` than this
feature needs. What carries over when that epic starts:

- **`CardLayout` is the type.** For a built-in module a slot's `paramId` is the module's own
  `paramID`; `kind: auto` derives the widget the same way; `label` overrides the name; slot
  order is the grid order; parameters absent from the layout are hidden.
- **The same precedence** (instance override in node extra state → per-module-type user default
  under `<settings>/ModuleCardLayouts/<ModuleType>/` → the type's code-defined layout).
- **The same picker** with "Apply to: this instance / all <Module> modules" and presets.
- A future **focus bank** in Controllers ([`midi-remote.md`](midi-remote.md)) follows a card's slot order.

Bespoke cards (EQ, Envelope, Wavetable, Sampler) are the hard part: their bodies are not a knob
grid, so "edit layout" there means at most hide/reorder of the knobs they *do* expose.

The design for built-in modules is [module-card-layout.md](../layout/module-card-layout.md): it
extends `CardLayout` to version 2 (sections, widget kinds, a hidden list with a "More" row), stores a
built-in module's instance override as a node property rather than extra state, and keeps hosted
cards writing version 1 unless they use a v2 feature. The store is shared: `PluginCardLayoutStore` is
a thin wrapper over `CardLayoutStore` (`Source/Plugin/Hosting/CardLayoutStore.*`), which keeps the
`<root>/<key>/default.json` plus sibling `<preset>.json` logic keyed by a directory name; the plugin root
(`<settings>/PluginCardLayouts/<format>-<uid>/`) is unchanged on disk, and `ModuleCardLayoutStore` is the
second root (`<settings>/ModuleCardLayouts/<ModuleType>/`).

---

## Tests

- `Tests/Modules/CardLayoutTests.cpp`: round-trip, `kind: auto` derivation, orphan slot
  behaviour, precedence resolution with all three sources, automatic default rule
  (`isAutomatable`, bypass skipped, first 8).
- `Tests/Plugin/ModuleCardLayoutStoreTests.cpp`: the same store for the `ModuleCardLayouts/<ModuleType>/` root.
- `Tests/Plugin/PluginCardLayoutStoreTests.cpp`: default/preset files, listener broadcast,
  version refusal. Writing a default clears nothing by itself: dropping instance overrides when the
  user picks "All instances" is the picker's job.
- `Tests/Plugin/HostedPluginTests.cpp`: the `"cardLayout"` key round-trips through the trusted
  extra-state path, a layout-only patch never reloads the plugin, and untrusted apply never sets it.
- `Tests/UI/Graph/ModuleComponent/HostedPluginCardTests.cpp` (FRO128; uses the headless
  `HostedPluginTests` fake instance): slots render as the right widget with the right label, an empty
  layout shows the two buttons, an orphan slot renders no widget, the automatic default / per-instance
  override / stored default each rebuild the card, `HostedParameterAttachment` round-trips value and text
  (slider, toggle, combo at several sizes), a plugin-side change reaches the widget only after the message
  loop runs (from another thread and from the message thread), a widget write does not echo, one gesture
  pair is one undo step, the instance-gone edge fires before anything can be freed, and the card unbinds on
  unload, replace, node delete, `detachAllModuleComponents` and a detach after its node was freed. The picker
  listing an orphan as missing belongs to the picker's tests.
- `Tests/UI/Graph/PluginKnobPicker/PluginKnobPickerTests.cpp`: search, tick/untick, reorder,
  label, scope switch (clears the override and broadcasts), presets (save/load/delete, reset to
  automatic), the touch capture's off-thread -> message-thread hop, missing
  parameters, and the real-gesture entry points (the split button's list half and the context-menu item,
  each through a real click handler with a stubbed `juce::CallOutBox`), plus the "Add to card" item
  (enabled, disabled "On the card", unknown id, module gone, the card's hook and rebuild, one undo step),
  and the add-by-moving mode (the split button's halves, the hand half arming without a popover, a captured
  parameter landing on the card, Done / Esc / the hand again / closing the window each ending it, the tab on
  the editor window appearing and going, "Add control from plugin window..." starting it). The real popup of
  a real VST3 plugin cannot run headless: those tests build the menu through
  `HostedPluginModule::buildParameterContextMenu`, the function the patched JUCE host calls, and invoke the
  item's action; `scripts/tests/juce-patch.test.sh` covers the patch applying. The value-change fallback
  and its burst filter are covered by `PluginKnobPickerTouchFallbackTests.cpp` (FRO241), see
  [Choosing knobs](#choosing-knobs).
- `Tests/UI/Graph/ModuleComponent/HostedPluginCardMidiLearnTests.cpp` (FRO137): hosted controls
  register with `hosted=true` and their own `paramId`; a layout-triggered rebuild leaves no stale
  registry entry; a real right-click on a hosted knob shows "Automate..." + MIDI Learn (and clicking
  Automate fires `onAutomateParameterRequested`), a hosted toggle/choice shows MIDI Learn only, and
  the block is empty when the host never wired `onMidiLearnRequested`.
- `Tests/MidiRemote/MidiLearnControllerHostedParameterTests.cpp` (FRO137): `arm()`/`assignControl()`
  capture `paramIndexHint` for a hosted parameter and leave it at `-1` for a built-in one; a hosted
  boolean arms without crashing; an unresolvable paramId still arms; removing a param from the card
  layout never touches its MIDI assignment or automation lane.
- `Tests/Plugin/HostedPluginLaneTests.cpp` gains: MIDI Learn and Automate from a plugin-card
  knob capture the exact same `paramIndexHint`/live parameter the lane picker's own creation path
  does (`MidiLearnAndTheLanePickerCaptureTheSameParamIndexHintForTheSameParameter`).
- `Tests/Project/SnippetManager/SnippetManagerCardLayoutTests.cpp` /
  `Tests/Project/ProjectBundleCardLayoutTests.cpp` (FRO137): `cardLayout` follows the SAME
  `includeExtraState`/trusted-path rules as every other module's `state` -- carried by the in-app
  clipboard and a trusted insert, dropped by a `.agsnip` on disk and an untrusted insert, and
  round-trips through a full project save/load.
- E2E (`Tests/App/E2EPluginCardWorkflowTests.cpp`, FRO137): add plugin → choose two knobs → save
  project → reload → knobs present → "Apply to all instances" → a second instance shows them too →
  a real right-click MIDI Learn on a hosted knob → a fake CC drives the hosted parameter; and a
  real right-click "Automate" on a hosted knob creates a lane bound to the hosted parameter, through
  the production `onAutomateParameterRequested` wiring.

---

## Related

- [`midi-remote.md`](midi-remote.md) · [`midi-remote-ui.md`](midi-remote-ui.md)
- [`modules.md`](../modules/modules.md#hosted-plugin-module-third-party-vst3--au-hidden) — hosted plugin channel rules · [`modulation.md`](../modules/modulation.md)
  — `resolveLaneParameter`'s hosted rules
- [`layout/module-card.md`](../layout/module-card.md) — knob grid and width buckets
