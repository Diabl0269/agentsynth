#pragma once

#include <algorithm>
#include <functional>
#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace synth {

struct MacroFace;

/** A macro's optional face as a deep-copying value; include MacroFace.h to read or build one. */
class MacroFaceRef {
public:
    MacroFaceRef();
    MacroFaceRef(std::nullopt_t);
    MacroFaceRef(const MacroFace& face);
    MacroFaceRef(const MacroFaceRef& other);
    MacroFaceRef(MacroFaceRef&& other) noexcept;
    MacroFaceRef& operator=(const MacroFaceRef& other);
    MacroFaceRef& operator=(MacroFaceRef&& other) noexcept;
    ~MacroFaceRef();

    bool has_value() const noexcept { return face_ != nullptr; }
    explicit operator bool() const noexcept { return has_value(); }
    const MacroFace& operator*() const { return *face_; }
    MacroFace& operator*() { return *face_; }
    const MacroFace* operator->() const { return face_.get(); }
    MacroFace* operator->() { return face_.get(); }
    void reset() noexcept;

    bool operator==(const MacroFaceRef& other) const;
    bool operator==(std::nullopt_t) const noexcept { return !has_value(); }

private:
    std::unique_ptr<MacroFace> face_;
};

/** Whether a MacroPort carries an audio/CV signal (a channel shape — Mono/Stereo/Poly-N, see
 *  MacroInletModule) or MIDI (no shape at all, just note/CC events — see MacroMidiInletModule).
 *  Determines which pair of node types (MacroInlet/MacroOutlet vs MacroMidiInlet/MacroMidiOutlet)
 *  the port-creation flow constructs for this port; kept on the port itself too so a macro's card
 *  can be drawn from its port list alone, with no per-port graph lookup needed to tell audio/CV
 *  and MIDI jacks apart. */
enum class MacroPortKind { AudioCV, Midi };

/** One inlet or outlet jack on a Macro's boundary (Macro I/O; docs/macros/ports.md). The node
 *  named by `nodeUuid` (a MacroInlet/MacroOutlet or MacroMidiInlet/MacroMidiOutlet — always also
 *  a member of the same Macro, exactly like any other node) is the ground truth for what actually
 *  carries signal; this struct is the macro-level PRESENTATION layered over it — name and draw
 *  order — the same relationship a Macro's own name/colour/bounds have to its members. */
struct MacroPort {
    juce::String nodeUuid; // the MacroInlet/MacroOutlet (or MIDI variant) node this port fronts
    bool isInput = false;  // true: signal flows INTO the macro (an inlet); false: an outlet
    juce::String name;     // user-visible port name ("Pitch In", "Wet Out")
    int order = 0;         // draw order on the card, user-reorderable
    MacroPortKind kind = MacroPortKind::AudioCV;

    // Per-port user colour, set from the Configure I/O
    // modal's row swatch. nullopt (the default, and what every older saved patch parses as) means
    // "unset" — every reader falls back to the existing kind tint (accent for AudioCV, audioWire for
    // Midi, the same colours PortRowComponent/MacroCardComponent already paint jacks with) rather
    // than a hard-coded colour, so an un-coloured port looks exactly as it always has.
    std::optional<juce::Colour> colour;

    juce::var toVar() const;

    /** All-or-nothing, mirroring Macro/MacroSet's own fromVar: a malformed entry (not an object,
     *  an empty nodeUuid, an unrecognised "kind") leaves `out` untouched and returns false, so a
     *  caller parsing a whole macro's port list can reject it as one unit rather than accept a
     *  partially-parsed port. The optional "colour" key is the one exception to that strictness:
     *  it is decorative only (never load-bearing like nodeUuid/kind), so an absent key parses as
     *  unset (back-compat with older saves) and a present-but-malformed value is likewise
     *  just ignored rather than rejecting the whole port over a cosmetic field. */
    static bool fromVar(const juce::var& v, MacroPort& out);
};

