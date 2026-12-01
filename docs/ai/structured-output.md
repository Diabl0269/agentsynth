# Structured Output

How the JSON schemas the client sends as a model's `format` are built, the shapes that are known to
break a grammar compiler, and the openness tradeoff that constrains them.

The schemas themselves are generated in `Source/AI/AIStateMapper/AIStateMapperSchema.cpp`:
`getPatchSchema()` and `getPatchSchemaWithTimelineOps()`. What
each one is used for is in [patch safety](patch-safety.md) and [timeline ops](timeline-ops.md).

## Envelope codegen

`getPatchSchema()` does not hand-build the schema field by field. It parses
`synth::generated::kPatchEnvelopeSchemaJson` (`Source/AI/generated/PatchEnvelopeSchema.g.h`), a
header **vendored from the private backend repo** and generated from that repo's patch schema
definition — the same source its own codegen uses for the client's typed C++ structs — then layers
on the two things that source cannot know: the `"type"` enum and the per-choice-parameter `enum`s
inside `params`, both read from *this build's* live module registry (`moduleFactory`, built by
instantiating every registered `AudioProcessor` and reading `AudioParameterChoice::choices`).

**Why the split.** The backend has no module registry to enumerate against, so node `type` stays a
plain string in its envelope and per-module constraints are layered on by the client. The backend's
own schema source carries a comment saying exactly that.

**Regenerating.** After editing the backend's patch schema source, run its envelope-schema codegen
in the private backend repo, copy the generated header into `Source/AI/generated/PatchEnvelopeSchema.g.h`
verbatim, and commit both. There is no CMake-to-codegen build dependency — this repo's cache and
build invariants rule that out — so this is a manual copy-and-commit step, the same discipline as
`Patch.g.h`'s cross-repo flow.

The generated schema is rendered **flat and inlined** (`$refStrategy: "none"`, no `$ref` or
`definitions`) rather than reusing the named-definitions rendering used for the hosted inference
path. `$ref` indirection is untested territory for llama.cpp's grammar compiler, and a flat shape is
all this schema has ever needed.

## Project prompt codegen

