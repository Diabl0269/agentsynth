# AI Engine

How a prompt becomes a change to the synthesizer graph: the two classes that do it, the order they
run in, and the undo contract every applied patch obeys.

The wire format those classes exchange is the [patch format](patch-format.md); the gate an
untrusted patch passes through is [patch safety](patch-safety.md); the card the user approves is
the [patch preview](patch-preview.md).

## The pieces

- **`AIProvider`** (`Source/AI/AIProvider.h`) — the interface every AI backend implements: send a
  prompt, send a capability request, list models, cancel a request, receive an auth token, a
  conversation id and a request timeout. The concrete providers are
  [OllamaProvider](ollama-provider.md) and [RemoteProvider](remote-provider.md); the registry that
  builds them is in [providers](providers.md).

- **`AIIntegrationService`** (`Source/AI/AIIntegrationService/`) — the orchestrator. It owns the
  conversation history, builds the outgoing request, hands it to the installed provider, parses
  what comes back, and drives the apply. It holds non-owning, nullable pointers to the collaborators
  its host installs: an `AIProvider` (`setProvider`), an `AppUndoManager` (`setUndoManager`), and
  the live timeline (`setTimelineContext`). Constructed without them it still works, which is what
  the standalone service tests rely on.

- **`AIStateMapper`** (`Source/AI/AIStateMapper/`) — translates between the JSON patch format and
  `juce::AudioProcessorGraph`: `graphToJSON` for context and snapshots, `applyJSONToGraph` for
  applying one, `validatePatch` for the untrusted gate.

  | Unit | Concern |
  |------|---------|
  | `AIStateMapper.h` | Class declaration, shared across every unit below |
  | `AIStateMapper.cpp` | Module factory access, graph to JSON mapping (`graphToJSON`/`applyJSONToGraph`), `createModule` |
  | `AIStateMapperValidation.cpp` | `validatePatch`/`validateNodeParams` — the untrusted-input security boundary |
  | `AIStateMapperSnapshots.cpp` | Undo/redo snapshot restore (`applySnapshotPreservingNodes`) |
  | `AIStateMapperSchema.cpp` | AI-facing schema generation (`getPatchSchema`, `getPatchSchemaWithTimelineOps`) |
  | `AIStateMapperModulations.cpp` | The apply side of a modulation's destination (`destPort` or `destParam`) and of an edit plan's `PatchIdScope` |
  | `AIStateMapperInternal.h` | Private helpers shared by two or more units above (the module factory map, `kNonAuthorableModuleTypes`, `mirrorUuidIntoProcessor`) — not part of the public API, never included outside this directory |

## Request flow

1. The user types a prompt in the [chat panel](chat-component.md) and sends it.
2. `AIIntegrationService` appends the turn to `chatHistory` and builds the outgoing content.
   `buildPatchAugmentedContent()` renders the current graph into the **last** message as
   `"Current patch state:\n\`\`\`json\n<JSON>\n\`\`\`\n\nUser request: <text>"` when the graph has
   nodes, and as `"Current patch is empty.\n\nUser request: <text>"` when it has none. The model
   always gets an explicit signal about whether a patch already exists.
   With a scope context installed each track's macro is sent as one line unless the request
   names it or the selection touches it ([request context](request-context.md)).