/** A named, coloured, collapsible grouping of graph nodes on the canvas — presentation over a
 *  flat graph (docs/layout/macro-cards.md), now gaining optional named ports
 *  (Macro I/O, docs/macros/ports.md). A Macro still adds no graph edges and no processing of
 *  its own: `ports` is a description of which of its OWN inlet/outlet member nodes are exposed as
 *  named jacks, not a mechanism the macro itself implements — the boundary stays a rendering
 *  concept (docs/macros/ports.md#cable-rendering-across-the-boundary).
 *
 *  Membership is by node UUID (the same persistent "uuid" ModuleBase::setNodeUuid mirrors into
 *  the processor), never by juce::AudioProcessorGraph::NodeID — a NodeID is only valid for the
 *  lifetime of one loaded graph and is meaningless once serialised (Source/CLAUDE.md's
 *  uuid-mirroring invariant).
 *
 *  Nesting is modelled by `parentId` (empty = top level); GraphEditor::groupSelectionIntoMacro
 *  nests when the selection's units share one container (docs/macros/menu-and-membership.md). `members`
 *  stays the DIRECT members only: a uuid appears in exactly one macro's `members` (its innermost
 *  owner), and a child macro's members belong to its ancestors only transitively — see
 *  MacroSet::descendantMembers. A macro is valid if it has direct members OR children. */
struct Macro {
    juce::String id; // opaque, unique within a MacroSet — never mirrored into a processor
    juce::String name;
    juce::Colour colour{0xff5a7dff};
    bool collapsed = false;

    // The id of the macro that directly contains this one; empty = top level (also what every
    // older save parses as). At most one parent; MacroSet::setParent/fromVar reject cycles and
    // unknown parents.
    juce::String parentId;

    // The collapsed card's own canvas rectangle. Authoritative ONLY while collapsed: a card is
    // deliberately small and independent of however far-flung its (hidden) members are, and
    // moving the card drags every member along by the same delta (GraphEditor's macro drag
    // reuses beginSelectionDrag/dragSelectionBy/finalizeSelectionDrag for that). Meaningless
    // while expanded — nothing reads it then.
    juce::Rectangle<int> bounds;

    std::vector<juce::String> members; // node uuids

    /** One neighbour pushed clear when this macro grew (docs/layout/layout.md#making-room-when-something-grows).
     *  `unitKey` is the layout unit ("n:<nodeUid>" / "m:<macroId>"), `delta` how far it was pushed and `landedAt` its
     *  top-left afterwards, so collapsing (or deleting a port) can tell whether the user has moved it since. */
    struct DisplacedNeighbour {
        juce::String unitKey;
        juce::Point<int> delta;
        juce::Point<int> landedAt;
    };
    /** Transient, in push order: NEVER written to or read from a project file, and lost across an undo/redo snapshot
     *  restore (snapshots go through toVar/fromVar). Cleared once the neighbours have been offered their way back. */
    std::vector<DisplacedNeighbour> displaced;

    /** Transient like `displaced`: what expanding did to the card, so collapsing can put it back exactly. `expandNudge`
     *  is the translation that pulled the hull into the canvas (zero if none), `preExpandCardOrigin` the card's
     *  top-left before the expand. Only meaningful while `hasExpandRecord`. */
    bool hasExpandRecord = false;
    juce::Point<int> expandNudge;
    juce::Point<int> preExpandCardOrigin;

    // Named jacks on this macro's boundary. Every port's nodeUuid MUST also appear in
    // `members` — an inlet/outlet is a member like any other node (docs/macros/ports.md#node-types) — and
    // MacroSet::fromVar rejects a saved macro where that does not hold. Order in this vector is
    // NOT the draw order; each port's own `order` decides (docs/macros/configure-io.md#renaming-and-reordering-ports).
    std::vector<MacroPort> ports;

    /** The designed face shown while folded; nullopt = the plain folded card. */
    MacroFaceRef face;

    /** Never serialised: the suggestion shown while the layout editor is open and nothing is written yet. */
    MacroFaceRef previewFace;

    const MacroFace* shownFace() const { return face ? &*face : previewFace ? &*previewFace : nullptr; }

    /** The uuid of the hidden node that holds this macro's snapshots (MacroSnapshotNodes.h), which is not one of
     *  `members`: it is no module the user put here. Empty without snapshots. */
    juce::String snapshotNode;

