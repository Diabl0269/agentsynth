# Snippets and the Clipboard

A snippet is a saved sub-graph; the clipboard is the same thing without a file. Both operate on
whatever [selection](selection.md) holds.

## What a snippet is

`Source/SnippetManager.{h,cpp}`. A snippet is the **same JSON dialect as a preset**
(`AIStateMapper::graphToJSON`) narrowed to a subset of nodes, stored one file per snippet as
`<userAppData>/<settingsFolder>/Snippets/<name>.agsnip`, mirroring
`ThemeManager::getUserThemesFolder()`.

Three rules define what it contains:

| Rule | Reason |
|---|---|
| Only connections with **both** endpoints selected | A snippet must mean the same thing in every patch it lands in; it cannot assume the destination has the node on the other end. Wires to Audio Output are dropped — re-patch the output after dropping. |
| **No Attenuverter nodes**; modulation is stored in the `modulations` array | The same representation the AI patch format uses. `applyJSONToGraph` rebuilds the attenuverter chain on insert. |
| Positions normalised so the selection's top-left is `(0,0)` | `prepareForInsert()` re-offsets by the drop point, so internal layout is preserved wherever it lands. |

Macros travel with a snippet only when they are **fully contained**: every module of the macro,
including those of macros nested inside it (`MacroSet::descendantMembers`), is in the selection.
A nested macro carries `"parent"`, the index of its parent's entry in the snippet's own `macros`
array, so copy/paste keeps the hierarchy; a child whose parent is only partly selected pastes
top-level. A parent with no direct members of its own (only children) is captured with an empty
`members` list. On insert every macro gets a fresh id, an unusable or cyclic `parent` link is dropped,
and a macro is kept when it has any direct member, or (a container) a surviving child — the same rule
`MacroSet::fromVar` applies, so a macro shrunk to one member still pastes.

A macro's **face** ([custom-module-design.md](../macros/custom-module-design.md)) travels in its
entry's `"face"` key, each control's `node` written as that member's snippet node id (the same
`idForUuid` map `members` and `ports` use), renumbered through the same `idMap` on insert, and
resolved to the copy's fresh uuid across every pasted macro (a parent's face may name a nested
child's module). A control whose node did not come through is dropped, as a port's is. Because a
snippet is a file, the face is then checked with `validateMacroFace` against the pasted modules
(known members, known parameters, bounded counts and text); a face that fails is dropped alone and
the modules and macro still paste. `Source/MacroFaceSnippet.cpp`.

Graph I/O nodes (Audio In/Out, MIDI In) are never captured — they are singletons that already exist
in the target patch.

Extraction **is built from `graphToJSON`'s own pieces** (`AIStateMapper::nodeToJSON`,
`connectionsToJSON`, `modulationsToJSON`) rather than re-deriving the per-node JSON shape, so the
params encoding, the MIDI port sentinel and the attenuverter-to-`modulations` folding keep exactly
one owner. Only the selected nodes, and the cables between them, are written: copying one track of a
large project costs the track, not the project.

## Custom modules, Export and Import

