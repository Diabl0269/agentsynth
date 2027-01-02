# Module base & supporting components

`ModuleBase` — the contract every module implements — and the shared helpers built on top of it: `LayoutUtil`, `ModuleComponent`, `AppUndoManager`, `AppLookAndFeel`/`ThemeManager`.

Part of the architecture docs — start at [`architecture.md`](architecture.md) for the
layer map, signal flow and the index of the other topic docs.

## ModuleBase

`Source/Modules/ModuleBase.h`

Abstract base class for every audio processing unit. Extends `juce::AudioProcessor`.

### ModuleType enum

Every concrete module implements `virtual ModuleType getModuleType() const = 0`. Current values:

```
Oscillator, Filter, VCA, ADSR, LFO, Sequencer, PolySequencer,
MidiKeyboard, PolyMidi, ExternalMidi, Attenuverter,
Delay, Distortion, Reverb, Chorus, Phaser, Compressor, Flanger, Limiter,
ParametricEQ, VoiceMixer, Bitcrusher, PitchShifter, RingModulator, Noise, Math, Sampler, Wavetable,
MacroControl, SampleHold, EnvelopeFollower, Comparator,
AudioInput, TimelineMidiSource, RecordTap, TimelineAudioSource, HostedPlugin,
MacroInlet, MacroOutlet, MacroMidiInlet, MacroMidiOutlet, ChannelStrip, Master, Hardware
```

Everything from `AudioInput` on is an internal-only or singleton node: `AudioInput` (a patch singleton), and `TimelineMidiSource` / `RecordTap` / `TimelineAudioSource` / `HostedPlugin` / the four Macro port types / `ChannelStrip` / `Master` (see [`docs/mixer/mixer.md`](../mixer/mixer.md)), which the module library never offers and a model may never author.

`ModuleType` is consumed by `LayoutUtil::getModuleWidthBucket` to classify modules into width buckets (Narrow / Single / Double) and by `ModuleComponent` for type-safe UI layout switching.

### Node uuid mirror (`setNodeUuid` / `getNodeUuid`)

A graph node's `"uuid"` property (see `AIStateMapper::graphToJSON`) is the app's long-lived node identity — timeline track bindings and automation lanes key on it. It lives in a `juce::NamedValueSet` of `juce::String`s, neither of which the audio thread may touch, so `ModuleBase` **mirrors** it into a fixed `char[64]` the moment it is assigned. `getNodeUuid()` is audio-safe (acquire-load a flag, return the buffer or `""`, never null, no allocation), which is what lets `TimelineMidiSourceModule` `strcmp` itself against a `TimelineSnapshot::TrackInfo::bindingUuid`.

- **Writers are exactly the three places `AIStateMapper` writes the property**: `adoptUuidIfTrusted` (trusted apply), `graphToJSON`'s lazy generation, and `applySnapshotPreservingNodes`. Each calls the shared `mirrorUuidIntoProcessor` helper immediately after `node->properties.set("uuid", ...)`. Add a fourth writer of the property and it must mirror too, or a Track In node silently stops matching its track.
- **The invariant the lock-free read relies on:** the uuid only ever transitions **empty → value**, and only while the node is not yet audio-visible (all three writers run on a node the caller just created, or under the graph callback lock). It is never rewritten to a different value and never cleared, so an audio-thread reader sees either `""` (and does nothing) or the final value — there is no torn intermediate state to defend against.

### ModulationTarget / ModulationCategory

- `ModulationTarget { juce::String name; int channelIndex; }` — describes a modulatable parameter and the audio-buffer channel that carries its CV signal. Returned by `virtual getModulationTargets()`.
- `ModulationCategory` enum: `Envelope, LFO, Oscillator, Sequencer, Filter, FX, Other`. Returned by `virtual getModulationCategory()`.

### VisualBuffer

Modules may opt in to a thread-safe `VisualBuffer` (circular buffer of `std::atomic<float>`) for scope visualization. Enabled/disabled via `enableVisualBuffer(bool)` and accessed via `getVisualBuffer()`.

A module feeds it a block at a time — `pushBlock(samples, n)`, or `pushConstant(value, n)` for an activity LED — never `pushSample` in a per-sample loop. The audio thread is its only writer, so a block publishes its write position once (a release store) instead of a seq_cst load/store pair and an integer modulo per sample; on the Load test project the per-sample form cost about as much as the modules' own DSP ([audio-engine.md](audio-engine.md#measuring-render-cost)). The ring ends up exactly as the same samples pushed one at a time would leave it (`VisualBufferTest.PushBlockMatchesPushSample`).

