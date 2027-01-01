# Patch Format

The JSON dialect the AI and the app exchange to describe a synthesizer patch. `graphToJSON` writes
it, `applyJSONToGraph` reads it, [`validatePatch`](patch-safety.md) gates it when it came from a
model, and presets, snippets and undo snapshots all persist it.

## Shape

```json
{
  "nodes": [
    { "id": 1, "type": "Oscillator", "params": { "waveform": "Saw", "octave": -1 } },
    { "id": 2, "type": "Filter", "params": { "cutoff": 800.0, "resonance": 0.4 } },
    { "id": 3, "type": "Audio Output" }
  ],
  "connections": [
    { "src": 1, "srcPort": 0, "dst": 2, "dstPort": 0 },
    { "src": 2, "srcPort": 0, "dst": 3, "dstPort": 0 }
  ]
}
```

- **`nodes`** — the modules.
  - `id`: a unique integer identifier, meaningful only within one document.
  - `type`: the module's factory type name (`"Oscillator"`, `"Filter"`, `"ADSR"`).
  - `params`: optional key/value pairs for the module's parameters.
    A param left out takes the module's current default (an Oscillator or Wavetable with only `unison` set gets the default Detune, Blend, Width and Rand).
- **`connections`** — the signal flow: `src`/`srcPort` to `dst`/`dstPort`, ports by index. A MIDI connection (a Sequencer or other MIDI source to an instrument) uses `srcPort` -1 and `dstPort` -1; a port index past a module's audio ports builds no cable (silently), so a sequencer cable written as port 0 to port 0 to an instrument would be lost (the Sequencer's `srcPort` 0 is its Mod CV jack, meant for a modulation target such as a Filter's cutoff) (edit plans repair that one case, see [timeline-ops](timeline-ops.md#one-edit-plan)).
  A merge cannot cut a cable, so an edit plan's app code does it: when the plan's new cables run from a live module `A` through new modules only to a live module `B`, and `A` already feeds `B` on that channel, that cable is cut after the patch applies and the effect sits in the chain (unless the request asks for parallel, send, alongside or blend). See [timeline-ops](timeline-ops.md#one-bad-detail-does-not-sink-the-plan).
- **`modulations`** — optional control routings, each created as an attenuverter between source and
  destination: `source`, optional `sourcePort` (default 0), `dest`, optional `amount` (-1 to 1,
  default 1) and `bypass`, and the destination channel named by **`destPort` or `destParam`** (see
  below).

### A modulation's destination: `destPort` or `destParam`

`destPort` is the destination module's raw CV input channel. `destParam` is a parameter id
(`"cutoff"`) resolved to that channel by `ModuleBase::modulationChannelForParam`, the same rule the
canvas modulator picker uses (`GraphEditor::modulationChannelFor` calls it): the first of the
module's `getModulationTargets()` whose `paramId` equals it, or which declares no `paramId` and
whose jack name equals that parameter's display name.

On the untrusted path `validatePatch` requires **at least one of the two**; when both are present
they must name the same channel. Neither present is `ModulationInvalidPort` ("One of \"destParam\" ...
or \"destPort\" is required") - a missing `destPort` used to be read as port 0, usually the audio
input, so a model that forgot it silently modulated the wrong thing. A `destParam` that resolves to
no jack is rejected with the destination's modulatable parameter ids, and a `destPort` that
disagrees with `destParam` is rejected too. The destination is resolved on the live processor for a
node that exists (an existing node in merge mode, or one an earlier step of an
[edit plan](timeline-ops.md#one-edit-plan) built) and on a factory instance with the patch's own
`params` applied for a node only the patch creates, so a poly Filter's cutoff jack is found where
it really is. The trusted path is unchanged: our own snapshots always write `destPort`, and an
absent one there still reads as 0. `getPatchSchema()` keeps the shipped modulation shape
(`destPort` required); `getPatchSchemaWithTimelineOps()` adds `destParam` and drops `destPort` from
`required`. Tests: `Tests/AI/AIStateMapper/AIStateMapperDestParamTests.cpp`.

Parameter ids are the exact lowercase `paramID` strings from `getModuleSchema()` (`waveform`, not
`Waveform`), and values are raw and unnormalized within each parameter's declared range — `cutoff`
is Hz (20 to 20000), not a 0 to 1 fraction. Oscillator has no `frequency` parameter: pitch comes
from the incoming MIDI note (or A4/440 Hz if none is connected) offset by `octave`, `coarse` and
`fine`.

A Parametric EQ node carries all 24 bands in the schema, catalog, patch context and node JSON (`band1On` ... `band24KeyQ`; band N's type is `bandNType`, a cut's slope `bandNSlope`); a patch may set any of them (a choice by name or index; an out-of-range one is rejected), and a band the patch leaves out stays off. The "Current patch state" the model is shown is the compact view (`graphToJSON(graph, /*forModel=*/true)`): a band that is off with all seventeen parameters at their defaults is omitted; saving and undo keep every band. The module table in the system prompt lists the per-band parameters once as `bandN...` rows (N = 1-24; the catalog still lists every id), then ends the EQ with a note that bands are added, not slots filled (turn on as many as needed from the first free slot, set `bandNType` and for cuts `bandNSlope`), built from the module's own type and slope names.

The same registry is exported as JSON by `AIStateMapper::getModuleCatalogJson()` (`Source/AI/AIStateMapper/AIStateMapperCatalog.cpp`; version 1: per authorable module `audioIn` (true when some input is a signal input: a channel reached only through a knob's mod cable, such as the Level of Drum Kit, Pluck and Mallet, does not count), `audioOut`, optional `category` and `params` of `{id, kind: float|choice|bool|int, min, max, default, choices, modulatable}` (`modulatable` is set when a modulation may name the parameter as `destParam`), plus `instrumentTracks` with the `addInstrumentTrack` instruments and the ADSR envelope's params). `AIEvalHarness --dump-module-catalog FILE` writes it; the hosted AI server vendors the output so it sees the real parameter ids. Tests: `Tests/AI/AIStateMapper/AIStateMapperCatalogTests.cpp`.

### An LFO's rate: Hz unless the patch says otherwise

The LFO starts in Sync mode (`mode` true, rate from `rateSync`), where `rateHz` is ignored. Models
usually write only `{"rateHz": 5}`, so on the untrusted (model) path an LFO whose params set `rateHz`
and neither `mode` nor `rateSync` is switched to Hz mode. An explicit `mode` or `rateSync` is kept, and
trusted JSON (snapshots, presets) is applied exactly as written.

## Per-node `state`

An optional object of **non-parameter** module state, round-tripped through
`ModuleBase::getExtraState()` / `setExtraState()`. `graphToJSON` writes it for any module that has
some — `Sampler` stores `{"sampleFile": "<absolute path>"}`.

**Trusted-path only.** `applyJSONToGraph` ignores `state` unless `trusted == true`: it is honoured
for the app's own undo/redo snapshots and presets, and dropped for anything a provider produced. A
module is free to read this as a filename, so accepting it from model output turns a patch
suggestion into an arbitrary file read. `Sampler` nodes stay fully authorable by the model; the
node is simply created with no sample loaded.

**The one exception: an `LFO` node's Custom curve.** A module opts in through
`ModuleBase::setUntrustedExtraState()`, which the untrusted path calls instead of `setExtraState()`;
only `LFOModule` overrides it. Its `state` is the drawn curve,
`{"version": 1, "points": [{"x": 0, "y": 1, "bend": 0}, {"x": 0.3, "y": 0.2, "bend": -0.5}, {"x": 1, "y": 0, "bend": 0}]}`
(x, y in 0..1, bend in -1..1, at most 64 points), and `LfoCustomWave::fromVar` clamps every value, sorts
the points, pins the first to x = 0 and the last to x = 1, and turns anything malformed into the default
triangle. It is pure data, so it cannot name a file. The curve plays when the node's `shape` is `Custom`;
with `retrig` on it restarts on every note, so a model can give each note its own shape, such as a pitch
swoop on a bird call. Tests: `Tests/AI/LfoCurveTrustTests.cpp`.

The LFO's Custom wave can also be a list of shapes the `morphX` / `morphY` params blend between, in the
Filter's list format below (`{"shapes": [{"name", "position", "curve"}, ...]}`, the curve being the points
object above, a bad curve becoming the triangle). It is read under the same caps as the Filter's: at most
16 shapes, 64 points a curve, 6 map values clamped to 0..1, a name of at most 24 characters of letters,
digits, space and `-`, every other key ignored. A state with a `shapes` key but no usable shape leaves the
current shapes unchanged; the bare curve object above still sets one shape. The blend is inverse-distance
over the map, as the Filter's. Tests: `Tests/AI/LfoCustomShapesTrustTests.cpp`.

**The second exception: a `Filter` node's Custom shapes.** `FilterModule` overrides
`setUntrustedExtraState()` too. Its `state` is the shape list the Custom filter type morphs between:

```json
{"shapes": [
  {"name": "dark", "position": [0.1, 0.2],
   "curve": {"points": [{"x": 0, "y": 0.8, "bend": 0}, {"x": 0.4, "y": 0.5, "bend": 0}, {"x": 1, "y": 0.1, "bend": 0}]}},
  {"name": "bright", "position": [0.9, 0.7],
   "curve": {"points": [{"x": 0, "y": 0.2, "bend": 0}, {"x": 0.6, "y": 0.8, "bend": 0}, {"x": 1, "y": 0.8, "bend": 0}]}}
]}
```

Per shape only these are read: `curve.points` (x, y in 0..1, bend in -1..1, at most 64 points; x is log
frequency from 20 Hz to 20 kHz, y maps linearly from -48 dB to +12 dB so 0.8 is 0 dB), `position` (at
most 3 values, each clamped to 0..1) and `name`, reduced to at most 24 characters of letters, digits,
space and `-` (anything else is dropped). At most 16 shapes are read. Any other key is ignored, and a
state with no usable shape list leaves the current shapes unchanged. The model sets Morph X/Y, Shift,
Depth, Cutoff (moves the response) and Resonance (a peak at the cutoff) through ordinary `params` (`morphX`, `morphY`,
`shift`, `depth`, `cutoff`, `resonance`) with `filterType` set to Custom.

The same `state` may carry the per-note settings, which make each note of a Filter (mono or poly) sit at its own place on
the map ([custom-filter.md](../modules/custom-filter.md#per-note-cursors)):

```json
{"perNote": {"mode": "byPitch", "smoothness": 0.3}}
```

Only `mode` (exactly one of `off`, `byHand`, `byPitch`, `random`; anything else is ignored) and `smoothness`
(a number, clamped to 0..1: 0 jumps at each note, 1 glides for 500 ms) are read; each applies on its own, with or
without a `shapes` list. The By hand key map (`keys`) and every other key are ignored, so a model can pick By
hand but never which key goes where.
Every other module's `state` stays trusted-only. A Filter insert of an `addInstrumentTrack` op may carry the same
`state` (see [timeline-ops.md](timeline-ops.md)); it goes through `AIStateMapper::applyUntrustedState`, the same
untrusted door. Tests: `Tests/AI/FilterCustomShapesTrustTests.cpp`.

**The third exception: a `Sequencer` or `Poly Sequencer` node's pattern.** Both override
`setUntrustedExtraState()`. The steps no longer exist as parameters; they are the node's `state`
([sequencer-design.md](../modules/sequencer-design.md#the-pattern-is-module-state)):

```json
{"version": 1, "seed": 12345,
 "customScale": {"name": "My scale", "mask": 2741},
 "steps": [
   {"pitch": 48, "gate": 0.6},
   {"pitch": 55, "velocity": 90, "chance": 75, "repeat": 2, "nudge": 0.1, "condition": "2/4"},
   {"pitch": 60, "on": false}
 ]}
```

Per step (all optional; a field left out is its default, a step left out keeps the factory pattern): `pitch` 0..127,
`on`, `gate` 0.05..1, `velocity` 1..127, `chance` 0..100, `repeat` 1..8, `slide` (Sequencer only), `nudge`
-0.5..0.5, `condition` (`"hit/of"`, both 1..8, hit at most of), `filter` 0..1 (Sequencer only, sent as CC 74 and as the Sequencer's Mod CV jack (the card calls this lane Mod, and `repeat` its Ratchet lane), `srcPort` 0) and
`chord` (Poly Sequencer only: `Unison`, `Major`, `Minor`, `Maj7`, `Min7`, `5ths`, `Octs`, `Random`, `Scale Triad`,
`Scale Seventh`, `Scale Sus2`, `Scale Sus4`, `Scale Add9`, `Scale Sixth`, `Dom7`, `Dim`, `Aug`, `Sus2`, `Sus4`,
`Sixth`, `Min6`, `Add9`, `Dim7`, `HalfDim7`, `MinMaj7`). `seed` (optional, 32 bits) fixes the chance rolls and the
Random chord; without one the module keeps its own. `customScale` (a name of at most 64 characters and a 12-bit
`mask`) is the scale used when the `scale` parameter is `Custom`. `SequencerPattern::fromVar` clamps every value,
ignores unknown keys and wrong types, reads at most 128 steps, and turns anything missing into the factory pattern;
it is pure data and cannot name a file. How many steps play is the ordinary `steps` parameter (1..128), the step
length `rate`. A `state` replaces the whole pattern. The "current patch" sent to a model keeps a sequencer's `state` (every other module's is stripped), so edits see the existing steps. A node with no `state` at all leaves the pattern as it is.
`getModuleSchema()` (the system prompt's module tables) adds a short note under each sequencer's table naming this shape,
since the parameter table cannot show the steps.
Tests: `Tests/Modules/Sequencer/SequencerPatternTests.cpp`, `SequencerStateTests.cpp`.

**Old keys keep working.** Projects, presets and patches written before the pattern moved into `state` set
`Pitch N`, `Gate N`, `F.Env N` (Sequencer) or `Step N Root`, `Step N Chord`, `Gate N` (Poly Sequencer) in `params`.
Those ids are no longer parameters, but `ModuleBase::adoptLegacyParams` reads them at the end of
`applyParamsToProcessor` on both paths (a `Pitch` of 0 becomes a step that is off, a chord by name or by index), and
`isLegacyParamId` lets `validatePatch` accept them instead of rejecting an unknown key. `state` is applied after
`params`, so a node carrying both ends with the state.

`getPatchSchema()` (the vendored envelope, `Source/AI/generated/PatchEnvelopeSchema.g.h`) offers `state` as an optional node
property: a sequencer's pattern (`steps`) or an LFO's Custom curve (`points`). The schema's node properties are a union across
module types, so it cannot say "only on an LFO"; the hosted server checks that pairing (a curve only on an LFO node, steps only on
a Sequencer or Poly Sequencer) and repairs a stray one before the answer is sent, and the app ignores any other module's `state`
from a model anyway. `validatePatch` does not read `state`; the module clamps it. A project edit plan (the chat's Apply) takes
the same route: its nodes are applied untrusted, so an LFO's curve previews and applies, and a Sampler's `state` is still
dropped (`Tests/AI/LfoCurveTrustTests.cpp`, `AIChatComponentEditPlanTests.cpp`). The hosted `project.generate` prompt teaches the
curve from prompt version 14.

A `Hosted Plugin` node's `state` also carries the optional key `"cardLayout"` (the per-instance
knob layout, see [`../control/plugin-card-layout.md`](../control/plugin-card-layout.md)): trusted-only
like the rest of it, and doubly unreachable from a provider because the type itself is
non-authorable.

## Per-node `uuid`

A stable per-node identity, generated lazily by `graphToJSON` and persisted back into the graph
node's `properties`, so repeated saves of an unchanged node emit the same string. This — not the
integer `id`, which merge-mode apply renumbers — is what long-lived references key on.

**Trusted-path only**, like `state`: `applyJSONToGraph` adopts an incoming `uuid` when
`trusted == true` and ignores it otherwise, so a provider cannot hand two nodes the same identity
or claim one that something else already points at. Every node `applyJSONToGraph` creates without
an adopted uuid is given a fresh one at creation (`ensureNodeUuid`, mirrored into the processor), so
a caller can address it by uuid as soon as the apply returns - an edit plan's `writeLane` by
`nodeId` relies on that.

That uuid is also what makes undo and redo node-preserving.
`AIStateMapper::applySnapshotPreservingNodes` — the third apply path, used **only** by
`AppUndoManager::SnapshotAction` — diffs one of the app's own `graphToJSON` snapshots against the
live graph and keeps every node whose uuid still matches, instead of replaying it through
`applyJSONToGraph` and re-creating everything. It refuses anything whose identity is ambiguous,
leaving the graph untouched, and the caller then falls back to
`applyJSONToGraph(..., clearExisting=true, trusted=true)`. `applyJSONToGraph` itself is unchanged by
that path; presets, snippets and AI apply all keep their own semantics. See
[`architecture/module-base.md`](../architecture/module-base.md#appundomanager).

## Per-node `displayName`

A node may carry a `"displayName"` string: the user's custom card title, set by double-clicking the
card header (see [`layout/module-card.md`](../layout/module-card.md#custom-card-titles)). It is emitted only when set, so an un-renamed node's
JSON is byte-identical to a document from before the field existed.

Unlike `uuid` and `state`, it is applied on **both** the trusted and untrusted paths, because it is
**display-only**. It is never consulted for module-type resolution (that is `"type"`), for node
identity (`"uuid"`), for parameter values, or for anything else semantic, so the worst an untrusted
patch can do with it is mislabel a card, which the user can see and rename. It IS length-capped at
`synth::kMaxModuleDisplayNameChars` (64) on every path that accepts one — including the one the user
types into, so a title typed in the app and a title loaded from a file can never disagree about what
is storable. The cap is what stops a hostile patch stuffing a megabyte of text into a title and
wedging the canvas paint. Blank or whitespace-only means "no custom title".

**Why a separate field rather than the processor's name.** `ModuleBase::getName()` is the
auto-numbered `"Chorus 2"` that `AudioEngine::updateModuleNames()` recomputes wholesale on every
graph change, so a custom title stored there is clobbered by the next node added.

Pinned by `ModuleTitleRoundTripsThroughGraphJSON` and
`UntrustedPatchDisplayNameIsCappedAndDisplayOnly`.

## Per-node `cardLayout`

A node may carry a `"cardLayout"` object: the user's per-instance card layout for a built-in module (a
`CardLayout` JSON document, see [`layout/module-card-layout.md`](../layout/module-card-layout.md)). It is
emitted only when set, so every other node's JSON is byte-identical to a document from before the field
existed. It is a node property like `displayName`, not part of the module's `"state"`; a hosted plugin's
own layout is a separate `"cardLayout"` key *inside* its `"state"`.

Unlike `displayName` it is applied on the **trusted path only**, like `uuid` and `state`: undo
snapshots (including the node-preserving restore, which also removes it from a node whose snapshot has
none), presets, projects and the in-app clipboard. The untrusted apply path ignores it, `getPatchSchema()`
never mentions it, and the model-bound patch context strips it, so a provider is never invited to emit
one. A `.agsnip` file on disk drops it (the same `includeExtraState` rule as `state`); the in-app
clipboard and duplicate keep it. Layout is presentation only and never changes a parameter's value, id
or range.

**Why trusted-only though it is display-only.** A hostile layout could hide every control of an
authorable module; accepting one untrusted needs a validator (known `paramId`s, bounded sizes) that does
not exist yet.

Pinned by `Tests/AI/CardLayoutTrustTests.cpp`.

## Per-node `controlStyle`

A node may carry a `"controlStyle"` object, `{"knob":"neon","fader":"ring"}` with only the set keys: the
module's own knob and fader style (ids as in Settings > Appearance > Controls). It follows the `cardLayout`
rules exactly: emitted only when set, applied on the trusted path only (the restore form also removes it),
stripped from the model-bound patch context, dropped from a `.agsnip` file and kept by the in-app
clipboard. An id this build does not know reads as unset. Pinned by `Tests/UI/Graph/ControlStyle/ControlStyleNodeTests.cpp`.

## Per-node `snapshots`

A node of a type with [module snapshots](../modules/snapshots.md) may carry a `"snapshots"` object:

```json
"snapshots": {
  "version": 1,
  "keptOut": ["mix"],
  "items": [
    {"name": "Dry", "colourIndex": 0, "position": [0.0, 0.5, 0.5], "values": {"time": 0.25, "feedback": 0.4}}
  ]
}
```

`position` and `values` are normalised, 0 to 1; `values` is keyed by parameter id. The key is emitted only while the
module has snapshots, and so are the `snapX`, `snapY`, `snapZ` and `snap3D` params. `"params"` then holds the resting
values.

`"perNote"` (`{"version": 1, "mode": "byHand", "smoothness": 0.25, "keys": [[60, 1]]}`) is there while [notes move
the ring](../modules/snapshots.md#notes-that-move-the-ring) or were set up to; `keys` pairs a MIDI note with a place in
`items`. Absent means Off. An unknown mode reads as Off and a key without its snapshot is dropped.

A Hosted Plugin's items also carry `"plugin": {"<parameter id>": 0.4}`, normalised, with only the parameters that
[differ between the snapshots](../modules/snapshots.md#a-hosted-plugins-parameters); `"leftOut"` beside `items` names
those that found no room. Ids the loaded plugin does not know are kept.

It is app data. A model's patch that carries it is refused (`PatchValidationError::SnapshotsNotAllowed`), the schema
never mentions it, and the model-bound context leaves out both the key and the Snap params. The trusted path applies
it: undo, projects, presets, the clipboard, and also a `.agsnip` file, since it is only names and numbers. Reading
sanitises: 64 snapshots, 64-character names, positions and values clamped to 0 to 1, unknown ids dropped, a missing or
unreadable value read as the parameter's default.

The hidden node that holds [a macro's snapshots](../modules/snapshots.md#one-map-for-a-whole-macro), type `"Macro
Snapshots"`, carries the same key. Beside `items` it has `"members"`, the uuids of the modules the map reaches, and each
item has `"members": {"<uuid>": {"values": {}, "plugin": {}}}`, both as above; `keptOut` and `leftOut` name a parameter as
`"<uuid>/<parameter id>"`. The macro names the node with its optional `"snapshotNode"` key. A model may not create the
type (`InternalModuleNotAllowed`), and the model-bound context leaves out the node, its cables and the attenuverters that
only feed it. In a snippet the uuids are the snippet's own node ids.

Hosted Plugin's Snap channels are 64 to 66, above the port limit of a model's patch (`kMaxPortIndex`); one that names
a port from 64 up on a Hosted Plugin is refused, as a connection or a modulation.

A cable into a Snap channel, or into a Pitch input the module has only for its snapshots, of a module that ends up without snapshots is dropped on apply.

Pinned by `Tests/Modules/Snapshots/SnapshotStorageTests.cpp` and `SnapshotNotesStorageTests.cpp`; for plugins by `Tests/Plugin/Snapshots/HostedSnapshotStorageTests.cpp`; for macros by
`Tests/Modules/Snapshots/MacroSnapshotPlaybackTests.cpp` and `MacroSnapshotCopyTests.cpp`.

## Reserved keys and forward compatibility

Parameter values are a flat scalar map, permanently. Time-varying data lives under the reserved
`"timeline"` root key, never in a polymorphic param value. This gives every older and newer build
something clear to do with it: old builds preserve it, new builds honour it, neither corrupts the
other's data.

`"timeline"`, `"macros"` (macro card layout), `"midiRemote"` (MIDI controller assignments), `"mixerPanLaw"` (the mixer's per-project pan law), `"mixerView"` (which mixer channels are pinned or hidden) and `"view"` (the graph canvas zoom and pan) are reserved root keys, all app-authored project data, and are **refused, not ignored**,
on the untrusted path (`PatchValidationError::TimelineNotAllowed` for the first). The validator lets
unknown keys through, so a future build that starts honouring one of them would otherwise silently
begin executing provider-authored data against patches accepted today. Refusing means that door can
only be opened by a commit that deliberately deletes the check. The trusted path — preset and undo
replay — accepts them.

The `"timeline"` refusal is permanent even though the AI *can* author timeline data: that data
arrives through a separate, separately-gated door — see
[`validateTimeline`](timeline-safety.md#the-two-door-model).

`graphToJSON` writes a root `"schemaVersion": 1` (`AIStateMapper::kSchemaVersion`). **Readers treat
an absent version as 1 and gate no behaviour on it** — the field exists so a genuinely breaking
format change can be detected later. Adding a property is always additive; never bump the version
for one.

None of `schemaVersion`, `uuid` or `"timeline"` appears in `getPatchSchema()` — every property there
is an invitation to emit it, and all three belong to the app. Pinned by
`AIStateMapperTest.SchemaOmitsReservedFields`.

Unknown top-level keys — anything besides `nodes`, `connections`, `modulations`, `mode`, `remove`,
`removeModulations`, `schemaVersion` — are preserved across a save/load round-trip by
`PatchDocument` (`Source/PatchDocument.h`). These preserved keys are inert: never interpreted, never
validated, never fed into any apply path, and present only on the user preset save/load path. Undo,
redo, snippets and AI apply all replay in-session graph state and must not resurrect file-level keys
into that flow.

## The module request

An [edit plan](timeline-ops.md#one-edit-plan) root may carry a `"module"` key: a request that the app group modules the
same patch creates into one folded custom module with a face ([custom module design](../macros/custom-module-design.md#ai-authoring)).
The model never writes `"macros"` (still refused above); it asks, and the app builds the macro.

```json
"module": {
    "name": "Wobble Bass",
    "members": [1, 2, 3],
    "face": {
        "width": 1,
        "rows": [
            {"title": "Tone", "items": [{"node": 2, "param": "cutoff", "label": "Cutoff"}]},
            {"title": "Wobble", "items": [{"node": 3, "param": "level", "label": "Wobble"},
                                          {"node": 3, "param": "rateSync", "label": "Speed", "widget": "choice"}]}
        ]
    }
}
```

- `name` (1 to 40 characters); `members`, 2 to 32 distinct ids of this patch's own `nodes`; `face.width` (optional,
  1, 1.5, 2 or 2.5 card columns, default 1); `face.rows`, 1 to 16 rows of `{title?, items}` with at most 96 controls
  in all. A control is `{node, param, widget?, label?}`: `node` one of the members, `widget` one of `auto`, `knob`,
  `knobLarge`, `faderV`, `faderH`, `toggle`, `choice`, `label` and `title` at most 40 characters. Every object is
  closed: an unknown field refuses the request. No positions, ranges, conditions or views: the app turns each row
  into a grid section and lays it out.
- **Its own gate** (`Source/AI/ModuleRequest.*`), in two steps. `readModuleRequest` checks the shape when the plan is
  read; after the patch phase `resolveModuleRequest` checks each member is a node the patch *created* (an id that is a
  live node's uid is an edit in a merge, and is refused), never an output module, and runs the built face through
  `validateMacroFace` with `macroFaceParamsInGraph`, the same gate a face from a file passes. Any refusal refuses the
  whole plan, preview and apply alike; the card shows the reason (a refused hosted plan is retried once with the
  reason, [chat-component](chat-component.md)).
- **Applying.** Inside the plan's one undo batch, after the new modules are placed, the app host
  (`TimelineOpsHost::buildCustomModule`, `MacroGroupController::addCustomModule`) groups the members into one collapsed
  macro at their top-left, splices every crossing cable through an auto port and sets the face. One Cmd+Z removes
  the modules, the macro and its face; a host that cannot group them puts everything back. A host without custom
  modules (`canBuildCustomModules()`, the plugin's and a patch-only apply) refuses a plan that carries one.
- **The plan card** says it: "Adds a custom module "Wobble Bass" with 3 modules and 3 controls on its face."
- **Who asks for it.** The hosted prompt (from version 14; the pin is `kProjectGeneratePromptVersion`) teaches the key and
  its schema offers it; the model sends it only when the person asks for one module or a custom module. The app
  accepts it from either provider.

Tests: `Tests/AI/ModuleRequestTests.cpp` (every refusal, a valid request, the card sentence),
`Tests/AI/AIIntegrationService/AIIntegrationServiceProjectEditModuleTests.cpp` (the plan rules through the service, then
the real host: one undo step, redo, save and reopen).
Proof: `Tools/ui-verify/scenarios/ai-custom-module-apply.yaml`.

## The quick controls request

A plan root may instead carry `"quickControls"`: controls of a sound the project already has, to put on the front of its
card. It has its own gate and must be the plan's only change: [quick-controls](quick-controls.md).

A plan root may also carry `"macroHeader"`: the icon, title size and between-the-ports choice of a custom module's
card. See [card header from the chat](card-header.md).

## Type strings round-trip

`graphToJSON` writes `getFactoryTypeName(processor)` and `applyJSONToGraph` feeds that string
straight back to `createModule`, so a mismatch is silent data loss on every save/load **and** every
structural undo, which replays the same JSON. `AIStateMapperTest.FactoryTypeNamesRoundTrip` walks
every factory key and fails on any mismatch; `AIStateMapperTest.ParamIdsGolden` does the same for
`paramID`s, which presets, undo snapshots and AI patches all address parameters by.