3. When a timeline is installed, the request also carries an `## Arrangement` section
   ([arrangement context](arrangement-context.md)) and an `## Automation targets` section
   ([timeline ops](timeline-ops.md#the-local-path)).
4. The installed provider performs the request and delivers an `AIResponse`.
5. The chat reads the JSON payload of the response as one [edit plan](timeline-ops.md#one-edit-plan)
   (a patch, a sibling `timelineOps` list, or both) and previews it with `previewProjectEdit`: each
   half still passes its own gate (`validatePatch`, `TimelineOps::validate`), and the answer gets
   ONE card with ONE Apply ([chat component](chat-component.md#one-answer-one-card)).
6. Applying notifies listeners, which rebuild the editor's module components.

One more way to ask, one intent over two transports: `sendProjectMessage` (hosted
`project.generate`, answered with an [edit plan](timeline-ops.md#one-edit-plan): a patch plus a
sibling `timelineOps` list). Its body (`buildProjectRequestBody`) is the structured fields
(`buildArrangeRequestBody`: prompt, arrangement, targets, tracks) plus `currentPatch`, the same stripped graph JSON the patch path sends, as an object and
omitted when the graph is empty, plus `songKey` when the project has a song key. On a local provider the same fields are composed into the message
in `project.generate`'s own section order (the patch or "Current patch is empty.", the arrangement,
the song key when set, the tracks, the targets, the prompt), with `getPatchSchemaWithTimelineOps()` as the response
contract. A plan is checked and applied through `previewProjectEdit` / `applyProjectEdit`; the chat
sends every edit request through `sendProjectMessage` once a timeline is wired in. With no host installed
(a plugin build or a test), `applyProjectEdit` still applies a plan that carries no timeline ops:
its patch goes through `applyPatch` in the mode the preview chose, one undo step on the service's
undo manager.

**Why the patch text is wrapped client-side even for the hosted provider.** The hosted
`patch.generate` capability performs the *exact same* wrapping server-side, from a separate
`currentPatch` + `userPrompt` pair, and only wraps when `currentPatch` is present. Sending the
client's already-wrapped text as `userPrompt` alone, with `currentPatch` omitted, produces
byte-identical model input to the structured split — without `RemoteProvider` ever parsing the
wrapper back apart. Do not turn this into a parser that splits `userPrompt` into `currentPatch` +
`userPrompt`: it would reimplement, and risk diverging from, wrapping the service already does.

## Undo and redo

`AIIntegrationService::applyPatch()` routes through `AppUndoManager::recordAIPatch()` whenever an
undo manager has been injected (`MainComponent::initialiseCommon()` injects one). Without one, the
service applies directly.

The recorded action is the snapshot-based `SnapshotAction`, not a fine-grained diff: `graphToJSON`
is captured before the patch and after it, undo restores the before-snapshot and redo re-applies
the after-snapshot. Merge mode needs no special handling, because the after-snapshot is the whole
merged graph. Transactions are named `"AI patch"` and `"AI merge"`.

Two invariants:

1. **Listener notifications fire on undo and redo, not just the initial apply.**
   `aiPatchAboutToApply` / `aiPatchApplied` are passed to the action as its `preRestore` /
   `postRestore` hooks. Undo and redo rebuild the graph exactly the way the original apply did, so
   skipping them leaves `GraphEditor` holding stale `ModuleComponent`s pointing at `VisualBuffer`s
   that `applyJSONToGraph` has already freed — a use-after-free, not just a stale render. Guarded by
   `AIUndoTest.ListenersFireOnUndo`.
   Going back or forward through an AI edit (`restorePlanSnapshot`) tells the editor less: `aiRestoreAboutToStart`, then
   `aiNodesAboutToGo` with the nodes it frees (only when there are any), then `aiPatchApplied`; `aiPatchAboutToApply`
   comes only before a fallback that replaces the whole graph. The apply and these steps run inside
   `AppUndoManager::runAsRestore`, so they [move like an undo](../layout/undo-glide.md#a-new-edit-that-moves-like-an-undo),
   and the hooks of `addUndoSettledHook` stay quiet for them: the chat is still moving its own cards.
2. **The restore hooks restore the model and nothing else.** The same pair runs on the apply, undo and
   redo, so `MainComponent::aiPatchApplied` must not rename the project, move the view or change the
   selection (it used to set the name to "AI Patch"). A whole-song build instead reports the plan's
   title through `AIChatComponent::onSongBuilt`, and `MainComponent::nameProjectIfUnnamed` applies it
   only while the project is still "Default"/"Untitled". Guarded by
   `MainComponentTest.AiApplyUndoRedoKeepTheProjectName` (kind: shared-hook-side-effect).
3. **A rejected patch pushes nothing.** `applyPatch()` runs `validatePatch()` before touching any
   listener or the undo stack, and `recordAIPatch()` returns without pushing if the mutation reports
   failure, so an invalid patch leaves no no-op entry for `Cmd+Z` to consume. Guarded by
   `AIUndoTest.FailedPatchPushesNothing`.

Because the notifications are dispatched from the undoable action, they are wrapped in a
`juce::WeakReference<AIIntegrationService>`, which keeps the ordering safe if the service is ever
destroyed before the undo manager.

When the host installs macro routing (`setMacroRouting`), the live untrusted apply runs through the macro
router and is recorded with `AppUndoManager::recordAIPatchWithMacros`: a cable the patch wires into or out
of a macro member enters by a minted port (preference "Auto-create macro ports" on), and undo/redo restore
graph and macros as one step. Scratch previews and trusted replays never route
([auto-ports](../macros/auto-ports.md#programmatic-connections)).

An applied `timelineOps` batch is one undo step of its own — see
[timeline ops](timeline-ops.md#trust-posture).

Tests: `Tests/AI/AIUndoTests.cpp`.
