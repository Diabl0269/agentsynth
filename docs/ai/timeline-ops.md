#Timeline Operations

`synth::TimelineOps` (`Source/Timeline/TimelineOps.h/.cpp`) is the **write** half of the timeline
seam: discrete, validated, previewable operations a model may ask for, applied to `TimelineDoc` as
one undo step. [Timeline safety](timeline-safety.md) is the gate they go through;
[arrangement context](arrangement-context.md) is the read-only context that lets a model know what
to ask for in the first place.

**Trust statement for `addInstrumentTrack`:** the model may bind only the `Track In` that op
creates. There is no `bindingUuid` and no plugin identity in the grammar, and `Track In` stays
non-authorable in patches (`kNonAuthorableModuleTypes`).

## The envelope

```json
{
    "timelineOps" : [
        {
            "op" : "addInstrumentTrack",
            "name" : "Lead",
            "instrument" : "Oscillator",
            "inserts" : [ {"type" : "Filter", "params" : {"cutoff" : 800}} ],
            "envelope" : {"params" : {"decay" : 0.3, "sustain" : 0}}
        },
        {"op" : "addTrack", "kind" : "midi", "name" : "Bass"}, {
            "op" : "placeClips",
            "track" : "Bass",
            "clips" : [ {
                "startBeat" : 0,
                "lengthBeats" : 4,
                "name" : "A",
                "notes" : [ {"startBeat" : 0, "lengthBeats" : 1, "pitch" : 36, "velocity" : 100, "channel" : 1} ]
            } ]
        },
        {
            "op" : "writeLane",
            "nodeUuid" : "...",
            "paramId" : "cutoff",
            "points" : [ {"beat" : 0, "value" : 800, "tension" : 0, "curve" : 1} ]
        },
        {"op" : "placeMidiClip", "track" : "Bass", "startBeat" : 0, "midBase64" : "<base64-encoded Standard MIDI File>"}
    ]
}
```

This is the **client** half of the capability. The private backend repo owns the **server** half —
the capability schema the model emits against, the counterpart of `getPatchSchema` for patches.
Nothing here trusts that schema: an envelope is re-validated locally whatever produced it.