The early bypass and mute returns still feed it: a muted module pushes silence and a bypassed one the signal that leaves it, so a scope or spectrum falls away instead of freezing on the last audible block (`VisualBufferOnMute.EveryMutedModuleShowsSilence`). While a mute or bypass fade runs, a module that feeds a view from its output (the Filter) skips the pre-fade push and takes the faded block in `afterOutputFade()` (`outputFadeRunning()` tells it which), so the trace sinks and rises with the sound instead of showing the full tone and then a cut (`MuteSpectrumFall.*` check every frame: never above where it started, never rising on the way down, never past the live trace on the way up). A view must also paint that silence: the Filter's response view and shape window analyse every tick, and the EQ curve lets a silent buffer pull its trace down to the floor instead of skipping the frame (`MuteSpectrumFall.*`, `MuteSpectrumFallEQ.*`).

### Logical-Port API

Maps raw audio-buffer channel indices to the visible jack slots shown in the UI.

| Symbol | Description |
|---|---|
| `PortRole` | Enum: `Audio, ModCV, Pitch, Gate, Midi, Other` |
| `LogicalPort` | `{ int visibleJackIndex; PortRole role; bool isPolyGroupHead; int polyVoiceSpan; }` |
| `mapInputChannel(int rawChannel)` | Virtual — returns `LogicalPort` for a raw input channel |
| `mapOutputChannel(int rawChannel)` | Virtual — returns `LogicalPort` for a raw output channel |
| `getVisibleInputPortCount()` / `getVisibleOutputPortCount()` | How many jacks the UI renders |
| `JackTarget` / `getJackTargets(jack, isInput)` | Inverse of `mapInput/OutputChannel` — every poly-group head anchored to a visible jack; drives connection creation in `GraphEditor` |

**A module's channel count is fixed for its lifetime.** JUCE settles the bus layout in the `ModuleBase` constructor, and renegotiating it drops every existing connection. Variable-port modules (Macro bank, Audio Input, Hosted Plugin) declare their **maximum** and vary only `getVisibleInputPortCount()` / `getVisibleOutputPortCount()`, clearing hidden channels each block; when the visible count shrinks, routings on the now-hidden jacks are dropped (`GraphEditor::dropRoutingsOnHiddenJacks`). A hosted plugin wider than `kMaxPluginInputChannels` (16 in) or `kMaxPluginOutputChannels` (64 out) is refused with a message, never truncated; its jacks are a chosen subset of its raw channels, so `GraphEditor::dropRoutingsOnHiddenJacks` asks `getJackTargets` which raw channels a visible jack owns rather than assuming jack index == raw channel. When a module's visible jack count grows, override the default port map: the fallback marks unclaimed channels as phantom poly heads and `getJackTargets` duplicates wires.