The local (Ollama) path no longer sends the production `project.generate` prompt (it has its own small one, see
[Ollama](ollama-provider.md#edit-plans-on-ollama)), but the header it came with is still vendored the same
way: `Source/AI/generated/ProjectGenerate.g.h` (prompt parts used only by the harness's `--local-prompt full`
reference, the product-name placeholder, the prompt version and the `"song"` layout schema `kSongPlanSchemaJson`). Regenerate it in the backend repo
(`codegen:project-prompt`), copy it here verbatim and commit; never hand-edit it. A `static_assert` in
`AIIntegrationServiceProjectEdit.cpp` ties its version to the pinned hosted `kProjectGeneratePromptVersion`, so
the two cannot drift. The local grammar for an edit plan is `AIStateMapper::getProjectEditSchema()`:
`getPatchSchemaWithTimelineOps()` plus the optional `song` object (never required, no empty subschema).

**The timeline ops are not vendored.** The server's timeline-ops grammar is authored and checked in
as a JSON schema, but it is not part of the envelope-schema codegen that produces
`PatchEnvelopeSchema.g.h`, and a vendored copy could not replace the client's version anyway: the
client's grammar is one flat, deliberately permissive op shape (a local grammar compiler handles
`anyOf` poorly, and it also carries client-only ops such as `makeSection`). So the two stay separate
and are pinned together by a test instead: `AIStateMapperTest.TimelineOpsGrammarMatchesTheHostedServersOpSet`
and `...NestedShapesMatchTheHostedServer` (`Tests/AI/AIStateMapper/AIStateMapperSchemaTests.cpp`) assert
the client schema against a vendored table of the server's op names and each shape's allowed and
required keys, with the client-only ops and keys listed beside it. A change on one side alone fails
the test; the comment above the table says how to refresh it.

`getPatchSchemaWithTimelineOps()` stays a client-side C++ extension on top of the generated
envelope. Beyond the optional `timelineOps` array it widens two things for [edit
plans](timeline-ops.md#one-edit-plan): the op item gains `nodeId` (integer), and the modulation item
gains `destParam` (string) with `destPort` dropped from `required`. Both are plain typed fields, never
`{}` or `anyOf`; `validatePatch` and the plan validator enforce the either-or rules the schema cannot
express. `getPatchSchema()` keeps its shape.

## Shapes a grammar compiler mishandles

**Never spell an "anything goes" subschema as `{}`.** Ollama's grammar compiler mangles the empty
*object* JSON Schema into a garbage wrapped object instead of passing the value through
unconstrained — confirmed on more than one local model. The boolean `true` is the safe spelling of
the same intent. `getPatchSchemaWithTimelineOps()`'s `"track"` field is `"type": "string"` for this
reason: narrowed, not `oneOf` or `anyOf`, because llama.cpp's grammar compiler handles `anyOf`
poorly as well. `getPatchSchema()`'s own `params` field was never affected — its
`additionalProperties: true` is already the JSON Schema boolean, not `{}`.

Pinned by `AIStateMapperTest.TimelineOpsTrackFieldIsNotOpenSchema`.

See also [the sampling options warning](ollama-provider.md#sampling-options): `think: false` is not
a fix for corrupted structured output and makes it worse on a reasoning model.

## The `params`-openness tradeoff

The patch schema's `params` values stay open: numeric values cannot be fully enumerated, and `true` (not `{}`)
already satisfies that safely. The **keys** are a different matter. With `additionalProperties: true` a key is
any string, and a string may hold escaped quotes, so a small local model wrote keys the grammar allowed and the
validator then refused (`"resonance\": 0.4"`, `scale_Choice`, `rate`).

The resolution is the per-provider variant: the hosted schema keeps `params` open, and `OllamaProvider` sends
`AIStateMapper::withClosedParamKeys(schema)`. In that copy `nodes[].items` is an `anyOf` with one branch per
authorable module: `type` is that module alone, and `params` lists only the parameters the model is shown for it
(`modelVisibleParam`; a choice keeps its own option list, any other id is `{"type": "number"}`) with
`additionalProperties: false`. Values stay open-ended numbers.

What was measured on the way (FRO200, [log](ollama-provider.md#corruption-investigation-log-structured-output-leak)):

- Closing `properties` binds on both Ollama runners (ggml and MLX); `propertyNames` with `enum` or `pattern` does not
  bind on ggml (`gpt-oss:20b` wrote keys with a hyphen and an escaped quote through a `pattern`), so it is not used.
- **One key set shared by every module does not work:** the 353 ids of all modules together fail to compile in the ggml
  runner (`HTTP 400 ... failed to parse grammar`; 200 ids compile), and on MLX it made a small model worse by letting it
  write another module's id. Per-module branches (40 branches, about 40 KB) compile and bind on both.
- `anyOf` is poorly handled by llama.cpp in general, so this one is a measured exception: the branches are
  structurally identical and discriminated by the `type` enum.

Only `nodes[].params` is closed. The `params` inside a timeline op (`inserts[]`, `instrumentParams`, `envelope`) stay
open, since they are keyed by a sibling `type` or `instrument` that would need the same per-module treatment.

Pinned by `AIStateMapperTest.LocalSchemaGivesEachModuleItsOwnClosedParamsBranch` (a branch per module whose keys equal
the catalog's ids, so the grammar never forbids a legal write) and `HostedSchemaKeepsParamsKeysOpen`.

## Measuring a schema change

`Tools/AIEvalHarness`'s `--mode timeline` replays a separate scenario set through
`getPatchSchemaWithTimelineOps()` instead of `getPatchSchema()` — the same request path, just the
extended schema — so a change here is verified against both local structured-output schemas the
client actually sends, not only the plain patch one. See its README, and
[measuring](patch-safety.md#measuring) for the rules on quoting a rate.

**Structured-output corruption.** A local model replaced a JSON key with garbage. The cause was the open `params` key
grammar above (any string is a legal key, escaped quotes included), not leaked reasoning text and not a grammar that
failed to bind. The per-module closed keys are the fix.