    bool hasMember(const juce::String& memberUuid) const {
        return std::find(members.begin(), members.end(), memberUuid) != members.end();
    }

    /** True if `memberUuid` fronts one of this macro's ports (a MacroInlet/MacroOutlet or MIDI
     *  variant node) rather than being an ordinary module the user grouped. Presentation-only —
     *  it answers "is this member a boundary jack", nothing more; `members` itself, and every
     *  consumer that reads it for bounds/group-drag/bypass-mute/undo/serialization, is completely
     *  untouched by this (docs/macros/ports.md#member-counts-report-modules-not-ports). */
    bool memberIsPort(const juce::String& memberUuid) const {
        return std::any_of(ports.begin(), ports.end(), [&](const MacroPort& p) { return p.nodeUuid == memberUuid; });
    }

    /** The user-facing MODULE count: `members.size()` minus the members that are actually port
     *  nodes. Grouping N modules with a crossing cable can splice in
     *  inlet/outlet nodes that are genuine members (they must be, for bounds/drag/undo to work —
     *  see the class comment above and docs/macros/ports.md#node-types), but a port is a boundary jack the
     *  macro exposes, not a module the user put in the box — those are different quantities, and
     *  every user-facing count/list must report the first one, not `members.size()`. This is the
     *  ONE place that filter lives; route every presentation call site through it (or through
     *  memberIsPort() for a list) rather than re-deriving the same exclusion. */
    int moduleMemberCount() const {
        return (int)std::count_if(members.begin(), members.end(),
                                  [&](const juce::String& uuid) { return !memberIsPort(uuid); });
    }
};

/** GraphEditor's live set of macros for the current patch — owned and serialised exactly like
 *  synth::PatchDocument and Timeline/TimelineDoc: pure in-memory state. toVar()/fromVar() are
 *  driven by whoever owns the project.json round trip (ProjectBundle); this class never
 *  interprets the data itself, and never touches the graph. */
class MacroSet {
public:
    void clear() { macros_.clear(); }
    bool empty() const { return macros_.empty(); }
    int size() const { return (int)macros_.size(); }

    const std::vector<Macro>& getAll() const { return macros_; }

    Macro* find(const juce::String& macroId);
    const Macro* find(const juce::String& macroId) const;

    /** The macro that lists `memberUuid` as a DIRECT member (its innermost owner), or nullptr if
     *  it is in none — at most one macro can ever claim a given member. Use outermostOf() for the
     *  top of its ancestor chain. */
    Macro* findByMember(const juce::String& memberUuid);
    const Macro* findByMember(const juce::String& memberUuid) const;

    /** Adds a new macro (an empty `id` is assigned a fresh one) and returns its id.
     *
     *  Deliberately returns the id BY VALUE, not a reference to the stored copy: this used to
     *  return `Macro&`, and every real caller only ever wanted the id off it anyway
     *  (`macros.add(macro).id`) — but a `Macro&` held across a *second* `add()` dangles the
     *  moment that call reallocates `macros_`, which is exactly the ASAN heap-use-after-free
     *  a test caught (SnippetManagerMacroTests.cpp held a reference from the first of two `add()`
     *  calls and read it after the second). Look the macro back up via `find(id)` any time after
     *  a further mutating call — never hold a `Macro&`/`Macro*` obtained from `add()` across
     *  another mutator. */
    juce::String add(Macro macro);

    // Hierarchy queries (nesting via Macro::parentId); semantics documented in MacroSet.cpp.
    juce::String parentOf(const juce::String& macroId) const;
    std::vector<juce::String> childrenOf(const juce::String& macroId) const;
    int depth(const juce::String& macroId) const;
    std::vector<juce::String> ancestorChain(const juce::String& macroId) const; // inner -> outer
    std::set<juce::String> descendantMembers(const juce::String& macroId) const;
    juce::String outermostOf(const juce::String& uuid) const;
    juce::String outermostCollapsedAncestorOf(const juce::String& uuid) const;
    bool isEffectivelyCollapsed(const juce::String& macroId) const;
    bool isVisible(const juce::String& macroId) const;
    bool setParent(const juce::String& macroId, const juce::String& parentId);

