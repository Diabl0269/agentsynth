#pragma once

#include "MacroSet.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <map>
#include <vector>

namespace synth {

/** One snippet as surfaced in the library sidebar. */
struct SnippetInfo {
    juce::String name;
    juce::File file;
    int moduleCount = 0;
    bool customModule = false;     ///< SnippetManager::isCustomModuleSnippet: shown with the card glyph
    juce::StringArray memberTypes; ///< a custom module's module types, for the row tooltip
};

/** What Export or Import did, in words the status bar can show as is. */
struct SnippetShareResult {
    bool ok = false;
    juce::String name;    ///< the snippet's name as it now sits in the library (Import), or the exported name
    juce::String message; ///< plain words; for a refused file, why and that nothing was added
    bool faceDropped = false;
};

/**
 * @class SnippetManager
 * @brief Save a selection of modules as a reusable named group ("Snippet") and drop it back
 *        into any patch.
 *
 * A snippet is the same JSON dialect as a preset (see AIStateMapper::graphToJSON) narrowed to a
 * subset of nodes, with three deliberate rules:
 *
 *  - **Self-contained.** Only connections whose *both* endpoints are inside the selection are
 *    kept. A wire running to Audio Output, or to a module the user did not select, is dropped —
 *    a snippet must mean the same thing in every patch it lands in, and it cannot assume the
 *    destination patch has the node on the other end.
 *  - **Modulation survives as intent, not as wiring.** Attenuverter nodes are never stored.
 *    A modulation routing whose source and destination are both selected is emitted in the
 *    `modulations` array instead, and applyJSONToGraph rebuilds the attenuverter chain on
 *    insert. This is the same representation the AI patch format uses.
 *  - **Origin-relative positions.** Node positions are normalised so the selection's top-left
 *    bounding corner is (0,0); prepareForInsert() then offsets by the drop point, so the group
 *    keeps its internal layout wherever it is dropped.
 *
 * Everything here is static and free of GUI dependencies so it is testable headlessly.
 */
class SnippetManager {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    /** On-disk extension for a saved snippet. */
    static constexpr const char* kFileExtension = ".agsnip";

    /** Prefix distinguishing a snippet drag payload from a plain module-name payload on the
     *  shared DragAndDrop channel between the library sidebar and the canvas. */
    static constexpr const char* kPayloadPrefix = "snippet:";

    /** Upper bound on a snippet name, applied before it becomes a filename. */
    static constexpr int kMaxNameLength = 64;

    // ---- Storage location -------------------------------------------------------------

    /** `<userAppData>/<settingsFolder>/Snippets`, created on demand. Mirrors
     *  ThemeManager::getUserThemesFolder() so all user-authored content sits side by side. */
    static juce::File getDefaultSnippetsDirectory();

    // ---- Pure JSON transforms (no filesystem, no graph mutation) ----------------------

    /** Builds snippet JSON for `selection` against `graph`.
     *
     *  Ids that are absent from the graph, are graph I/O nodes (Audio In/Out, MIDI In), or are
     *  Attenuverters are skipped — see the class comment. Returns a snippet with an empty
     *  `nodes` array when nothing eligible was selected.
     *
     *  @param includeExtraState  Carry each module's non-parameter `state` (the Sampler's loaded
     *         file, a Wavetable's custom table). **Off for anything that will be written to disk.**
     *         A `.agsnip` is a hand-editable file and `applyJSONToGraph` consumes `state` on the
     *         trusted path, so a snippet file carrying one could name an arbitrary file for the app
     *         to open. The in-memory clipboard has no such exposure — its payload comes straight
     *         from the live graph and never leaves the process — so copy/paste turns it on and a
     *         duplicated Sampler keeps its sample.
     *  @param macros  Optional. A macro is captured into the snippet's own "macros" array
     *         — using the same node ids as `nodes` below, NOT uuids, since a snippet renumbers
     *         ids on insert — only when EVERY one of its members is inside `selection`; a macro
     *         straddling the selection boundary is dropped rather than partially captured, same
     *         "self-contained" rule connections/modulations already follow. A macro's configured
     *         boundary jacks (`Macro::ports`) travel with it, keyed by the same snippet node
     *         id as `members` — a channel shape set on a port's underlying MacroInlet/MacroOutlet
     *         node (Mono/Stereo/Poly) rides as that node's extra state, so it follows the same
     *         `includeExtraState` rule as a Sampler's loaded file and resets to Mono when read back
     *         from an on-disk `.agsnip` (untrusted), same as everything else `state` gates.
     */
    static juce::var extractSnippet(juce::AudioProcessorGraph& graph, const std::vector<NodeID>& selection,
                                    const juce::String& name, bool includeExtraState = false,
                                    const MacroSet& macros = {});

    /** Top-left canvas corner `extractSnippet` normalises `selection` against — the min (x, y) over
     *  every *eligible* selected node, or (0, 0) when the selection holds none.
     *
     *  Exposed because a caller that wants to place a copy relative to where it came from (paste,
     *  duplicate) has to know the corner the snippet's origin-relative positions were measured
     *  from. Deriving it independently would drift from the eligibility rule above the moment one
     *  of them changed, so both read this.
     */
    static juce::Point<int> selectionOrigin(juce::AudioProcessorGraph& graph, const std::vector<NodeID>& selection);

    /** Lowest node id that cannot collide with anything already in `graph` (max uid + 1, never
     *  below 1). Snippet ids MUST be renumbered above this before a merge-apply: applyJSONToGraph
     *  in merge mode treats a node id that already exists as "update that node", so a colliding
     *  id would silently retune an existing module instead of adding a copy. */
    static juce::uint32 nextFreeIdBase(const juce::AudioProcessorGraph& graph);