A snippet that holds exactly one top-level macro with a face and nothing else (every module is a member of that macro or
of one nested in it, `SnippetManager::isCustomModuleSnippet`) is a **custom module**
([custom-module-design.md](../macros/custom-module-design.md#library-saving-and-sharing)). The library marks its row with
a card glyph; dragging it shows one card-sized outline, and `GraphEditor::insertSnippetAt` lands the macro folded, its
card at the snapped drop point. The drop outline and the landed card read one size helper, so they cannot drift.

Every snippet row's right-click or menu-key menu has **Export...** (copies the file byte for byte to a chosen path, or writes one file with its
[recordings](#sounds-in-a-snippet)) and
the Snippets header has **Import...** (a button, its right-click menu, and the menu key on the focused header).
`SnippetManager::importSnippet` reads the file only if it is non-empty and at most `kMaxImportBytes` (2 MB; a file with
recordings has the limits [below](#sounds-in-a-snippet)), parses it,
and dry-runs `insertSnippet` (untrusted, no extra state) into a scratch graph; a refusal adds nothing. The stored file keeps
the sanitised name; an existing name is never overwritten (`uniqueName`: "Name 2"). The file pickers go through
`MainComponent::snippetShareSeams`, which tests and test mode (`snippetFilePick`) answer without a native dialog.

## Sounds in a snippet

A Sampler, a Drum Kit or a Wavetable keeps its audio as file paths, which mean nothing on another computer, and no
snippet file ever holds a path. Save as Snippet writes each such module's sounds as a `"sounds"` key on its node
(`SnippetSounds`, `Source/SnippetManager/SnippetSounds*.cpp`): the module's file state with every path replaced by a
reference. A module with no sound loaded gets no key, so a snippet without sounds is byte-identical to one saved
before the key existed, and older snippets load unchanged.

| Sound | Stored as | On the drop |
|---|---|---|
| A sample file inside a sound pack | pack id + path inside the pack | Found under whichever folder that pack is in now |
| A pack instrument | `"instrumentPack": "packId/instrumentId"` | Resolved by `SoundPackLibrary`; a pack installed later brings it back |
| The user's recording, included | file name + SHA-256; the copy sits in `Snippets/Audio/<sha256>/` | Loaded from that copy |
| The user's recording, left out | file name | Named on the card |

The Save window shows **Include recordings (3 files, 12 MB)**, a switch that starts on, only when the selection holds
recordings. Over 200 MB or 256 files it is disabled and says so. An SFZ outside the packs is stored as the recordings
it plays, with their key ranges. A drum pad that plays another module goes out as its built-in drum.

**A sound that did not come along** is remembered on the module (`CardViewState::savedWith`: names and pad numbers
only). While its place is still empty the card shows **Saved with loop.wav** and **Find in sound browser**, which opens
the Sounds view searching for that name; the status bar says the same on the drop, for a folded custom module. Putting
anything else in its place (a file, an instrument or kit, a built-in wavetable picked in Table) removes the notice;
while the notice shows, saving the module again keeps the name, and copy, paste and duplicate carry it.

**Recordings are copied by content and never removed with the snippet**: a project that dropped it plays from that
copy.

**Export and Import.** A snippet that refers to recordings is exported as a zip holding `snippet.json` and
`audio/<sha256>/<name>`; any other is copied byte for byte. Import checks everything before adding anything: the
`"sounds"` shape, that the entries are exactly the ones the snippet refers to (no other name, so none can climb out of
a folder), 2 MB for the description and 200 MB for the audio counted while unpacking, and that each recording matches
its hash. It unpacks into a staging folder that is removed whatever happens. A plain file that refers to recordings the
library does not have is refused.

A drop reads a `"sounds"` key only through `SnippetSounds::restore`, which builds every path itself from a pack's own
folder or the library's audio folder. The `"state"` key stays dropped, as [below](#non-parameter-state).

## Id renumbering is mandatory

`prepareForInsert()` renumbers snippet ids to a fresh range starting at `nextFreeIdBase(graph)`, the
maximum existing uid plus 1. This is not cosmetic: `applyJSONToGraph` in **merge mode** treats an
incoming node id that already exists as "update that node", so a colliding id would silently retune
an existing module of the same type instead of adding a copy.

## Validate strictly, apply faithfully

`insertSnippet()` deliberately splits the two:

```cpp
validatePatch(prepared, graph, /*clearExisting=*/false, /*trusted=*/false);   // strict — reject whole
applyJSONToGraph(prepared, graph, /*clearExisting=*/false, /*trusted=*/true,  // faithful — no rescale
                 /*autoConnectNewNodes=*/false);                              // exact — no extra wires
```

- **Strict validation** because a snippet is a file on disk and can be hand-edited, truncated, or
  copied in from elsewhere. A malformed snippet is rejected whole, never applied halfway. This
  *adds* a validation gate the trusted path would otherwise skip — it does not relax
  `validatePatch` (see the invariant in the root `CLAUDE.md`).
- **Trusted apply** because the untrusted apply path carries an AI-output heuristic: when a
  parameter's range extends beyond `[0,1]` but the incoming value sits inside it, the value is
  treated as normalised and rescaled. Snippet values come from `graphToJSON` already denormalised,
  so that heuristic would corrupt legitimate small values — an LFO `rateHz` of 0.5 Hz over a
  0.01-20 range would land at roughly 5 Hz. Guarded by
  `SnippetInsert.PreservesParameterValuesThatLookNormalised`.
- **`autoConnectNewNodes=false`**, and this one is easy to miss. Merge mode otherwise runs a
  convenience pass that wires every newly created audio node with no outgoing wire straight to Audio
  Output, and every new MIDI-accepting node to an existing MIDI source. That is right for an AI
  merge patch — a model that adds an Oscillator means it to be audible — and **wrong** for a
  snippet, where the absent wires are as deliberate as the present ones. Without the opt-out,
  dropping a snippet into the patch it came from splices the copy's leaf modules into the live
  output. Guarded by `SnippetInsert.DoesNotSpliceTheInsertedGroupIntoTheSurroundingPatch` and
  `...DoesNotAttachInsertedModulesToAnExistingMidiSource`; the AI-side behaviour it preserves is
  locked by `AIStateMapperTest.MergeAutoConnectsNewAudioNodesToOutputByDefault`.

A snippet is therefore **exactly** its internal wiring: what was selected, nothing the surrounding
patch happened to be connected to, and nothing added for convenience on the way back in.

## Wiring

`GraphEditor` owns no file dialogs and `ModuleLibraryComponent` owns no filesystem access;
`MainComponent` brokers between them via `GraphEditor::onSaveSnippetRequested` /
`GraphEditor::snippetProvider` and `ModuleLibraryComponent::onSnippetDeleteRequested`.

Snippet drags reuse the **existing** DragAndDrop channel between sidebar and canvas. The payload is
prefixed (`snippet:<name>`, `SnippetManager::kPayloadPrefix`) so `itemDropped` can tell a group drop
from a plain module drop. `itemDragEnter` sizes the landing ghost from the snippet's own bounding
box rather than the single-module estimate table.

Insert is one undoable change (`recordStructuralChange`), and the newly landed group is left
selected — it is what the user will want to move next.

## Copy, paste and duplicate

`Source/UI/Graph/ModuleClipboard.h`. Cmd+C / Cmd+V / Cmd+D, plus the same three actions on the
module and canvas context menus.

**They are snippets that never reach disk.** `copySelection()` calls the same
`SnippetManager::extractSnippet` the Save-as-Snippet path calls and parks the result in a
`ModuleClipboard`; paste and duplicate hand it to the same `insertSnippet`. Nothing about the wiring
rules is re-derived, which is the point — the three snippet rules give a paste its behaviour for
free:

| Snippet rule | What it means for a paste |
|---|---|
| Only connections with **both** endpoints selected | The copies wire to **each other**, never back to the originals. A wire that ran into the group from outside is dropped rather than duplicated onto the copy. |
| Modulation stored as intent | An LFO-to-Filter routing between two copied modules comes back as a rebuilt attenuverter chain, not as a second wire onto the original attenuverter. |
| Origin-relative positions plus a fresh id range | The group keeps its internal layout, and merge mode cannot mistake a copy's id for an existing node and silently retune it. |

`autoConnectNewNodes=false` carries over too, so a pasted module never wires itself to Audio Output.
Guarded by `ClipboardPaste.RewiresInternalConnectionsBetweenTheCopiesNotBackToTheOriginals`,
`...DropsConnectionsThatLeftTheCopiedSelection`,
`...DoesNotSpliceTheCopiesIntoTheSurroundingPatch` and
`...RebuildsModulationChainsBetweenTheCopies`.

**`insertSnippet`'s optional `outCopies`** maps each snippet node id (the source node's own uid, what `extractSnippet`
wrote) to the `NodeID` of its copy. Duplicate Track uses it to re-create the cables that left the copied set and to
re-point timeline lanes at the copies ([add-track](../timeline/add-track.md#duplicate-a-track)).

## Non-parameter state

`extractSnippet` / `prepareForInsert` / `insertSnippet` take an `includeExtraState` flag, **off by
default**. A `.agsnip` is a hand-editable file that inserts on the *trusted* apply path, and
`applyExtraStateToProcessor` reads `state` as a filename for `SamplerModule` — so a snippet file
must not be able to carry one (audio travels as [references](#sounds-in-a-snippet) instead). The clipboard has no such exposure: its payload comes straight from
the live graph and never leaves the process, so it opts in and a duplicated Sampler keeps its
sample.

With the flag off a file still keeps the `state` of the types whose state can name no resource: Filter and LFO
(drawn shapes), Macros (knob curves and names), Macro In and Macro Out (the jack's shape and voices), Sequencer and
Poly Sequencer (the step grid). The list is in `SnippetFileState.cpp`; each of those setters clamps what it reads.
A new module type joins it only if nothing in its state can be a path or load a plugin
(`SnippetDrawnState.*`). (`SnippetExtraState.*`,
`ClipboardCopy.CarriesNonParameterModuleStateSoADuplicatedSamplerKeepsItsSample`.)

**A track preset is the second `includeExtraState=true` caller, and the one that DOES leave the
process.** `TrackPresetManager::extractTrackPreset` forces it on — a track preset must carry the
Channel Strip's shape, gain and pan, or a Mono strip would silently reload as the Stereo default —
even though, unlike the clipboard, the resulting file is written to disk and can be handed to
`insertTrackPreset` on a different project or a different day. This is safe for the same reason a
`.agsnip` file being untrusted is safe: `insertTrackPreset` is `SnippetManager::insertSnippet` with
`trustedPayload=false`, so `validatePatch` still gates the load. The one piece of Channel Strip
state that would be actively dangerous on import — `"solo"`, which would silence the whole mix
render-wide if it came back `true` — is scrubbed from the captured state at save time, in
`TrackPresetManager.cpp`, instead of relying on the untrusted load path to catch it. The root
`CLAUDE.md` carries this as a tripwire.

## Placement

`SnippetManager::selectionOrigin()` returns the top-left corner extraction normalises against — the
clipboard's anchor. Both paste and duplicate offset from it by `ModuleClipboard::kOffsetStep`
(40 px, 5 grid units, so an offset copy stays on-grid):

- **Cmd+V** cascades: each successive paste steps one more offset down-right, so repeated pastes fan
  out instead of stacking on one pixel and looking like nothing happened.
- **"Paste Here"** (canvas right-click) drops at the click point and re-anchors the cascade there.
- **Cmd+D** offsets one step from the *current* selection and leaves the clipboard untouched —
  Cmd+D must not cost the user what they had copied. Since a duplicate leaves the copies selected,
  repeating it walks a chain across the canvas rather than piling up on one spot.

Neither runs the group through `findFreeSlot`: a fixed offset is predictable (the
Figma/Illustrator convention), the copy is visibly its own card, and it arrives selected and ready
to drag. Both are one undoable change for the whole group, on the same `recordStructuralChange` path
as a snippet drop.

**The clipboard is in-app and in-memory only.** It is deliberately not the system clipboard: Cmd+C
on the canvas must not silently destroy whatever text the user had copied, and text fields keep
their own copy and paste because JUCE's `TextEditor` consumes Cmd+C and Cmd+V before the key reaches
`MainComponent::keyPressed`.