`GraphEditor` uses this API to anchor wire endpoints to the correct visible jack regardless of how many raw channels are fanned out underneath, and to resolve which raw channels a dragged cable or poly toggle should wire (`GraphEditor::resolvePolyLink`, `rewireForPolyChange`). See [docs/modules/modulation.md](../modules/modulation.md#creating-poly-connections).

### isAutoPromotableModTarget

`virtual bool isAutoPromotableModTarget(int dstChannel) const`

Guards poly-mode CV inputs from being auto-wrapped in an `AttenuverterModule` by the AI/routing layer. Default: returns `true` iff `dstChannel` is in `getModulationTargets()`. Modules override this to exclude poly-voice pitch/gate channels which should not receive an attenuverter.

### Extra (non-parameter) State

`virtual juce::var getExtraState() const` / `virtual void setExtraState(const juce::var&)`

For state that has to survive a graph rebuild but is not expressible as a `juce::AudioProcessorParameter` — a Sampler's loaded file path, a Wavetable's loaded table, or a Channel Strip's solo/bus/sends bookkeeping, among others. `AIStateMapper::graphToJSON` writes whatever `getExtraState()` returns as the node's `"state"` property, and `applyJSONToGraph` feeds it back through `setExtraState()`. Return a **void** `var` when there is nothing to persist, so modules that do not use the hook add no JSON.

This matters because preset load — and any undo that has to fall back to a full rebuild — goes through `graphToJSON` → `applyJSONToGraph`, which rebuilds processors from scratch: anything not in that JSON is silently lost. (An ordinary undo restores by diffing and keeps the processor, so it re-applies `"state"` only when it actually changed — see [AppUndoManager](#appundomanager).)

`setExtraState` is only ever called on the **trusted** path (our own snapshots and presets). A module may legitimately read this as a filename, so honouring it for untrusted model output would turn a patch suggestion into an arbitrary file read.

### Legacy parameters (`adoptLegacyParams`)

`virtual void adoptLegacyParams(const juce::NamedValueSet& params)` / `virtual bool isLegacyParamId(const juce::String&) const`

For parameters a module no longer has. `AIStateMapper::applyParamsToProcessor` calls `adoptLegacyParams` with the node's whole `"params"` object once it has applied the real parameters, on the trusted and the untrusted path (a patch, a preset, a saved project, an undo snapshot, a snippet all go through it), so an old file or an AI patch from a backend that still lists the dropped ids keeps working. Values come straight from the file or the model: clamp every one. A params object without the old keys must change nothing. `isLegacyParamId` tells `validateNodeParams` which dropped ids to accept instead of rejecting them as unknown keys. The extra state is applied after the parameters on every load path (`applyJSONToGraph` for new and existing nodes, `applySnapshotPreservingNodes` for kept and created nodes), so a node that carries both ends up with its state; anything the module adopted from old keys and the user then edits is saved as state. The Sequencer and Poly Sequencer use it for their eight old steps ([sequencer-design.md](../modules/sequencer-design.md#legacy-adoption)).

### Port Labels

`virtual juce::String getInputPortLabel(int channelIndex) const` / `getOutputPortLabel(int channelIndex)` — overridden per-module to provide descriptive jack names (e.g. "CV In", "Audio L") shown in the UI.

### `processBlock` is final

`ModuleBase::processBlock` is `final`. It applies the [stereo down-mix](audio-engine.md#stereo-down-mix-fro326)
(`applyInputDownMix`: halve every raw input channel `AudioEngine::refreshNormalling` marked as fed only by
whole L/R pairs) and then calls the module's own `processModuleBlock`, which every module overrides. Doing it
in the base means no module can forget it. Between the two it plays the module's
[snapshots](../modules/snapshots.md#per-block), which may write its parameters for this block. "`processBlock`" in the contracts below means that override.

### Bypass/Mute Contract

Every `processBlock` override **must** honour both flags using **two separate branches**:

```cpp
if (isBypassed()) {
    // Dry pass-through — do NOT touch audio channels (ch0, ch1).
    // Clear CV channels (index >= 2) so mod CV does not leak as audio.
    return;
}
if (isMuted()) {
    buffer.clear();
    return;
}
// ... normal DSP ...
```

**Never** collapse to `if (isBypassed() || isMuted()) buffer.clear()` — that silences on bypass instead of passing the dry signal through.

**Exception:** modules with no dry audio path clear their output on bypass, because there is nothing to pass through. Two shapes qualify:

- **Pure sources** — no audio *input* (e.g. `OscillatorModule`, `PolyMidiModule`). A source whose only input is a
  knob-only Level cable (Drum Kit, Pluck, Mallet) keeps that CV on ch0, shared with its audio output: it reads the
  CV before the block writes audio there, so the CV never reaches the output.
- **Audio-in / CV-out taps** — no audio *output* (e.g. `EnvelopeFollowerModule`, whose ch0 output is Env CV, and `ComparatorModule`, whose outputs are Gate / Inverse). Passing the dry signal through would push audio-rate samples into a CV destination, which is worse than emitting no modulation.

Both still use two separate branches, never a fused `if (isBypassed() || isMuted())`, so the intent stays explicit.

#### The transition around the two branches

A toggle used to be a hard cut: mute cleared the block in one step and bypass swapped wet for dry in one step. `ModuleBase::processBlock` now smooths that without touching any module's two branches (`Source/Modules/ModuleOutputStage.cpp`).

- **The base keeps an effective bypass/mute state that lags the parameter by one transition.** On the block where a parameter changes, the module keeps rendering its ACTIVE branch (normal DSP) while the base ramps over about 5 ms (at least 64 samples; a ramp longer than the block continues into the next blocks). When the ramp ends the effective state reaches the parameter and the module's own bypass/mute branch takes over from the next block.
- **Mute** fades the audio legs to 0 (mute on) or in from 0 (mute off). **Bypass** captures the dry input of the audio legs before `processModuleBlock`, renders the module wet, and crossfades wet to dry (bypass on) or dry to wet (bypass off). A leg with no dry path (a source, which clears on bypass) fades like mute.
- **Only audio legs fade** (`mapOutputChannel` heads with `PortRole::Audio` plus `rightAudioLegChannel()`, plus the one channel a module names in `duplicateOutputChannel()`: VCA's legacy ch1 copy of its output); CV and MIDI outputs switch as before.
- **`isBypassed()` / `isMuted()` answer for the render thread.** Inside `processModuleBlock` they return the effective state; on every other thread (UI, macro fan-out) they return the parameter, so the user's choice shows at once.
- **No cost when nothing changes**: with the effective state equal to the parameters, no fade and Mix/Pan at rest (below), `processBlock` takes one predictable branch and the output is bit-identical to calling `processModuleBlock` directly.
- **Dry capture never allocates on the audio thread.** The base owns the storage: the constructor reserves two legs of 1024 samples, and `prepareOutputLevel()` / `prepareOutputStage()` (call it from `prepareToPlay` in a module without an output level) size it to the module's block size and leg count. A block or leg count past that falls back to the old hard switch for that block.

### Output Level Stage

`ModuleBase` offers an opt-in output-level parameter for modules whose output is audio — `addOutputLevelParameter()` in the ctor, `prepareOutputLevel(sampleRate)` in `prepareToPlay`, `applyOutputLevel(buffer, numAudioChannels)` at the end of the **normal** `processBlock` path. It is a no-op on modules that never opt in.

Two constraints follow from the contract above: `applyOutputLevel` must sit **after** both early returns (a bypassed module passes dry audio through at full level; a muted one is already cleared), and `numAudioChannels` must exclude CV channels. Full rules, including why this is opt-in rather than universal and why it must be the last parameter added, live in [Output Level](../modules/fx-modules.md#output-level-shared-stage).

Related: look parameters up with `findParameterByID(processor, "paramID")` rather than `getParameters()[n]`. Parameter order is not part of a module's contract, and positional lookups silently repoint when a parameter is added. `ModuleBase`'s constructor now adds two parameters of its own — `bypassed` at index 0 and, for a stereo-shaped module, `dualIO` at index 1 ([the toggle-is-inherited rule](../modules/fx-modules.md#the-toggle-is-inherited-not-registered)) — so every module's own parameters start at an index the base owns. The Hosted Plugin is a `StereoAudio::Declared` module too (default dual ON): its toggle only acts when the published instance has exactly 2 inputs / 2 outputs ([Hosted Plugin](../modules/modules.md#hosted-plugin-module-third-party-vst3--au-hidden)). Saved state is unaffected either way: both `ModuleBase::getStateInformation` and `AIStateMapper` key parameters by `paramID`. A choice parameter is also saved by NAME (`<paramID>__name`, `Source/Modules/ModuleChoiceState.h`) and loaded by name first, because its normalised value shifts when choices are appended; a blob without the name decodes over `ModuleBase::legacyChoiceCount(paramId)` (default: the current count; the LFO returns 8 for `rateSync`, whose list grew to 11).

## Supporting Components

## LayoutUtil

`Source/UI/Layout/LayoutUtil.h/.cpp`

Stateless grid-layout helpers (`snap`, `intersectsAny`, `findFreeSlot`, and, in `HierarchicalArrange.h`, `computeHierarchicalArrange`). No JUCE GUI dependencies — fully headless-testable. See [`docs/layout/layout.md`](../layout/layout.md#layoututil-api) for the full API reference.

## ModuleComponent

`Source/UI/Graph/ModuleComponent/` — one class (declared in `ModuleComponent.h`) split across per-concern
translation units, none over 1,000 lines, plus a private `ModuleComponentInternal.h` for
constants/helpers shared by two or more of them. Source layout:

- `ModuleComponent.cpp` — construction/teardown, header/theme helpers, `createControls` (which hands a built-in module's parameter widgets to its `CardBody`)
- `ModuleComponentEQCard.cpp` — the Parametric EQ card's layout geometry, knob placement, opening the All EQs window, undo-gesture wiring
- `ModuleComponentAudioDrop.cpp` — Sampler control creation and audio-file drag-and-drop for the Sampler and Wavetable
- `ModuleComponentWavetable.cpp` — the Wavetable oscillator's card chrome (display, Table selector, load and folder row) and the wavetable load/browse flow; its tabbed controls are card-body layout data
- `ModuleComponentLayout.cpp` — the generic auto-layout pass (`updateLayout`, `layoutDefaultContent`, macro-port widget sizing); the body's controls are laid out by the card's `CardBody`
- `ModuleComponentPaint.cpp` — `paint()`, port geometry/hit-testing, `resized()`'s per-module-type dispatch
- `ModuleComponentInteraction.cpp` — parameter callback reflection, macro/poly/dual-IO state, context menus, mouse handling, title rename

A built-in module's parameter widgets, captions, attachments and Threshold view are owned and laid out by a `CardBody` collaborator (`Source/UI/Graph/CardBody/`, [module-card-layout.md](../layout/module-card-layout.md#rendering)); `ModuleComponent` keeps non-owning `sliders`/`comboBoxes`/`toggles` arrays over them for the units that read them. The bespoke cards (Sequencer, Macros, Parametric EQ, Attenuverter) build through the same `CardBody` but place the widgets themselves (the Wavetable is a layout card whose pages are `tab` sections); External MIDI and a hosted plugin build their own widgets. Modulation rings read `AudioEngine::getModulationRoutings()`. Uses `setBufferedToImage(true)` and gates its 15 Hz timer repaint so the `GraphEditor`'s 30 Hz connection animation composites cached module images without re-running JUCE text layout every frame.

## AttenuverterModule

`Source/Modules/AttenuverterModule.h`

Intermediary inserted between a modulation source and its destination to scale CV signals. Exposes `lastOutputPeak` / `lastModValue` atomics for UI metering. Constructor default `Amount = 0.0`; set to `1.0` by `addModRouting`, left at `0.0` by `addEmptyModRouting`. See [`docs/modules/modulation.md`](../modules/modulation.md) for the full modulation routing model.

## AppUndoManager

`Source/AppUndoManager.h/.cpp`

Snapshot-based undo/redo wrapping `juce::UndoManager`. Structural graph changes (add/remove module, connect/disconnect) are captured as JSON before/after snapshots via `SnapshotAction`. Parameter and position changes have dedicated action types. Safe detach/reattach lifecycle: a `GraphEditor` built with the manager registers itself (`setGraphEditor`), so a restore detaches the cards of the nodes it frees, and the manager holds the editor weakly.

### A snapshot costs what the edit changed, not the project

Every graph snapshot the manager takes goes through `synth::GraphSnapshotCache` (`Source/AudioEngine/GraphSnapshotCache.h`), never a fresh `AIStateMapper::graphToJSON`. Writing, comparing and sizing the whole project as JSON before and after every edit made each edit and each knob gesture grow with the project (a knob edit took about 250 ms at 200 tracks).

- **A node's JSON object is reused while nothing it writes has changed.** The cache keeps, per node uuid, every field `AIStateMapper::nodeToJSON` writes, read cheaply off the live node (parameters by [resting value](../modules/snapshots.md#the-resting-value), the rest as the vars it copies), and the object it built from them. A capture reuses that object when every field reads the same and otherwise calls `nodeToJSON` afresh, so its text is always exactly `graphToJSON`'s (`GraphSnapshotCacheTests` checks that after every kind of edit). **A field added to `nodeToJSON` must be added to the cache's check (`GraphSnapshotCache::readNode` / `Entry::sameAs`)**, or a snapshot reuses a stale object. The cable and modulation lists are reused while the graph's cables (and its attenuverters) are unchanged.
- **Snapshots share objects and are immutable.** Consecutive snapshots share every unchanged node object, so the history holds each unchanged node once. Nothing may modify a snapshot var in place.
- **Comparing is `synth::sameJson`, sizing is `synth::estimateJsonSize`.** `sameJson` answers whether two values write the same JSON text without writing any (a shared object is equal at once); a step's size is a count of its states, and anything the cache already counted (an unchanged node, the cable list) is taken from it (`undo_size::KnownSizes`, opened around every push).
- **Copying a track writes only its nodes.** `SnippetManager::extractSnippet` (copy, paste, duplicate) writes the selected nodes through `nodeToJSON`, not the whole graph.

### Restoring a snapshot is a diff, not a rebuild

`SnapshotAction` restores through `AIStateMapper::applySnapshotPreservingNodes`, which compares the target snapshot against the live graph and touches only what differs. It does **not** replay the snapshot through `applyJSONToGraph`, which reaches the same end state by destroying and re-creating every node.

- **Identity is the per-node `uuid`**, not the integer `id` (merge mode renumbers ids). A live node whose uuid appears in the snapshot is **kept** and updated in place — parameters via the trusted param path, position from `"position"`, and `"state"` re-applied through `setExtraState` **only when it changed** (it reloads a sample/wavetable off disk, so an unconditional re-apply would hit the filesystem on every Cmd+Z). A live node whose uuid is absent from the snapshot is removed; a snapshot node with no live match is created, re-adopting both its uuid and its original id when that id is free.
- **An absent `"snapshots"` key clears a kept node's [snapshots](../modules/snapshots.md)**, before its parameters are written.
- **A parameter-only undo performs zero topology operations.** No node and no connection is added or removed, so JUCE never rebuilds its render sequence and the audio callback never blocks. Mixed restores batch their topology ops (`UpdateKind::none`) and rebuild exactly once at the end. No graph callback lock is taken at any point.
- **Module runtime state survives.** Sequencer position, envelope stage and sounding voices belong to the processor instance, which is no longer thrown away. This is also what makes hosted plugins and timeline-driven MIDI sources viable: neither can afford to be re-instantiated on every Cmd+Z.
- **A kept plugin keeps its live state.** A hosted plugin's `"state"` is not re-applied unless the step says it changed the plugin (`AppUndoManager::gestureChangesPluginState`, sent by the plugin card's own knobs): modulation and the plugin's own window move that state without any step, so undoing a cable must not wind it back.
- **Any doubt falls back to the old full rebuild.** `applySnapshotPreservingNodes` plans the whole restore before mutating anything and returns `false` — graph untouched — on a live or snapshot node with no uuid, a duplicate uuid or id, a uuid whose module type no longer matches, an unknown type, a connection naming an undefined node, or a merge delta (`"remove"` / `"removeModulations"`) rather than a full snapshot. `SnapshotAction` then runs `applyJSONToGraph(..., clearExisting=true, trusted=true)`, which is always correct. Correctness beats preservation.
- **UI teardown covers exactly the nodes being freed.** `applySnapshotPreservingNodes` hands the nodes it is about to remove to the step's `preRemove` hook, `GraphEditor::detachModuleComponentsFor`, which unbinds the owner's UI (`onBeforeDetachAllModuleComponents`) and detaches and drops only those nodes' cards; every other card stays bound to its surviving processor and `updateComponents()` (the `postRestore` hook) only builds cards for new nodes. Rebuilding every card was most of an undo of a duplicate (about 1.9 s at 200 tracks). The fallback, which frees everything, and an AI patch step (whose hook is the AI service's `aiPatchAboutToApply`) still run `preRestore`, `GraphEditor::detachAllModuleComponents`. When nothing is freed neither runs, so a parameter-only undo keeps every card.

### Gestures share one "before"

A control's gesture holds a token from `AppUndoManager::beginGesture` until `endGesture`. Overlapping gestures (two hardware faders, one parameter shown on two views) are one step: the first captures, the last to end records. A dropped token, such as one whose control is destroyed mid-drag, lets go without recording, so a missing end cannot block later steps. `captureBeforeState` / `pushSnapshotFromCapture` stay for an edit that ends in the same call; inside an open gesture it joins that gesture's step. `takeCapturedGraphBeforeState` consumes the capture and every open share of it.

### Timeline undo

`TimelineDoc` edits (tracks, clips, notes, automation lanes) go through a separate `TimelineSnapshotAction`, not the graph's `SnapshotAction` — folding timeline JSON into every graph snapshot would inflate the size of every existing undo step (a parameter tweak, a module drag) that never touches the timeline at all. Unlike `SnapshotAction`'s diffing restore, `TimelineSnapshotAction::perform()`/`undo()` call `TimelineDoc::fromVar` directly: `fromVar` is already the doc's own all-or-nothing load path, so there is nothing to diff against, and a `var` this action holds always came from this doc's own `toVar()`, so `fromVar` failing would mean the doc's round-trip contract itself broke (`jassert`ed, not silently swallowed). Both action types push onto the **same** `juce::UndoManager`, so the app has one undo stack and Cmd+Z stays chronological whichever domain each step came from.

- `recordTimelineChange(doc, mutation)` snapshots `toVar()` before and after the mutation; if the two serialisations are identical (the doc rejected the edit, or it was a genuine no-op) nothing is pushed and it returns `false` — a no-op must not create an undo step.
- `recordCombinedChange(graph, doc, mutation)` is for edits that touch both domains in one gesture — the canonical case is deleting a module a timeline lane is bound to. It opens ONE transaction, captures graph + timeline "before", runs the single mutation, then pushes a graph `SnapshotAction` and/or a `TimelineSnapshotAction` — only for whichever domain(s) actually changed — inside that same transaction, so one `undo()`/`redo()` reverts or re-applies both together, never half the edit. It reuses the exact same pre/post-restore lambda plumbing (`detachAllModuleComponents` / `updateComponents`) `recordStructuralChange` gives the graph half, factored into a private `createGraphSnapshotAction` helper rather than duplicated.
- `recordGraphAndMacroChange(graph, macros, mutation)` is `recordCombinedChange`'s twin for the graph + `synth::MacroSet` pair instead of graph + timeline (see [`docs/macros/macros.md`](../macros/macros.md) for its callers). A graph+macro push (`GraphAndMacroSnapshotAction` when both changed, else the lone graph or macro action) is factored into a private `pushGraphAndMacroActions` helper.
- `recordGraphTimelineAndMacroChange(graph, doc, macros, mutation)` covers all THREE domains in one gesture — today's one caller is `MainComponent::addAudioTrack`, which creates a graph channel, a timeline track and a macro grouping it in a single "Add Track -> Audio Track" click. Same shape as the other two: one transaction, all three "before" states captured up front, the mutation runs once, all three "after" states captured, then the graph+macro half is pushed through the SAME `pushGraphAndMacroActions` helper `recordGraphAndMacroChange` uses (so a graph+macro combination that needs `GraphAndMacroSnapshotAction` gets it here too), followed by a `TimelineSnapshotAction` if the timeline changed — no `beginNewTransaction` between the two pushes, so one `undo()`/`redo()` covers whichever of the three domains actually changed.
- **Lifetime rule, extended:** exactly like `SnapshotAction` holding the graph, a pushed `TimelineSnapshotAction` holds a reference to the `TimelineDoc` — the doc must outlive the `AppUndoManager`, or `clearUndoHistory()` must run before the doc is destroyed. `MainComponent` satisfies this by declaration order (see [App wiring](app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step) above).

### Restore hooks

`setRestoreHooks(beforeRestore, afterRestore)` installs one pair of callbacks fired around **every** restore this manager performs — the graph's `SnapshotAction` and the timeline's `TimelineSnapshotAction` alike, on undo and on redo. They are deliberately *not* the same thing as `SnapshotAction`'s existing `preRestore`/`postRestore` pair, which is the GraphEditor's component lifecycle and whose "pre" half fires **lazily** (only when a node is actually being freed). These always fire, which is what the two current users need:

- `beforeRestore` opens an `AutomationRecorder::ScopedProgrammaticApply`. A parameter-only undo frees nothing — and is exactly the case that writes parameter values — so hanging the guard off the lazy hook would miss it entirely.
- `afterRestore` re-runs the timeline's binding reconciliation and publish. A **graph** restore can strand a track/lane binding; a **timeline** restore comes back out of `TimelineDoc::fromVar` with every `orphaned` flag reset to `false` (it is runtime-derived state, never serialised). Both need the same pass. Inside `undo()` / `redo()` the pair fires **once per step**, before the first restore and after the last, so a combined step (a duplicate restores graph + macros and the timeline) reconciles, rebuilds the mixer and republishes once, against the finished state, instead of once per action; a restore driven through `juce::UndoManager` directly fires the pair per action.

Actions capture the manager, not the callbacks, so hooks installed after an action was pushed still apply to it.

## AppLookAndFeel + ThemeManager

Central `LookAndFeel_V4` subclass and theme registry. Owns all stock-widget re-skins, treatment draw helpers, and the SVG `IconLibrary`. See [`docs/layout/theming.md`](../layout/theming.md) for the full token reference, and [`docs/layout/theme-authoring.md`](../layout/theme-authoring.md) for the JSON schema.

---