    /** Renumbers every id in `snippet` to a fresh range starting at `idBase` and offsets every
     *  node position by `dropPos`. Emits only the keys applyJSONToGraph consumes (nodes,
     *  connections, modulations) — snippet metadata is left behind. Does not mutate `snippet`,
     *  so one loaded snippet can be inserted repeatedly.
     *  @param includeExtraState  see extractSnippet; a `state` key is dropped unless asked for, so
     *         a hand-edited snippet file cannot smuggle one into the trusted apply. */
    static juce::var prepareForInsert(const juce::var& snippet, juce::Point<int> dropPos, juce::uint32 idBase,
                                      bool includeExtraState = false, std::map<int, int>* outIdMap = nullptr);

    // ---- Graph mutation --------------------------------------------------------------

    /** Inserts `snippet` into `graph` at `dropPos` without disturbing what is already there.
     *  @param includeExtraState  see extractSnippet.
     *  @param outMacros  Optional. When non-null, filled with a fresh synth::Macro per
     *         macro the snippet carried, membership already resolved to the newly created nodes'
     *         real (freshly assigned) uuids — ready to hand straight to MacroSet::add(). A macro
     *         id is regenerated (never reused across a copy), same as node ids are. Configured
     *         ports resolve the same way; a port whose member failed to resolve is dropped
     *         with it, so the returned macro can never violate MacroSet's "every port's nodeUuid is
     *         one of this macro's own members" invariant.
     *   @param trustedPayload  When true (a patch loaded from the user's own file system), the
     *  payload is validated and applied on the trusted path: untrusted-only refusals (a node
     * "state" blob, a top-level "macros"/"timeline" key) are permitted, so a Sampler's loaded
     *  file and the patch's own macro groups carry as on a full patch load.
     *  @return the node ids added (Attenuverters excluded), empty on rejection/failure. */
    static std::vector<NodeID> insertSnippet(const juce::var& snippet, juce::AudioProcessorGraph& graph,
                                             juce::Point<int> dropPos, bool includeExtraState = false,
                                             std::vector<Macro>* outMacros = nullptr, bool trustedPayload = false,
                                             std::map<int, NodeID>* outCopies = nullptr);

    // ---- Snippet metadata ------------------------------------------------------------

    static int getModuleCount(const juce::var& snippet);
    static juce::String getSnippetName(const juce::var& snippet);

    // ---- Persistence -----------------------------------------------------------------

    /** Trims, length-caps and strips filesystem-hostile characters from a user-typed name.
     *  Returns an empty string when nothing usable remains (callers must reject that). */
    static juce::String sanitiseName(const juce::String& raw);

    /** `dir/<sanitised name>.agsnip`. Empty file when the name sanitises to nothing. */
    static juce::File fileForName(const juce::File& dir, const juce::String& name);

    static bool saveSnippet(const juce::File& dir, const juce::String& name, const juce::var& snippet);

    /** Parsed snippet, or a void var when the file is missing or not valid JSON. */
    static juce::var loadSnippet(const juce::File& file);

    /** Every readable snippet in `dir`, sorted by name (case-insensitive). */
    static juce::Array<SnippetInfo> listSnippets(const juce::File& dir);

    /** The library's description of a snippet's JSON; `fallbackName` when it names itself nothing. No `file`. */
    static SnippetInfo describeSnippet(const juce::var& snippet, const juce::String& fallbackName);

    static bool deleteSnippet(const juce::File& dir, const juce::String& name);

    // ---- Custom modules ---------------------------------------------------------------

    /** True when the snippet holds exactly one top-level macro that carries a face and nothing else: every module
     *  belongs to that macro or to a macro nested in it. Such a snippet is a custom module in the library. */
    static bool isCustomModuleSnippet(const juce::var& snippet);

    /** The module types a custom module holds, in snippet order, with the macro's jack nodes left out. */
    static juce::StringArray customModuleMemberTypes(const juce::var& snippet);

    // ---- Sharing a snippet file ------------------------------------------------------

    /** Largest `.agsnip` Import reads, in bytes; a bigger file is refused before it is parsed. */
    static constexpr juce::int64 kMaxImportBytes = 2 * 1024 * 1024;

    /** `name` if no snippet in `dir` has it, else "name 2", "name 3" ... (cut so the result fits kMaxNameLength). */
    static juce::String uniqueName(const juce::File& dir, const juce::String& name);

    /** Copies the library's snippet `name` to `destination` (".agsnip" added when missing), byte for byte. */
    static SnippetShareResult exportSnippet(const juce::File& dir, const juce::String& name,
                                            const juce::File& destination);

    /** Adds the file at `source` to `dir`. It is parsed and run through the full untrusted insert path
     *  (`insertSnippet` into a scratch graph: `validatePatch` strict, then `validateMacroFace`) first, so a file that
     *  fails is refused whole and nothing is written. A bad face alone is cut from the stored copy and reported in
     *  `faceDropped`. An existing snippet is never overwritten: the new one takes `uniqueName`. */
    static SnippetShareResult importSnippet(const juce::File& source, const juce::File& dir);

    // ---- Drag payload encoding -------------------------------------------------------

    static juce::String payloadForName(const juce::String& name) { return juce::String(kPayloadPrefix) + name; }
    static bool isSnippetPayload(const juce::String& payload) { return payload.startsWith(kPayloadPrefix); }

    /** Snippet name carried by a drag payload, or an empty string when it isn't one. */
    static juce::String nameFromPayload(const juce::String& payload);
};

} // namespace synth