| Op | What it does | What it deliberately does not do |
| --- | --- | --- |
| `addTrack` | Creates the **doc** track. `kind` is `"midi"` or `"automation"`. | No graph node, no Track In wiring — binding a track to a module is a routing decision about the user's own patch, so it stays a user gesture. The new track is unbound and the preview says so. `"audio"` is not offered: an audio track needs an asset, and assets are trusted-only. |
| `addInstrumentTrack` | Builds a **bound, playing** MIDI track exactly like "Add Track -> Instrument": `Track In -> instrument -> [Voice Mixer / ADSR+VCA as that flow decides] -> inserts ([default stages](#default-stages-and-inserts)) -> Gate -> EQ -> Compressor -> Channel Strip -> Master`, boxed into one macro named after the track, palette colour. `name` (required, `addTrack`'s rules, and **new** — no existing track may have it, since later ops address it by name); `instrument` (required: `kAuthorableInstrumentTypes` = Oscillator, Wavetable, Sampler, Drum Kit, Pluck, Mallet, Noise); `poly` (optional bool, Oscillator/Wavetable only; a Noise track is always mono, so `poly: true` on Noise is rejected); `sound` (optional string: one of the sound pack instrument ids in `CoreSounds.h`, honoured only when `instrument` is that sound's stand-in, else ignored and the track is built from the stand-in alone; see [song steps](song-steps.md#real-instruments)); `instrumentId` (optional int: inert to `TimelineOps` itself, an in-response node reference inside an [edit plan](#one-edit-plan)); `inserts` (optional, at most `kMaxInstrumentInserts` = 8, each `{type, id?, params?, state?}`, `id` likewise: an authorable module that is not a MIDI instrument or MIDI source and takes audio in and out, its `params` checked by `validatePatch`'s own `validateNodeParams` and applied through the untrusted apply path; `state` is accepted on a **Filter** insert only (its Custom shapes, the same untrusted `state` a patch node takes, sanitised by `FilterModule::setUntrustedExtraState`) and any other type with `state` is rejected);
`instrumentParams` (
    optional object : the instrument 's own params, e.g. `{"waveform": "Saw"}`, checked against the instrument type' s real params and applied to the built instrument; `poly` is
        refused there); `envelope` (optional object `{
    id ?, params ?}`, Oscillator/Wavetable only - see [the track's own envelope](#the-tracks-own-envelope)). Needs a host — see [below](#addinstrumenttrack). | No `bindingUuid`, no plugin identity, no default-track-preset lookup (the preview must describe what gets built). Never binds anything but the `Track In` it creates. |
| `placeClips` | Places clips, and their clip-relative notes, on a MIDI track targeted by exact name or `{
    "index" : N}`. | A name matching no track, or more than one, rejects the whole batch rather than guessing. A note is a closed object: `startBeat`, `lengthBeats`, `pitch`, `velocity`, `channel` and the per-hit drum settings below; any other key rejects. |
| `writeLane` | Find-or-creates the lane for `(nodeUuid, paramId)` on the document's Automation track, creating that track if there is none (it has no graph, so it cannot pick the owning track itself; after the batch the host's `assignLanesToOwners` moves each lane to the track that plays its module, inside the same undo step, so a lane only stays under Patch when no single track plays its module), then REPLACES every point in the written span (min to max beat of the payload, inclusive) in one `editBreakpoints` call. | Never sets a record mode; never widens a range. |
| `placeMidiClip` | Decodes `midBase64` and parses it with `MidiClipFile::importFromStream`, placing one clip per non-empty imported SMF track on the target MIDI track at `startBeat`. Clip length is `ceil` of its last note's end, floored at 1 beat, reusing `MidiClipFile::importIntoTrack`. | No paths, no plugin ids, no code — a `.mid` blob can only ever decode to notes, which is why this is the one op that accepts an opaque binary payload at all. |
| `setTempo` | Sets the project tempo to `bpm` (a number from 40 to 220, narrower than the transport's own clamp). The tempo lives on the transport, not in `TimelineDoc`, so it goes through the host (`TimelineOpsHost::setTempo`, with `canSetTempo()` to say a host can): a batch with this op runs inside `host->recordBatch`, and `MainComponentTimelineOpsHost` records the change as a transport undo step (`MainComponent::setTempoAsUndoStep`) inside the same undo group, so one Cmd+Z restores the tempo with the rest. The last `setTempo` in a batch wins. | Rejected with no host, or a host that cannot set it ("This build cannot change the tempo from here."). Never changes the time signature or loop. Validation never sets the tempo, only apply does. |
| `setSongKey` | Sets the project's song key from `root` (a note name: C, C#, Db, D, D#, Eb, E, F, F#, Gb, G, G#, Ab, A, A#, Bb, B) and `scale` (one of the names in `keyScaleGroups()`: Major, Natural Minor, the five modes, Major/Minor Pentatonic, Blues, Harmonic/Melodic Minor, Phrygian Dominant, Whole Tone; Chromatic is not a key). Built as `makeScale(root, scalePresetIndex(scale))`. Like the tempo it lives on the transport, so it goes through the host (`TimelineOpsHost::setSongKey`, with `canSetSongKey()`) and `MainComponentTimelineOpsHost` records it as a transport undo step (`MainComponent::setSongKeyAsUndoStep`) inside the batch's undo group: one Cmd+Z restores the previous key with the rest. The last `setSongKey` in a batch wins. | Closed object (only `op`, `root`, `scale`). Rejected with no host, or a host that cannot set it ("This build cannot change the song key from here."). Validation never sets the key, only apply does. |
| `addMarker` | Adds a marker `name` (1 to 40 characters) at `beat` (0 to `kMaxPpqUntrusted`) through `TimelineDoc::addMarker`; the preview folds all of a batch's markers into one phrase (`adds 3 markers ("Intro" at beat 0, ...)`, first four named). | No colour field (the doc's default applies). Rejects past `TimelineDoc::kMaxMarkers`. |
| `makeSection` | Turns the bars `[startBeat, endBeat)` (0 to `kMaxPpqUntrusted`, end after start) that already hold clips into a section called `name` (1 to 40 characters once trimmed) through `TimelineDoc::makeSection`, in the next palette colour (`sectionColourFor`, `SectionPalette.h`). A name an earlier `makeSection` of the batch used is refused. A name a section of the document already has is allowed: the new section takes the next free `<name> N` ("Chorus 2") and the batch's `placeSection` resolves to it. | Closed object (no colour, no id). Rejects an overlap with another section and the `kMaxSections` / `kMaxPlacements` caps. Clips are split at both edges at the app's fallback tempo (the ops only cut clips the batch placed). The preview folds a batch's sections into one phrase (`makes section "Chorus" (bars 5-8)`, bars numbered as the ruler numbers them, through time signature changes: `Transport/BarSpan.h`, from `TimelineOpsHost::tempoMap`). |
| `placeSection` | Plays the section called `name` (the one an earlier `makeSection` in the batch made, else the document's only section of that name) again at `beat`, with `SectionDropMode::Cover`. | Closed object. A name that matches no section, or several in the document, rejects the batch; so does a spot that overlaps another placement or runs past `kMaxPpqUntrusted`. Preview: `places Chorus at bar 9`. |
| `clearRange` | Removes the clips of the span `[startBeat, endBeat)` (0 to `kMaxPpqUntrusted`, end after start) on the MIDI tracks named in `tracks` (exact names; left out = every MIDI track) through `TimelineDoc::deleteRange` without rippling. A clip crossing an edge is cut and its part outside the span stays. Put it before the `placeClips` that fills the span: that is how "replace the drop" swaps the old clips instead of stacking new ones on them. Preview: `clears bars 5-8 on 2 tracks (Lead, Bass), removing 2 clips` (bars numbered as the ruler numbers them). One undo step with the placed clips, so one Cmd+Z brings the old ones back. | Closed object (`op`, `tracks`, `startBeat`, `endBeat`). A name matching no track or several, or a non-MIDI track, rejects the batch; a span with nothing in it is accepted. Never clears automation lanes, markers or sections, and never touches audio tracks. The hosted prompt must teach it before a model emits it; until then only the local schema offers it, and a hosted answer without it applies as before. |

## Note keys

A `placeClips` note accepts these keys, all optional (`TimelineOpsNotes.cpp`, `readNoteOp`). The drum-hit fields
use the Poly Sequencer's names and ranges and play as described in
[drum machine](../timeline/drum-machine.md#per-hit-settings-and-per-drum-length-in-playback).

| Key | Value | Default |
| --- | --- | --- |
| `startBeat` | number, clip-relative | 0 |
| `lengthBeats` | number above 0 | 1 |
| `pitch` | int 0 to 127 | 60 |
| `velocity` | int 1 to 127 | 100 |
| `channel` | int 1 to 16 | 1 |
| `chance` | int 0 to 100, the percent chance the hit plays on a pass | 100 |
| `repeat` | int 1 to 8, hits spread over one grid step | 1 |
| `flam` | true or false, a softer grace hit just before the hit | false |
| `nudge` | number -0.5 to 0.5, a fraction of the clip's grid step (negative = early) | 0 |
| `condition` | text `"h/o"`, 1 <= h <= o <= 8, plays on pass h of every o passes | `"1/1"` |

An out-of-range or mistyped value rejects the whole batch (never clamped), and the unknown-key error lists every key
above. The `timeline.generate` request pins `"promptVersion": 2`, the server prompt that teaches these fields; a
request without a version keeps getting version 1.

## The local path

The local (Ollama) path can author this envelope too, behind
`AIIntegrationService::setTimelineToolsEnabled`, which `MainComponent` sets on unconditionally, and
additionally gated on a timeline context being installed (`hasTimelineContext()`). While active,
three things change and nothing else:

- the system prompt gains a `TIMELINE & AUTOMATION OPERATIONS` section teaching the five original ops (`setTempo` and `addMarker` are in the grammar but not taught there; the song layout that produces them is the hosted prompt's),
  swapped into the existing history **in place**, so a mid-conversation toggle never clears the chat
  and off means byte-identical to the pre-timeline prompt;
- (Edit plans, `sendProjectMessage`, do not use this chat prompt: they send the app's own small local prompt plus
  a module table for the request as the system message, a user message byte-identical to the hosted one, and
  `AIStateMapper::getProjectEditSchema()` as the format; see [Ollama](ollama-provider.md#edit-plans-on-ollama).)
- the structured-output `format` becomes `AIStateMapper::getPatchSchemaWithTimelineOps()` —
  `getPatchSchema()` plus an OPTIONAL `timelineOps` array whose item schema is deliberately
  permissive (one object shape, only `"op"` required; it also offers `nodeId` and the modulation
  item's `destParam` for [edit plans](#one-edit-plan)). It is a grammar that lets the model express
  the ops, not a validator: `TimelineOps::validate` remains the gate, and the
  [reserved-fields rule](patch-format.md#reserved-keys-and-forward-compatibility) is untouched;
- the outgoing request grows an `## Automation targets` section
  (`buildAutomationTargetsSection()`): one line per uuid-bearing node listing its float parameter
  ids and RAW ranges, the addressing channel `writeLane` needs. Node uuids appear there **on
  purpose**, despite [arrangement context](arrangement-context.md)'s no-uuid rule: that rule keeps
  identifiers out of the human-readable summary, this section is what makes the grammar usable at
  all, uuids are random per-node identity and never a path or plugin id, and `validate()` only
  accepts pairs that resolve against the live graph anyway. Bounded to roughly 2000 characters,
  whole lines, with a truncation marker.

Extraction, validation, preview and Apply are unchanged and provider-agnostic either way: they act
on what a response actually carries, and the user's Apply click stays the write gate. Pinned by
`AIIntegrationServiceTest.TimelineToolsToggle*` and `AutomationTargetsSection*`.

## `addInstrumentTrack`

`TimelineOps` is static and only reads the graph, while the instrument-track build lives in the app
(macros, card placement). So the op goes through a **host seam**, `synth::TimelineOpsHost`
(`TimelineOps.h`), which `MainComponentTimelineOpsHost` implements and `MainComponentSetup.cpp`
installs on `AIIntegrationService::setTimelineOpsHost` beside the apply callback:

- `addInstrumentTrack(name, instrumentType, poly, inserts, envelopeParams)` — the app's own build
  (`MainComponent::buildInstrumentTrackBody`, shared with the menu), skipping the default track
  preset so the preview cannot lie, inside the batch's transaction. Returns an
  `InstrumentTrackBuildResult` — the uuids of the Track In, the instrument, each insert (in op
  order) and the envelope's ADSR (`envelopeUuid`, empty for a Sampler, Drum Kit, Pluck or Mallet) — which an [edit
  plan](#one-edit-plan)'s in-response references (an insert's `id`, the op's `instrumentId`, the
  envelope's `id`) resolve against. `TimelineOps` on its own never reads them. Returns `nullopt`
  having removed anything it created.
- `editableTimelineDoc()` — the live doc an edit plan writes to inside `recordBatch` (default null:
  that host cannot apply a plan).
- `recordBatch(mutation)` — runs the whole batch as ONE undo step over graph, timeline and macros
  (`AppUndoManager::recordGraphTimelineAndMacroChange`), then reconciles the timeline.

`validate(envelope, doc, graph, host)` fails an `addInstrumentTrack` op outright when `host` is null
("This build cannot create instrument tracks from here."). With a host it checks every field and the
inserts (no host needed for those), then adds just the MIDI track to the scratch doc so later ops in
the batch (`placeClips` by name, …) see it. **The graph side cannot be dry-run**: validation never
calls the host, so a factory failure surfaces at apply, where the host's `nullopt` makes
`apply()` restore the doc and report it, with nothing pushed to undo.

`apply()` keeps the plain `recordTimelineChange` path for a batch with no `addInstrumentTrack` op.
Otherwise it runs the batch inside `host->recordBatch`, and the op calls `host->addInstrumentTrack`
(which creates the doc track and the nodes) instead of `doc.addTrack`.

Preview parts, pinned by `TimelineOpsInstrumentTrackTest.PreviewStringsArePinned`:
`adds instrument track "Bass" (Oscillator with envelope and channel strip)`, `(Sampler with channel
strip)` for a Sampler (likewise `Drum Kit`, `Pluck`, `Mallet`), a `poly ` prefix before the type when `poly` is on, `, inserts: Filter,
Distortion` appended when the op has inserts, and `, envelope: attack 0.005, decay 0.2, sustain 0,
release 0.15` after that listing only the envelope params the op set (attack, decay, sustain,
release in that order, then any other by name; no suffix when it set none).

`instrumentParams` is read by `readInstrumentTrackOpFields` like an insert's `params`
(`validateNodeParams` on a probe of the instrument type), applied by the real host with
`applyUntrustedParams` before the build wires anything, and by the preview's stand-in instrument. The
preview adds `, instrument: waveform Saw` after the type.

### Default stages and inserts

An insert never stands beside an identical default stage (`MainComponentTrackDefaultStages`):

- **Filter:** when `inserts` names one, the build leaves its bypassed default Filter out; the op's Filter is the
  track's only one and keeps its place in the order. Two Filter inserts stay two.
- **A lane aimed at a module nobody created** ("nodeId" 3 when the answer's ids stop at 2) with `paramId` `cutoff` or
  `resonance` is re-targeted instead of skipped (`repairOrphanLanes`, `AIIntegrationServiceProjectEditLaneTarget.cpp`):
  to the one Filter the answer declares (an insert or a patch node of type Filter); else to the default Filter of the
  Oscillator or Wavetable track (built without a Filter insert) whose notes sound the most whole beats between the
  lane's first and last point (the answer's `placeClips` notes, clipped to their clips); a tie goes to a track whose
  name contains lead, melody, arp or acid, then to the last; when no such track plays in that span, to the last
  lead-like one, else the last such track, and then every point of the lane moves by the same amount so it starts at
  that track's first note (same length and shape, ending no later than the last placed clip), and the plan note says so
  ("... starting where the Lead comes in (bar 9)"). The plan note names the chosen track. `InstrumentTrackBuildResult::defaultFilterUuid` carries that Filter from the
  build (the app's and the preview's stand-in alike) and `bindReservations` binds the lane's id to it. The sweep then
  turns the bypassed Filter on, like any lane. With no Filter to take it the lane is skipped as before.
  In a local model's "song", a `cutoff` sweep that lands on such a default Filter is also opened up (`widenSweep`):
  closed end = the pitch of the track's middle note (its instrument's octave counted, 200 Hz to 1.5 kHz), open end =
  8 times that, at least 6 kHz and never less than what was written. Direction, beats and the points' places between
  the two ends stay, and each straight segment gets the tension that opens it by even musical steps. Without it a
  small model's 200 Hz to 2 kHz sweep starts under the notes (a fade-in) and stops before any overtone is through. A
  flat lane, a `resonance` lane, a lane on a Filter the answer described itself, and hosted answers keep their values.
- **Gate, Parametric EQ, Compressor:** a trailing run of inserts in that order is the channel's own stages, which
  take the params and are turned on. One placed earlier stays its own module: moving it would change the order.
- **An edit on an existing track** that sets or modulates a bypassed Filter's cutoff or resonance without naming
  `bypassed`, or writes a lane to one of the two, turns that Filter on.

### The track's own envelope

An Oscillator or Wavetable track gets an ADSR and a VCA from the build; nothing else could reach that
ADSR, so a model could not make a pluck or pad on a new track. `envelope` is `{
    "id"
        : <int>
          ?
          , "params"
          : {<ADSR param id> : <raw value>}
          ? }`, closed to those two keys:

- `params` are checked by `validateNodeParams` against a real ADSR (the helper an insert's `params`
  use), then handed to the host, which applies them with `applyUntrustedParams` to the ADSR it built
  (`MainComponent::applyInstrumentEnvelopeParams`, the poly and the mono path alike). `poly` is
  rejected in them: the track's own `poly` decides whether the envelope is per-voice.
- A Sampler plays through its own one-shot envelope, so `envelope` on a Sampler is rejected with
  `Sampler tracks have no envelope; leave "envelope" out.` A Drum Kit synthesizes every drum with its own
  envelopes, so it gets the same rejection (`Drum Kit tracks have no envelope; leave "envelope" out.`) and its
  `poly` is refused too; so are Pluck and Mallet, which decay every note themselves and run eight voices of their own. `TimelineOps::instrumentOwnsItsEnvelope` is the one place that names these four. **Noise** gets the ADSR + VCA like a raw Oscillator (so `envelope` is accepted) but takes no MIDI, so the build draws no `Track In -> Noise` cable and gates only the ADSR; `TimelineOps::instrumentSupportsPolyTrack` is the one place that names the two instruments with a poly mode. The kit is
  one track with a note map (36 kick, 38 snare, 37 rim, 39 clap, 42/44 closed hat, 46 open hat, toms 41 to 50,
  49 crash, 51 ride; [module doc](../modules/modules.md#drum-kit-module)); the local-model system prompt teaches it.
- `id` is inert to `TimelineOps`; in an [edit plan](#one-edit-plan) it names the ADSR, so a
  modulation can use it as `source`, a `writeLane` as `nodeId`, and `remove` can delete it. That is
  how "plucky" (sustain 0, short decay) and "filter envelope" (the track's envelope onto a Filter
  insert's cutoff) are expressed without a free ADSR node that nothing triggers.
- Params go through the untrusted apply path, which rescales only a `[0,1]` value the parameter's
  range cannot hold ([patch-preview](patch-preview.md)): an ADSR decay of 0.2 s lands as 0.2 s.

The same field exists server-side in the hosted `project.generate` contract. The local prompt teaches
it with the sound-design words (pluck, pad, filter envelope, acid -> parameter values) and three
worked responses, only while the timeline tools are on; `Tools/AIEvalHarness --mode project` scores
whether an answer has the right shape ([harness](#measuring-sound-shape)).

Tests: `Tests/Timeline/TimelineOpsInstrumentTrackTests.cpp` (a fake host: field and insert checks,
previews, one undo step, host never called for an invalid batch) and
`Tests/Mixer/ChannelFlow/ChannelFlowTimelineOpsHostTests.cpp` (the real host end to end).
`clearRange`: `Tests/Timeline/TimelineOpsClearTests.cpp` (clear then place leaves no old clip in the span, one undo step, field checks, preview); the routing table in `Tests/UI/Assistant/AIChatComponent/AIChatComponentSongTests.cpp` keeps "replace the drop" an edit.
`setTempo`, `setSongKey` and `addMarker`: `Tests/Timeline/TimelineOpsTempoMarkerTests.cpp` (bounds, previews, the host call, all-or-nothing) and, for the one undo step with the tempo through the real host, `Tests/Mixer/ChannelFlow/ChannelFlowProjectEditTests.cpp`.

## One edit plan

A response root may carry patch keys (`nodes`, `connections`, `mode`, `remove`, `modulations`,
`removeModulations`) **and** a sibling `timelineOps` list that refer to each other: a modulation
onto an insert the same response builds, a `writeLane` on a node the patch creates.
`AIIntegrationService::previewProjectEdit` / `applyProjectEdit`
(`AIIntegrationServiceProjectEdit.cpp`, reading and running in
`AIIntegrationServiceProjectEditRun.cpp`) treat such a root as ONE plan. This is the client half of
the hosted `project.generate` capability (`ProjectEditEnvelopeSchema` server-side). Each half still
passes its own gate (`validatePatch`, `TimelineOps::validate`); the plan adds these rules on top:

- **One id namespace.** Patch node ids, every `instrumentId`, every `envelope.id` and every insert
  `id` must be distinct, and each must be a non-negative integer id; a repeat rejects the whole plan
  with a message naming the id and both uses, except a repeated `instrumentId`, `envelope.id` or insert `id`, which is
  [left out and noted](#one-bad-detail-does-not-sink-the-plan). An `instrumentId`, `envelope.id` or insert `id` that is
  already the uid of a live node is treated the same way (a merge patch addresses live nodes by uid, so it would name two nodes).
  A plan whose only bad details are such left-out ids still runs (an id left out is not counted toward the
  bad-detail limit). **Filter modulation at an undefined id:** with exactly one `addInstrumentTrack` in the
  response, a modulation of `cutoff` or `resonance` whose `dest` no node, instrument, envelope or insert defines is
  pointed at that track's Filter insert (added under that id when the track has none), with a note; with two new
  tracks it still refuses as an unknown destination.
- **Mode.** With a track-creating op (`addTrack`, `addInstrumentTrack`) the patch runs as a merge
  (an absent `mode` counts as `merge`); `"replace"` runs as a merge with a note, since a replace would delete the
  instruments step 1 built and a small model writes it next to added tracks out of habit. Without one, `merge`/`replace` mean what they say and an absent `mode` is a replace
  with `applyPatch`'s one-directional repair (a replace that is rejected but validates as a merge
  runs as a merge). The patch phase also gets `applyPatch`'s structural gate in the preview.
- **Fixed apply order**, whatever order the list is in:
  1. track-creating ops, in list order;
  2. the patch, through `validatePatch` / `applyJSONToGraph` with a `PatchIdScope`: each
     `instrumentId`, `envelope.id` and insert `id` is **bound** to the node its build returned
     (`InstrumentTrackBuildResult`, captured by a recording host), so connections, modulations (as
     `source` or `dest`) and `remove` may name it; an `envelope.id` on a build that returned no
     `envelopeUuid` fails the plan, and every node step 1 created is **hidden** from the raw-uid namespace
     (the model never saw those uids; letting `57` address one would make it an edit at apply but a
     new node in the preview). A patch node reusing a bound id is `DuplicateNodeId`;
  3. every other op (`placeClips`, `writeLane`, `placeMidiClip`), in list order.
- **`writeLane` addressing.** Exactly one of `nodeUuid` (a node that already exists) or `nodeId` (a
  patch node id, `instrumentId`, `envelope.id` or insert `id` from this response) - both or neither
  [skips that op](#one-bad-detail-does-not-sink-the-plan). A
  `nodeId` is rewritten to the `nodeUuid` of the node that id denotes after step 2, on a fresh copy
  of the ops in every run, so **`TimelineOps` only ever sees uuids** (on its own it still refuses
  `nodeId` as an unknown field). `applyJSONToGraph` mints a uuid for every node it creates, which is
  what makes a patch node addressable right after step 2.
- **Preview mutates nothing.** The live graph is trusted-replayed into a scratch, the doc copied
  through `toVar`/`fromVar`, and the SAME `runPlan` the apply uses runs all three phases on the
  copies. Track builds go to a stand-in host: the doc track for real, and on the scratch graph only
  unwired nodes of the instrument and insert types (insert params applied) carrying uuids, plus an
  unwired ADSR carrying the envelope params for an Oscillator/Wavetable, so a `destParam` onto an
  insert, a modulation from an envelope id and a lane's range check resolve against real processors. **The graph
  side of a track build is still not dry-run** - the stand-ins have no Track In binding, envelope,
  channel strip or macro. The preview text is the patch phase as a sentence (what a merge changes,
  from `computeDiff`; what a replace contains, from `summarizePatch`) followed by `TimelineOps`'s
  own sentence for both op phases.
- **One undo step, all or nothing.** Apply previews first, then runs the three phases inside ONE
  `TimelineOpsHost::recordBatch` (`recordGraphTimelineAndMacroChange`). The op phases use
  `TimelineOps::applyInsideTransaction`, the batch runner `apply()` wraps, which assumes the caller
  validated (the plan validates each phase right before running it) and holds the transaction.
  `aiPatchAboutToApply` fires before the batch and `aiPatchApplied` after it; on undo and redo the
  transaction's own snapshot actions detach the module components before a processor is freed and
  refresh the canvas after, as for every graph-changing track flow
  ([engine](engine.md#undo-and-redo)).
- **Backstop.** A phase failing after the preview passed is unreachable for a patch or a doc-only
  op (the preview ran the same code on identical copies) and reachable only through a host build
  failing. Then the doc is restored from its pre-batch `toVar()` and the graph from a pre-batch
  trusted `graphToJSON()` replay (`applyJSONToGraph(..., clearExisting=true, trusted=true)`), and the
  failure is returned. The host's macro set is not restored here: the real host removes what a
  failed build made, but an earlier successful build in the same plan keeps its macro.

Asking for a plan: `sendProjectMessage` - see [engine](engine.md#request-flow). The hosted body pins `promptVersion` 16 (`kProjectGeneratePromptVersion`): 2 teaches `envelope` and
`instrumentParams`, 3 the whole-track rules, 4 a song layout the server expands into ordinary clips, 5 the
`setTempo` and `addMarker` ops it derives from that layout's bpm and section names, 6 the whole drum kit on one `Drum Kit` track, 7 a sequencer's pattern as the node's `state` (see [patch format](patch-format.md#per-node-state)), 8 the song key (a `songKey` context line and the `setSongKey` op), 9 new and edited Sequencers stay on Follow Song Key, 10 a part is played by clip notes OR a Sequencer / Poly Sequencer wired to the track's `instrumentId`, never both, and a request for accents gets a real step-velocity spread, 11 the same with the cable written as a MIDI cable (`srcPort` and `dstPort` -1) and `run` 1 on the sequencer, 12 the same, told that a new Oscillator or Wavetable track already carries a bypassed Filter after its envelope, 13 the same, asked for up to three follow-up `suggestions`, 14 a `module` request for one custom module, 15 a question gets a root `answer` in words and changes nothing, 16 a `quickControls` request puts [knobs for a sound the project has](quick-controls.md) on its card. The app backs both up in `readPlan` ([`SoundShapeChecks`](../../Source/AI/SoundShapeChecks.h)): a sequencer cable to a new track's instrument with a port >= 0 is rewritten to -1/-1 (`applyJSONToGraph` would otherwise drop it, a sequencer having no audio output), a wired sequencer with no `run` gets `run` 1 (it is silent while Run is off), a sequencer wired to a track's instrument is also cabled (MIDI, -1/-1) to that track's `envelope` id, because the track's ADSR otherwise hears notes only from Track In and, with no clips, never opens (the render was silent), clip notes (`placeClips`) and `placeMidiClip` ops on a sequencer-driven track are dropped, whether the track is named or given as `{"index": N}`, and a flat accent spread is noted. Short patterns are then made playable (`repairNotePatterns`, a small local model's habit): on a `Drum Kit` track the response adds, a note on a pitch no drum plays moves to the drum the track name, else the request, names (kick 36, snare 38, clap 39, hat 42; else the kick), and back-to-back `placeClips` clips each shorter than a bar on one track are joined into one clip rounded up to whole bars (a note start written as a timeline beat past its clip's end is read as one); short clips with gaps between them are left as written. Each repair is a plan note. A local answer's "song" is repaired before it is expanded (`repairSongBars`, [`SongBarRepair`](../../Source/AI/ProjectGenerate/SongBarRepair.h); a hosted answer arrives already expanded): a pattern that stops before its "bars" count repeats its written bars up to it (a pitched part, on an instrument other than a Drum Kit or Sampler, with two or more different pitches, repeats them rearranged: each repeat shifts the pitches along the written order and the last plays them reversed, so the line varies but stays in key; a drum part repeats unchanged), and notes written past the count are left out instead of the whole pattern being skipped. A silent gap between written bars and a pattern of one note are left as written. A track none of whose patterns any section plays gets its first pattern added to the sections that play the most patterns. A request without a version gets prompt 1, so an older app never receives fields it would reject. The body also carries `midiCcMorph3d: true` (this build has the MIDI CC module and the 3D morph map); without it the service neither lists nor accepts them. It carries `macroHeader: true` for the same reason: this build applies a [card header](card-header.md). Tests:
`Tests/AI/AIIntegrationService/AIIntegrationServiceProjectEditTests.cpp` (the rules, the preview, the
backstop through a failing fake host, both request shapes),
`Tests/AI/AIIntegrationService/AIIntegrationServiceProjectEditSkipTests.cpp` (a bad detail is skipped, clamped or
left out; the refusals),
`Tests/Mixer/ChannelFlow/ChannelFlowProjectEditTests.cpp` (the apply order and the one undo step
through the real host), `Tests/AI/AIStateMapper/AIStateMapperIdScopeTests.cpp` (the scope).

### Undo and Apply again on the card

`applyProjectEdit` returns the LIVE project before and after its one undo step (`ProjectEditResult::liveBefore/liveAfter`,
a `planrevert::PlanSnapshot`: graph, timeline, macros, tempo, song key; the preview's `patchBefore/After` are of a scratch
graph and number new nodes differently, so they are never used to revert). A card's Undo reads the project now and calls
`planrevert::revert(before, after, current, keepMine)`: wherever the project still holds the plan's value the old value
returns, where the user moved a setting the plan also changed the question is asked (`keepMine` keeps theirs), nodes and
timeline entries are matched by `uuid` / `id` (a node the plan added goes, one it removed returns with its cables; a
cable or modulation naming a gone node is dropped), unkeyed arrays are sets. The result goes back through
`AIIntegrationService::restorePlanSnapshot`: inside ONE `recordBatch` (graph by `applySnapshotPreservingNodes`, timeline,
macros, tempo and key through the host), with `aiRestoreAboutToStart` / `aiPatchApplied` around it and
`aiNodesAboutToGo` before a processor is freed, so the editor lets go of those modules only and the rest
[glide](../layout/undo-glide.md#a-new-edit-that-moves-like-an-undo). It is a new step: the card never pops the shared stack, Cmd+Z
brings the plan back and Shift+Cmd+Z undoes it again. Apply again is the same call with before and after swapped and no
keep-mine. `planrevert::stateOf` reads where the plan's values are (applied / undone / changed) so a card follows Cmd+Z.
A card's undone state is kept on its message (`MessageData::planUndone`), so a transcript redrawn by a later answer
still shows it undone.
`PlanTrackRename` renames a plan's new tracks whose names are taken (every op field that names a track: `addTrack` and
`addInstrumentTrack` `name`, `placeClips` and `placeMidiClip` `track`, `clearRange` `tracks`) for an Apply again with no
snapshots. Tests: `Tests/AI/PlanRevert/`, `Tests/AI/AIIntegrationService/AIIntegrationServicePlanRevertTests.cpp`.

### Where a new part goes

`planplace::placePlan(plan, project, request)` (`AI/PlanRevert/PlanPlacement.*`, pure functions) works out whether a
plan's new part meets notes that are there and makes the plan for one choice; the original is never changed.
`previewProjectEdit` and `applyProjectEdit` take the request as an optional second argument (none = the plan runs as it
is) and give back the `Placement`.

- **In the way**: a MIDI track of the same name or the same kind of part (`roleOfName`: drums, bass, lead...) with notes
  in the plan's bars. Bars are the song's own whole bars (`planplace::Project::meter`), so the range Replace clears is the range it names.
- **The plan builds a track** (`addInstrumentTrack`). New track numbers it (`renameClashingTracks`). Replace and Merge
  drop the op and point its clips at the track that is there; everything that hung on the dropped modules goes too
  (`dropModules`: cables, modulations, lanes, LFOs left with nothing to move). Replace adds one `clearRange` over the
  covered bars.
- **The plan writes on a track that is there** (`placeClips`). Replace clears the covered bars, Merge does not. New track
  needs a second track with the same sound: `TimelineOpsHost::duplicateTrackSound`, the app's own Duplicate, run inside
  the same undo step before the plan. It is a call on the host and **not** a `timelineOps` op, so a model's plan cannot ask
  for it. Where it cannot be made the choice is off with the reason.
- Automation and audio are never cleared.
- **A song**: Replace clears the song's bars on every MIDI track, Merge matches each part to a track of its kind and
  builds the rest.

Tests: `PlanPlacementTests.cpp`, `AIIntegrationServicePlacementTests.cpp`.

### One bad detail does not sink the plan

A plan whose tracks and notes are fine loses only the detail that is wrong, and says so
(`ProjectEditResult::notes`, plain words; the chat's plan card puts each on the row it affects or, for a dropped
curve, on its "Not done" line, and Show details names every one: see [chat-component](chat-component.md)). Each
timeline op also reports one effect for the card (`TimelineOpsResult::effects`, `TimelineOpsEffects.cpp`: added,
removed or changed, a kind, a part and a detail). In `readPlan` and phase 3 of `runPlan`:

- **Skipped:** a `writeLane` that names its node wrongly (neither or both of `nodeUuid` / `nodeId`, a `nodeId`
  the response never creates or that clashed, a node the patch removed again, a `nodeUuid` no module has) or
  a parameter its module does not have (`repairWriteLane`, `Source/Timeline/TimelineOpsLaneRepair.cpp`). The op
  leaves the plan before `TimelineOps` sees it; `Plan::otherOpIndex` follows the ops that stay, so messages still
  carry the response's own `timelineOps[i]`.
- **Left out:** an `envelope.id` or insert `id` that repeats another id or names a live node. The track is built
  as asked; the id binds nothing, and a `writeLane` naming it is skipped (`Plan::unusableIds`), since it could
  mean either module.
- **Repaired:** a `"nodeId"` on any op but `writeLane` (the local grammar offers the field on every op, and a
  small model adds it to `addInstrumentTrack`) is dropped with a note before `TimelineOps` would refuse it as
  unknown. Not counted as a bad detail.
- **Repaired:** a merge that removes a track's own Gate, Parametric EQ and Compressor keeps them
  (`keepChannelStages`, `AIIntegrationServiceProjectEditKeepStages.cpp`, run before `validatePatch` and never
  loosening it), unless the request says to remove, delete or replace something. The removed stages must be one
  run (each feeds only the next, the last feeds one module); the id is dropped from `remove` and every new cable
  that ended on the module after the run now ends on the first kept stage, on the channel the last stage fed it from.
  The note reads "kept the track's Gate, EQ and Compressor and put the new effects before them". An unclean run
  (stages that do not form one chain, or a cable with no matching channel) leaves the plan as sent. Not counted as
  a bad detail.
- **Repaired:** an effect a merge wires between two live modules sits in the chain
  (`cutCablesUnderInsertedEffects`, `AIIntegrationServiceProjectEditInsertCuts.cpp`, right after the patch applies,
  in preview and apply alike, inside the same undo batch). A merge has no way to cut a cable, so without this the old
  cable A->B ran beside A->effects->B (dry doubled, wet summed). When an A output feeds new modules (a macro port the
  live apply mints counts as new) that reach B through new modules only, and that output already feeds that B jack, that
  cable is removed. When the plan routed only the left leg of a stereo source (a split Filter), the right leg takes
  the same route through the new modules instead of staying dry beside them; any other output the plan did not route is
  left alone; cables whose ends the
  plan removes, and wiring to a module A never fed, cut nothing. Not done when the request asks for parallel, send,
  alongside or blend. The note reads "put the Delay and Reverb in the chain between the Filter and the Gate".
- **Repaired:** an orphan `cutoff` / `resonance` lane (above, [default stages](#default-stages-and-inserts))
  goes to a Filter that exists, with a note such as "the filter sweep was put on the Lead track's filter". Not
  counted as a bad detail.
- **Clamped:** a `writeLane` point outside the parameter's range moves to the nearest end of it (the same
  bounds `runWriteLane` enforces, including an existing lane's narrower range). Not counted as a bad detail.
- **Still refused,** with the first bad detail's own message: more than `kMaxBadDetails` (3) skipped or left-out
  details; a bad `instrumentId` (every other id of the track hangs off it) or any error in a track op or
  another op kind; nothing left to apply; a plan that builds tracks but places no notes once the bad
  details are gone.

### Where things land

Positions are the app's, not the model's: a plan rarely sends `"position"`, and the canvas has no cards
while the batch runs (`aiPatchAboutToApply` detached them). Both rules below run inside the plan's one
undo step.

- **A new track goes below every existing one.** `addInstrumentTrack` places its Track In, and so the
  whole channel row and its macro, with the same `GraphEditor::findLeftEdgeSlotBelowModules` "Add Track"
  uses: the left edge, one gap below the lowest card, collapsed macro card or open macro hull. While
  the cards are detached, `MacroGroupController::placementBlockers` and the open-hull union read each
  node's model rect instead (stored `x`/`y`, estimated card size, `ModelCardBounds.h`), so existing
  track macros still count. On an empty canvas the track lands where it always did. "Add Track" itself is unchanged, since its cards are
  attached.
- **A new module goes beside what it connects to.** After the patch, `TimelineOpsHost::placeNewModules`
  gets every node the plan created; the app host (`synth::placeNewModulesBesideConnections`,
  `Source/UI/Graph/NewModulePlacement/`) places the ones with no stored position, one at a time:
  1. the source of a connection or modulation into an already-placed node goes **left** of its first
     such destination, on that node's row;
  2. otherwise the destination of a connection from an already-placed node goes **right** of it;
  3. otherwise below the last node it placed (the canvas' left edge below everything, for the first).

  The spot is walked down in grid steps (`LayoutUtil::findFreeSlotBelow`) until it clears every
  placement blocker, so it never covers a card; a "left of" spot that would cross the canvas origin
  is clamped there and walks down too. A placed node counts as placed for the rest, so a chain with no
  positions lays out left to right. A modulation's attenuverter is looked through (LFO -> Filter);
  MIDI cables and the output dock (Master, Rec Tap, Audio Output) never anchor, because the merge
  auto-wires MIDI from whichever source it finds first and the dock sits right of everything. A node
  anchored on a macro member joins that macro (`addSelectionToMacro`, no undo record of its own),
  lands inside its outline clear of every member, hidden ones included, and the macro makes room:
  the cards it pushes glide (`CardGlideAnimator`). Undo restores the whole plan in one step; that
  restore rebuilds the cards, so it lands at once. A **Poly MIDI** node (the Poly click inserts it) goes
  left of the module it feeds like any source, but inside a macro it first looks for room that is already
  there: from that spot nudged right and down the macro's member span, the first clear spot left of the
  module it feeds, so the macro does not grow (only a macro with no such room falls back to the walk-down
  and grows). Outside a macro it sits on that module's row, right of its MIDI source.

Tests: `Tests/Mixer/ChannelFlow/ChannelFlowProjectEditPlacementTests.cpp`, and the walk-down in
`Tests/UI/Layout/LayoutUtilTests.cpp`.

## `placeMidiClip` and the `.mid` blob

Every other op in this grammar is closed field by field. `placeMidiClip` is the one exception that
accepts an opaque, base64-encoded blob, and it is safe to accept specifically *because*
`MidiClipFile::importFromStream` (`Source/Timeline/MidiClipFile.h`) is the safest surface available:
a Standard MIDI File can only ever decode to notes — pitch, velocity, channel and timing. There is
no way to encode a file path, a plugin identifier or code inside one, unlike almost any other blob a
model could hand back. `placeMidiClip` reuses that exact importer, the same strict parser a user's
own MIDI-file import goes through, rather than a looser variant for AI input.

Bounds, in the order they are checked:

- **`midBase64` size**, against `TimelineOps::kMaxMidBlobBytes` (262144), checked on the
  STILL-ENCODED string *before* any decode is attempted, so an oversized blob is rejected as cheaply
  as any other length check rather than by allocating a decode buffer for it first.
- **Decodability** — invalid base64 is rejected outright.
- **`MidiClipFile::importFromStream`'s own checks** — not a readable SMF, SMPTE time format (PPQ
  only), or any one imported track's note count over `TimelineDoc::kMaxNotesPerClip` all reject the
  op. An import failure never means "import what parsed and drop the rest".
- **An empty result** — a blob with no notes in it is refused; there is nothing to place.
- **The batch's own note and clip caps** — every note the blob contains counts toward
  `kMaxTotalNotesUntrusted` exactly like a `placeClips` note does, and the target track's clip count
  is checked against `TimelineDoc::kMaxClipsPerTrack` before anything is placed.

Any failure at any of those steps rejects the WHOLE batch, the same all-or-nothing contract every
other op has.

## Linked clips

Every op adds new clips; none edits a clip that already exists, so an op never lands on a
[linked clip](../timeline/linked-clips.md) and the grammar has no link field. Editing a linked clip
edits its whole group: any later path that changes an existing clip's notes has to go through the
`TimelineDoc` note mutators, which rewrite every member of the group in the same mutation (one undo
step). The arrangement summary marks linked clips `(linked)` so the model knows a repeated pattern is
shared. A clip's swing is a clip setting the AI does not set; AI-placed clips play straight.

## Sibling, never nested

`timelineOps` sits **beside** a patch, never inside one. `validatePatch(trusted=false)` refuses a
`"timeline"` key in patch JSON and always will (see
[the two-door model](timeline-safety.md#the-two-door-model)). `"timelineOps"` is a different key, so
a single structured response may legitimately carry a patch and an ops envelope on the same object,
and each is validated and applied by its own gate with its own Apply button. Pinned by
`TimelineOpsTest.PatchGrammarStillClosed`: the document dialect smuggled in under `"timeline"` is
refused, while the same intent as a sibling `timelineOps` key is accepted by both halves.

## Trust posture

`validate()`, then preview, then the user clicks Apply, then `apply()`. Nothing is applied because a
model asked for it; a person agrees to it first, having read a summary of what it does. This is
identical to a patch's posture: both reach the user on the one edit-plan card.

- `validate()` mutates nothing and returns `previewText`, a deterministic sentence:
  `Adds midi track "Bass" (unbound - bind it in the timeline panel); places 1 clip (8 notes) at 0-4
  on "Bass"; writes 12 points to Filter cutoff over beats 0-11`. A bound module is named by its
  **display name**, never its uuid, on the write path as well as the read path. The chat keeps the
  sentence in beats, which is what a reply on the card or an agent's ask sends; the card itself shows
  bars (`planplace::beatsAsBars`: "in bars 5-8", the song's whole bars, as the clear line counts them).
- The per-op checks are [`validateTimeline`](timeline-safety.md)'s, **reused rather than
  re-stated**: the same caps (`TimelineDoc::kMax*`, `kMaxTotalNotesUntrusted`, `kMaxPpqUntrusted`),
  the same bounds, and the same rule that untrusted input is **rejected where a trusted path would
  clamp** — pitch 200 is refused, not rewritten to 127; a breakpoint outside the **live**
  parameter's range is refused, not pulled inside it. Two more caps bound the batch itself:
  `kMaxOps` (64) and `kMaxNameChars` (128); a third, `kMaxMidBlobBytes` (262144), bounds only
  `placeMidiClip`'s `midBase64`.
- **Capabilities are absent from the grammar, not refused field by field.** An op has no
  `assetRef`, no `recordMode`, no `bindingUuid`, and no kind beyond `midi` and `automation`
  (`addInstrumentTrack` binds only the `Track In` it creates). A
  `.mid` blob is not an exception to this, because it can only ever decode to notes. Unknown fields
  *inside* an op are **rejected**, so a future field cannot be smuggled past a gate that never
  inspected it — the same reasoning as `validateTimeline`'s unknown-top-level-key refusal. Unknown
  keys at the *envelope root* are ignored, because that is where the sibling patch's own `nodes`,
  `connections` and `mode` live.
- **All-or-nothing, and the preview cannot lie.** `validate()` runs the batch against a throwaway
  copy of the document (`fromVar(doc.toVar())`, replaying the app's own serialisation, which is
  trusted by definition) and `apply()` runs the *same code* against the real one, so every op sees
  the effect of the ones before it and no preview can describe an apply that then fails. A rejection
  means the live doc was never touched at all.
- **One undo step.** The whole batch runs inside a single `AppUndoManager::recordTimelineChange` (or,
  with an `addInstrumentTrack` op, the host's graph + timeline + macro transaction), so
  however many tracks, clips, notes and breakpoints it touches, one `Cmd+Z` reverts all of it — the
  contract `MidiRecorder::stopAndCommit` already relies on for a take's clip plus its notes.

## The chat seam

`AIIntegrationService`, once `setTimelineContext()` has wired the live timeline in, exposes:

- `extractTimelineOps()` — the same extraction `applyPatch` performs, returning the parsed root when
  it carries a `timelineOps` key. It keys on **presence**, not well-formedness, so a malformed
  envelope is surfaced as a visible rejection instead of being silently dropped.
- `previewTimelineOps()` — the validate step.
- `applyTimelineOps()` — routes through a `TimelineOpsApplyCallback` that
  `MainComponent::initialiseCommon` installs. The service holds the doc only as a `const` pointer
  and owns no undo manager for it, so the **host** supplies the write path, which is what puts an
  AI-applied batch on the same shared undo stack as the user's own edits.

The chat does not call these three. It treats every answer that changes the project as one
[edit plan](#one-edit-plan): `AIChatComponent` sends an edit request through `sendProjectMessage`
once a timeline is wired in, previews the answer with `previewProjectEdit` and renders ONE
`EditPlanCard` whose single **Apply** calls `applyProjectEdit`, whatever the answer holds: a patch,
`timelineOps`, or both. A refused plan gets the card with the reason and **no button**, because a
suggestion that cannot be applied must still say why but must not look clickable. The envelope
methods above remain the seam for the service tests, the eval harness and `TimelineOps`'s own
round trip. See [chat component](chat-component.md#one-answer-one-card).

Tests: `Tests/Timeline/TimelineOpsTests.cpp` — per-op apply, one-step undo, all-or-nothing with the
failing op named by index, caps and bounds, the ungrammatical capabilities, pinned preview strings,
the patch-grammar pin, and the service seam end to end.

## Measuring sound shape

Valid is not the same as right: a plan can preview fine and still leave the envelope at its default
(sustain 1, a drone) or add an ADSR nothing triggers. `Source/AI/SoundShapeChecks.h` holds pure
checks over a parsed response root: `checkPattern` (every added track gets clips of at least a bar with at least 4
notes, only kit pitches on a Drum Kit track, optionally a kick on every beat), `checkPluck` (some envelope with sustain <= 0.01, decay <= 0.5,
attack <= 0.02), `checkFilterEnvelope` (a modulation whose source is an envelope - an
`envelope.id` of the response, or an ADSR node of the response or the existing patch - and whose dest
is a Filter, by `destParam` `cutoff` or the Filter's cutoff port; a Filter insert of a new track must be
moved by that track's own `envelope.id`, since any other envelope follows another track's notes) and `checkAcid` (that, with the
`LPF24` filter type, resonance >= 60% of its range, envelope sustain <= 0.3 and a Saw or Square
oscillator: an `instrumentParams.waveform` of the new track, or an Oscillator node of the response or
the existing patch). A param the response
leaves out is judged at the module's own default. Tests: `Tests/AI/SoundShapeChecksTests.cpp`; the
prompt's three worked responses are previewed and scored in
`AIIntegrationServiceProjectEditTests.cpp`. `Tools/AIEvalHarness --mode project` sends its requests
through `sendProjectMessage` and prints per scenario whether the plan was valid and whether its shape
is right ([README](../../Tools/AIEvalHarness/README.md)).

## Measuring validity

`Tools/TimelineOpsHarness` is the timeline counterpart of `Tools/AIPatchHarness`, adapted to a seam
that has no live model to replay against: a `timelineOps` envelope's validity is a deterministic
function of `TimelineOps::validate` and a fixed graph, so what it measures is a fixed set of
**recorded fixtures** (`Tools/TimelineOpsHarness/Fixtures/*.json`) rather than prompts sent to
Ollama. The scenario set spans a valid three-op envelope; a valid `placeMidiClip` carrying a real
base64 `.mid`; notes over `TimelineDoc::kMaxNotesPerClip`; a `writeLane` value outside the live
parameter's range; an unknown op field; a SMPTE-format `.mid` blob; a `midBase64` over
`kMaxMidBlobBytes`; a valid `addInstrumentTrack` with one Filter insert followed by `placeClips` on
its new track (checked with a validation-only stub host, since the op refuses without one); and the
two-door pin — a timelineOps-shaped payload smuggled under a patch's
`"timeline"` key, checked through `AIStateMapper::validatePatch` instead and expected to come back
`TimelineNotAllowed`.

Each fixture pins its expected valid/invalid outcome plus a message — or, for the patch-smuggle
fixture, a `PatchValidationError` name — that the actual result must contain, and the harness prints
a per-fixture expected-versus-actual table and a summary match rate. It is gated behind
`-DENABLE_AI_HARNESS=ON` like its siblings, though, having no live model in the loop, it needs none
to build or run. `Tests/Timeline/TimelineOpsFixtureTests.cpp` asserts the identical fixture files as
fast gtest cases, which is what CI gates on.