    /** Removes the macro; its children are re-parented to its own parent (or top level). Does NOT touch its former
     * members' graph nodes itself — this call is purely a metadata change, same as every other MacroSet mutator.
     * GraphEditor:: ungroupSelection() (docs/macros/auto-ports.md#ungroup-and-direct-deletion-of-a-port) is the caller
     * that gives "ungroup" its full user-facing meaning: it splices every one of the macro's PORT nodes back out
     * (GraphEditor::spliceOutMacroPort) — removing them and reconnecting the cable each proxied — before ever calling
     * this, so by the time `remove()` runs, only ordinary member nodes (untouched, exactly as this method's own
     * contract says) are left. */
    bool remove(const juce::String& macroId);

    /** Adds `memberUuid` to `macroId`'s membership. No-op (returns false) if the macro doesn't
     *  exist or the uuid is already one of its members. Deliberately does NOT check whether the
     *  uuid belongs to a DIFFERENT macro — the flat model's "already in a macro" refusal is the
     *  caller's job (GraphEditor::addSelectionToMacro), mirroring how groupSelectionIntoMacro does
     *  its own findByMember() check before ever touching MacroSet. */
    bool addMember(const juce::String& macroId, const juce::String& memberUuid);

    /** False (no-op) if `oldUuid` is in no macro or `newUuid` is empty. */
    bool replaceMember(const juce::String& oldUuid, const juce::String& newUuid);

    /** Removes `memberUuid` from whichever macro contains it (no-op if it is in none), also
     *  dropping any port that fronted it — a port's nodeUuid is always a member, so this
     *  keeps that invariant true after a single-member removal too, not only after retainOnly().
     *  A macro left with no direct members AND no children is dissolved outright, and so on up the
     *  parent chain (a parent emptied by losing its last child dissolves too).
     *  @return the id of the macro that was touched (dissolved or just shrunk), or an empty
     *          string if `memberUuid` was in no macro. */
    juce::String removeMemberEverywhere(const juce::String& memberUuid);

    /** Drops every member uuid that isn't in `aliveMemberUuids`, and with it any port
     *  whose node died — a port whose node is gone is not a representable state, the same way a
     *  macro with zero members isn't. Dissolves any macro left with no members and no children (bottom-up,
     *  until nothing changes; each dissolve re-parents per remove()). Call after any
     *  graph mutation that can remove nodes — the MacroSet analogue of SelectionModel::retainOnly
     *  / TimelineReconciler::reconcile.
     *  @return true if anything was dropped or dissolved. */
    bool retainOnly(const std::vector<juce::String>& aliveMemberUuids);

    /** Sets or clears `macroId`'s face; false if the macro is unknown or the face is unchanged. */
    bool setFace(const juce::String& macroId, MacroFaceRef face);

    /** Drops face items whose node is not a non-port descendant member; true if any was dropped. */
    bool pruneFaces();

    /** Forgets every snapshotNode that `keep` refuses or an earlier macro has; true if any was. */
    bool retainSnapshotNodes(const std::function<bool(const juce::String&)>& keep);

    juce::var toVar() const;

    /** All-or-nothing, mirroring TimelineDoc::fromVar: a malformed `state` (wrong types, a
     *  macro with zero members, a duplicate id, a member uuid claimed by more than one macro, a
     *  malformed port, or a port whose nodeUuid is not one of the macro's own members) rejects
     *  the WHOLE load and leaves `this` completely untouched. An absent "ports" key on a macro
     *  parses as no ports — older project.json files predate the key. Does not check members (or
     *  ports) against a live graph — call retainOnly() with the graph's current node uuids
     *  afterwards, the same two-step TimelineReconciler::reconcile follows for TimelineDoc. */
    bool fromVar(const juce::var& state);

private:
    /** Dissolves every macro with no direct members and no children, repeating until stable. */
    bool dissolveEmpty();

    std::vector<Macro> macros_;
};

} // namespace synth
