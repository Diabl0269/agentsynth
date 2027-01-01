#include "SnippetManager.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/ConnectionIndex.h"
#include "MacroFace.h"
#include "MacroFaceSnippet.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/AudioInputModule.h"
#include "Modules/CardLayout.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Project/SafeFileWrite.h"
#include "SnippetManager/SnippetMacroSnapshots.h"
#include "SnippetManager/SnippetManagerInternal.h"
#include "UserSettings.h"
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace synth {

namespace {

using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;

/** Nodes that must never be captured into a snippet:
 *   - graph I/O (Audio In/Out, MIDI In) — singletons that already exist in the target patch,
 *     so copying them in would duplicate the output bus;
 *   - Attenuverters — stored as `modulations` entries instead (see SnippetManager docs).
 */
bool isSnippetEligible(juce::AudioProcessor* processor) {
    if (processor == nullptr)
        return false;
    if (dynamic_cast<IOProcessor*>(processor) != nullptr)
        return false;
    // Audio Input is a ModuleBase now, so the IO-processor test above no longer catches it —
    // but it is still a singleton, and a snippet carrying one would insert a second Audio Input
    // node into any patch it lands in.
    if (dynamic_cast<AudioInputModule*>(processor) != nullptr)
        return false;
    if (dynamic_cast<AttenuverterModule*>(processor) != nullptr || isMacroSnapshotsNode(processor))
        return false;
    return true;
}

int intProperty(const juce::DynamicObject* obj, const char* key, int fallback = 0) {
    if (obj == nullptr || !obj->hasProperty(key))
        return fallback;
    auto value = obj->getProperty(key);
    if (value.isVoid())
        return fallback;
    return (int)value;
}

/** Reads a node entry's stored position. graphToJSON copies node->properties["x"/"y"] straight
 *  through, and those are void for a node that has never been placed — treat that as (0,0). */
juce::Point<int> readPosition(const juce::DynamicObject* nodeObj) {
    if (nodeObj == nullptr || !nodeObj->hasProperty("position"))
        return {};
    if (auto* posObj = nodeObj->getProperty("position").getDynamicObject())
        return {intProperty(posObj, "x"), intProperty(posObj, "y")};
    return {};
}

juce::var makePosition(juce::Point<int> p) {
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("x", p.x);
    obj->setProperty("y", p.y);
    return juce::var(obj.get());
}

const juce::Array<juce::var>* arrayProperty(const juce::DynamicObject* obj, const char* key) {
    if (obj == nullptr || !obj->hasProperty(key))
        return nullptr;
    return obj->getProperty(key).getArray();
}

// Which macros survive an insert, given each one's surviving direct-member count (-1 = unusable
// entry) and its sanitised parent link -- MacroSet::fromVar's rule: valid with any direct member,
// or, for a container with none, while a surviving child sits inside it.
std::vector<bool> macrosToKeep(const std::vector<int>& memberCounts, const std::vector<int>& parents) {
    const size_t n = memberCounts.size();
    std::vector<bool> keep(n, false);
    for (size_t i = 0; i < n; ++i)
        keep[i] = memberCounts[i] >= 1;
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < n; ++i)
            if (keep[i] && parents[i] >= 0 && !keep[(size_t)parents[i]] && memberCounts[(size_t)parents[i]] == 0) {
                keep[(size_t)parents[i]] = true;
                changed = true;
            }
    }
    return keep;
}

struct SnippetNameComparator {
    static int compareElements(const SnippetInfo& a, const SnippetInfo& b) { return a.name.compareIgnoreCase(b.name); }
};

// A node whose "state" is pure data (no file or resource name) and re-parsed with clamping on load, so a snippet file
// may carry it: the sequencers' pattern.
bool stateIsSafeInSnippetFile(const juce::var& type) {
    return type == juce::var("Sequencer") || type == juce::var("Poly Sequencer") || type == juce::var("Drum Sequencer");
}

// The node key that carries a module's still-missing sound names through the in-app clipboard.
constexpr const char* kSavedWithKey = "savedWith";

// Only the in-memory copy carries the key (prepareForInsert drops it from a file).
void restoreSavedWith(const juce::Array<juce::var>& preparedNodes,
                      const std::map<int, juce::AudioProcessorGraph::NodeID>& idMap, juce::AudioProcessorGraph& graph) {
    for (const auto& prepared : preparedNodes) {
        const auto it = idMap.find((int)prepared.getProperty("id", -1));
        auto* node = it != idMap.end() ? graph.getNodeForId(it->second) : nullptr;
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        const auto saved = savedSoundsFromVar(prepared.getProperty(kSavedWithKey, {}));
        if (module == nullptr || saved.empty())
            continue;
        auto view = module->getCardViewState();
        view.savedWith = saved;
        module->setCardViewState(view);
    }
}

} // namespace

namespace snippet_detail {

// A snippet macro's "parent" is the index of its parent's entry in the same "macros" array, or -1
// (absent) for a top-level macro. Clears an out-of-range, self-referencing or cyclic link (a
// hand-edited file could carry one, and a cycle would make the whole MacroSet unloadable later).
static void sanitiseMacroParents(std::vector<int>& parents) {
    const int n = (int)parents.size();
    for (int i = 0; i < n; ++i) {
        if (parents[(size_t)i] < 0 || parents[(size_t)i] >= n || parents[(size_t)i] == i) {
            parents[(size_t)i] = -1;
            continue;
        }
        int cur = parents[(size_t)i];
        for (int step = 0; cur >= 0 && cur != i && step <= n; ++step)
            cur = parents[(size_t)cur];
        if (cur >= 0)
            parents[(size_t)i] = -1;
    }
}

std::vector<int> readMacroParents(const juce::Array<juce::var>& macrosList) {
    std::vector<int> parents;
    for (const auto& macroVar : macrosList)
        parents.push_back(intProperty(macroVar.getDynamicObject(), "parent", -1));
    sanitiseMacroParents(parents);
    return parents;
}

} // namespace snippet_detail

// ---------------------------------------------------------------------------------------
// Storage location
// ---------------------------------------------------------------------------------------

juce::File SnippetManager::getDefaultSnippetsDirectory() {
    juce::File folder = synth::userSettingsRootDirectory().getChildFile("Snippets");

    if (!folder.exists())
        folder.createDirectory();

    return folder;
}

// ---------------------------------------------------------------------------------------
// Extraction
// ---------------------------------------------------------------------------------------

juce::Point<int> SnippetManager::selectionOrigin(juce::AudioProcessorGraph& graph,
                                                 const std::vector<NodeID>& selection) {
    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();

    for (auto id : selection) {
        auto* node = graph.getNodeForId(id);
        if (node == nullptr || !isSnippetEligible(node->getProcessor()))
            continue;

        // graphToJSON copies these straight through, and they are void for a node that has never
        // been placed — the same "treat that as 0" rule readPosition applies.
        const int x = node->properties["x"].isVoid() ? 0 : (int)node->properties["x"];
        const int y = node->properties["y"].isVoid() ? 0 : (int)node->properties["y"];
        minX = juce::jmin(minX, x);
        minY = juce::jmin(minY, y);
    }

    if (minX == std::numeric_limits<int>::max())
        return {};
    return {minX, minY};
}

// Macros: capture only a macro whose FULL membership (its own members plus every nested child
// macro's, MacroSet::descendantMembers) is inside `keep` -- the same self-contained rule
// connections/modulations already follow. Membership is emitted using this snippet's own node ids
// (matching "nodes"), not uuids: those ids get renumbered on insert, uuids don't exist yet for a
// macro captured into a still-unsaved snippet var. A nested macro carries "parent": the index of
// its parent's entry in the same "macros" array, only when that parent was captured too (a child
// whose parent is only partly selected arrives top-level). A parent with no direct members of its
// own (only children) is captured with an empty "members".
static void captureMacros(juce::DynamicObject& root, juce::AudioProcessorGraph& graph, const std::set<int>& keep,
                          const MacroSet& macros, juce::Point<int> origin) {
    if (macros.empty())
        return;

    // uuid -> original node id, so a macro's uuid-keyed membership can be tested against `keep`.
    auto idForUuid = snippet_detail::snippetIdsByUuid(graph, keep);

    std::vector<const Macro*> captured;
    std::map<juce::String, int> indexForMacroId;
    for (const auto& macro : macros.getAll()) {
        const auto everyone = macros.descendantMembers(macro.id);
        const bool fullyContained =
            !everyone.empty() &&
            std::all_of(everyone.begin(), everyone.end(), [&](const auto& u) { return idForUuid.count(u) > 0; });
        if (!fullyContained)
            continue;
        indexForMacroId[macro.id] = (int)captured.size();
        captured.push_back(&macro);
    }

    juce::Array<juce::var> macrosArr;
    for (const Macro* macroPtr : captured) {
        const Macro& macro = *macroPtr;
        juce::DynamicObject::Ptr m = new juce::DynamicObject();
        m->setProperty("name", macro.name);
        m->setProperty("colour", macro.colour.toString());
        m->setProperty("collapsed", macro.collapsed);
        if (auto it = indexForMacroId.find(macro.parentId); it != indexForMacroId.end())
            m->setProperty("parent", it->second);
        const auto relPos = macro.bounds.getPosition() - origin;
        juce::DynamicObject::Ptr boundsObj = new juce::DynamicObject();
        boundsObj->setProperty("x", relPos.x);
        boundsObj->setProperty("y", relPos.y);
        boundsObj->setProperty("w", macro.bounds.getWidth());
        boundsObj->setProperty("h", macro.bounds.getHeight());
        m->setProperty("bounds", juce::var(boundsObj.get()));
        juce::Array<juce::var> memberArr;
        for (const auto& uuid : macro.members)
            memberArr.add(idForUuid[uuid]);
        m->setProperty("members", memberArr);

        // Ports (Macro I/O): keyed by this snippet's own node id, same as members above
        // -- a port's nodeUuid is resolved through idForUuid, the same map membership just used,
        // so it can never name a node outside `keep` (Macro::ports' own invariant guarantees
        // every port's nodeUuid is already one of `macro.members`).
        juce::Array<juce::var> portArr;
        for (const auto& port : macro.ports) {
            auto it = idForUuid.find(port.nodeUuid);
            if (it == idForUuid.end())
                continue; // defensive only -- cannot happen for a fully-contained macro
            juce::DynamicObject::Ptr p = new juce::DynamicObject();
            p->setProperty("node", it->second);
            p->setProperty("isInput", port.isInput);
            p->setProperty("name", port.name);
            p->setProperty("order", port.order);
            p->setProperty("kind", port.kind == MacroPortKind::Midi ? "midi" : "audioCV");
            if (port.colour.has_value())
                p->setProperty("colour", port.colour->toString());
            portArr.add(juce::var(p.get()));
        }
        m->setProperty("ports", portArr);
        if (macro.face)
            m->setProperty("face", macroFaceToSnippet(*macro.face, idForUuid));
        if (const auto it = idForUuid.find(macro.snapshotNode); it != idForUuid.end())
            m->setProperty("snapshotNode", it->second);

        macrosArr.add(juce::var(m.get()));
    }
    if (!macrosArr.isEmpty())
        root.setProperty("macros", macrosArr);
}

// Macros: remap membership through the same idMap node ids were just renumbered through. A member
// id this snippet doesn't carry (shouldn't happen -- extractSnippet only ever captures a
// fully-contained macro -- but a hand-edited .agsnip could claim one) drops that member; a flat
// macro left with no members this way is dropped outright (macrosToKeep spells out the rule). "parent" is re-pointed at
// the parent's new position in the surviving array.
static void remapMacros(juce::DynamicObject& root, const juce::DynamicObject* src, const std::map<int, int>& idMap,
                        juce::Point<int> dropPos) {
    auto* macrosList = arrayProperty(src, "macros");
    if (macrosList == nullptr)
        return;

    const size_t n = (size_t)macrosList->size();
    const auto parents = snippet_detail::readMacroParents(*macrosList);
    std::vector<juce::Array<juce::var>> newMembers(n);
    std::vector<int> counts(n, -1);
    for (size_t i = 0; i < n; ++i) {
        auto* macroObj = (*macrosList)[(int)i].getDynamicObject();
        auto* memberList = arrayProperty(macroObj, "members");
        if (memberList == nullptr)
            continue;
        for (const auto& memberVar : *memberList) {
            auto it = idMap.find((int)memberVar);
            if (it != idMap.end())
                newMembers[i].add(it->second);
        }
        counts[i] = newMembers[i].size();
    }

    const auto keep = macrosToKeep(counts, parents);
    std::vector<int> newIndex(n, -1);
    int next = 0;
    for (size_t i = 0; i < n; ++i)
        if (keep[i])
            newIndex[i] = next++;

    juce::Array<juce::var> macrosArr;
    for (size_t i = 0; i < n; ++i) {
        if (!keep[i])
            continue;
        auto* macroObj = (*macrosList)[(int)i].getDynamicObject();

        juce::DynamicObject::Ptr m = new juce::DynamicObject();
        m->setProperty("name", macroObj->getProperty("name"));
        m->setProperty("colour", macroObj->getProperty("colour"));
        m->setProperty("collapsed", macroObj->getProperty("collapsed"));
        if (parents[i] >= 0 && newIndex[(size_t)parents[i]] >= 0)
            m->setProperty("parent", newIndex[(size_t)parents[i]]);
        if (auto* boundsObj = macroObj->getProperty("bounds").getDynamicObject()) {
            juce::DynamicObject::Ptr newBounds = new juce::DynamicObject();
            newBounds->setProperty("x", intProperty(boundsObj, "x") + dropPos.x);
            newBounds->setProperty("y", intProperty(boundsObj, "y") + dropPos.y);
            newBounds->setProperty("w", boundsObj->getProperty("w"));
            newBounds->setProperty("h", boundsObj->getProperty("h"));
            m->setProperty("bounds", juce::var(newBounds.get()));
        }
        m->setProperty("members", newMembers[i]);

        // Ports: remap each port's "node" through the same idMap membership was just renumbered
        // through, and drop a port whose node this snippet doesn't carry -- the same "member id
        // missing -> drop it" rule the members loop above already follows, since a port whose node
        // vanished is exactly as unrepresentable as a member that vanished.
        juce::Array<juce::var> newPorts;
        if (auto* portList = arrayProperty(macroObj, "ports")) {
            for (const auto& portVar : *portList) {
                auto* portObj = portVar.getDynamicObject();
                if (portObj == nullptr)
                    continue;
                auto it = idMap.find(intProperty(portObj, "node", -1));
                if (it == idMap.end())
                    continue;
                juce::DynamicObject::Ptr p = new juce::DynamicObject();
                p->setProperty("node", it->second);
                p->setProperty("isInput", portObj->getProperty("isInput"));
                p->setProperty("name", portObj->getProperty("name"));
                p->setProperty("order", portObj->getProperty("order"));
                p->setProperty("kind", portObj->getProperty("kind"));
                if (portObj->hasProperty("colour"))
                    p->setProperty("colour", portObj->getProperty("colour"));
                newPorts.add(juce::var(p.get()));
            }
        }
        m->setProperty("ports", newPorts);
        // Face: its nodes renumber through the same idMap as members and ports (rebuilt key by key, like them).
        if (macroObj->hasProperty("face"))
            if (auto face = remapSnippetMacroFace(macroObj->getProperty("face"), idMap); !face.isVoid())
                m->setProperty("face", face);
        if (const auto it = idMap.find(intProperty(macroObj, "snapshotNode", -1)); it != idMap.end())
            m->setProperty("snapshotNode", it->second);

        macrosArr.add(juce::var(m.get()));
    }
    if (!macrosArr.isEmpty())
        root.setProperty("macros", macrosArr);
}

juce::var SnippetManager::extractSnippet(juce::AudioProcessorGraph& graph, const std::vector<NodeID>& selection,
                                         const juce::String& name, bool includeExtraState, const MacroSet& macros) {
    // Resolve the selection to the uids actually eligible for capture.
    std::set<int> keep;
    for (auto id : selection) {
        auto* node = graph.getNodeForId(id);
        if (node == nullptr)
            continue;
        if (isSnippetEligible(node->getProcessor()))
            keep.insert((int)id.uid);
    }
    snippet_detail::keepMacroSnapshotNodes(graph, macros, keep);

    // graphToJSON's own pieces, filtered below, rather than re-deriving the per-node JSON shape here: it is the single
    // source of truth for that shape (params encoding, MIDI port sentinel, attenuverter -> modulations folding). Only
    // the kept nodes are written: serialising every node to copy one track made each paste and duplicate grow with
    // the project. Every node still gets its uuid, as the whole-graph write gave it.
    juce::Array<juce::var> keptNodes;
    for (auto* node : graph.getNodes()) {
        if (node->getProcessor() == nullptr)
            continue;
        AIStateMapper::ensureNodeUuid(node);
        if (keep.count((int)node->nodeID.uid) != 0)
            keptNodes.add(AIStateMapper::nodeToJSON(*node));
    }
    const ConnectionIndex cables(graph);
    juce::DynamicObject::Ptr full = new juce::DynamicObject();
    full->setProperty("nodes", keptNodes);
    full->setProperty("connections", AIStateMapper::connectionsToJSON(cables, [&keep](const auto& c) {
                          return keep.count((int)c.source.nodeID.uid) != 0 &&
                                 keep.count((int)c.destination.nodeID.uid) != 0;
                      }));
    full->setProperty("modulations", AIStateMapper::modulationsToJSON(graph, cables));
    auto* fullObj = full.get();

    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty("name", name);

    juce::Array<juce::var> nodes;
    const auto idForUuid = snippet_detail::snippetIdsByUuid(graph, keep);

    // The selection's top-left corner, so positions can be made origin-relative. Shared with the
    // clipboard, which needs the same corner to place a paste relative to its source.
    const auto origin = selectionOrigin(graph, selection);

    if (auto* nodeList = arrayProperty(fullObj, "nodes")) {
        for (const auto& nVar : *nodeList) {
            auto* nObj = nVar.getDynamicObject();
            if (nObj == nullptr || keep.count(intProperty(nObj, "id", -1)) == 0)
                continue;

            juce::DynamicObject::Ptr n = new juce::DynamicObject();
            n->setProperty("id", intProperty(nObj, "id"));
            n->setProperty("type", nObj->getProperty("type"));
            if (nObj->hasProperty("params"))
                n->setProperty("params", nObj->getProperty("params"));
            if ((includeExtraState || stateIsSafeInSnippetFile(nObj->getProperty("type"))) &&
                nObj->hasProperty("state"))
                n->setProperty("state", nObj->getProperty("state"));
            // The per-instance card layout rides the same rule as "state": kept by the in-app
            // clipboard and duplicate, dropped from a snippet file on disk.
            if (includeExtraState && nObj->getProperty(kCardLayoutNodeProperty).isObject())
                n->setProperty(kCardLayoutNodeProperty, nObj->getProperty(kCardLayoutNodeProperty));
            if (includeExtraState && nObj->getProperty(kControlStyleNodeProperty).isObject())
                n->setProperty(kControlStyleNodeProperty, nObj->getProperty(kControlStyleNodeProperty));
            // Stored settings are numbers and names, clamped on the way in, so a snippet file may carry them too.
            if (nObj->getProperty(kSnapshotsNodeKey).isObject())
                n->setProperty(kSnapshotsNodeKey,
                               snippet_detail::snapshotsForSnippet(nObj->getProperty("type"),
                                                                   nObj->getProperty(kSnapshotsNodeKey), idForUuid));
            // The sounds a module is still waiting for, so a copy names them too.
            if (const auto saved = nObj->getProperty("cardView").getProperty("savedWith", {});
                includeExtraState && saved.isArray())
                n->setProperty(kSavedWithKey, saved);
            auto pos = readPosition(nObj);
            n->setProperty("position", makePosition({pos.x - origin.x, pos.y - origin.y}));
            nodes.add(juce::var(n.get()));
        }
    }
    root->setProperty("nodes", nodes);

    // Only wires wholly inside the selection. Hops through an Attenuverter drop out for free
    // here, because attenuverters are never in `keep` — the routing is re-expressed below.
    juce::Array<juce::var> connections;
    if (auto* connList = arrayProperty(fullObj, "connections")) {
        for (const auto& cVar : *connList) {
            auto* cObj = cVar.getDynamicObject();
            if (cObj == nullptr)
                continue;
            if (keep.count(intProperty(cObj, "src", -1)) == 0 || keep.count(intProperty(cObj, "dst", -1)) == 0)
                continue;

            juce::DynamicObject::Ptr c = new juce::DynamicObject();
            c->setProperty("src", intProperty(cObj, "src"));
            c->setProperty("srcPort", intProperty(cObj, "srcPort"));
            c->setProperty("dst", intProperty(cObj, "dst"));
            c->setProperty("dstPort", intProperty(cObj, "dstPort"));
            c->setProperty("isMidi", cObj->getProperty("isMidi"));
            connections.add(juce::var(c.get()));
        }
    }
    root->setProperty("connections", connections);

    juce::Array<juce::var> modulations;
    if (auto* modList = arrayProperty(fullObj, "modulations")) {
        for (const auto& mVar : *modList) {
            auto* mObj = mVar.getDynamicObject();
            if (mObj == nullptr)
                continue;
            if (keep.count(intProperty(mObj, "source", -1)) == 0 || keep.count(intProperty(mObj, "dest", -1)) == 0)
                continue;

            juce::DynamicObject::Ptr m = new juce::DynamicObject();
            m->setProperty("source", intProperty(mObj, "source"));
            m->setProperty("sourcePort", intProperty(mObj, "sourcePort"));
            m->setProperty("dest", intProperty(mObj, "dest"));
            m->setProperty("destPort", intProperty(mObj, "destPort"));
            if (mObj->hasProperty("amount"))
                m->setProperty("amount", mObj->getProperty("amount"));
            if (mObj->hasProperty("bypass"))
                m->setProperty("bypass", mObj->getProperty("bypass"));
            if (mObj->hasProperty("curve"))
                m->setProperty("curve", mObj->getProperty("curve"));
            modulations.add(juce::var(m.get()));
        }
    }
    root->setProperty("modulations", modulations);

    captureMacros(*root, graph, keep, macros, origin);

    return juce::var(root.get());
}

// ---------------------------------------------------------------------------------------
// Insert preparation
// ---------------------------------------------------------------------------------------

juce::uint32 SnippetManager::nextFreeIdBase(const juce::AudioProcessorGraph& graph) {
    juce::uint32 maxUid = 0;
    for (auto* node : graph.getNodes())
        maxUid = juce::jmax(maxUid, node->nodeID.uid);
    return maxUid + 1;
}

// outIdMap (optional): each snippet node id -> the id it was renumbered to.
juce::var SnippetManager::prepareForInsert(const juce::var& snippet, juce::Point<int> dropPos, juce::uint32 idBase,
                                           bool includeExtraState, std::map<int, int>* outIdMap) {
    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    auto* src = snippet.getDynamicObject();

    // NodeID{0} is the graph's invalid-node sentinel, so ids must start at 1.
    juce::uint32 next = juce::jmax<juce::uint32>(1, idBase);
    std::map<int, int> idMap;

    juce::Array<juce::var> nodes;
    if (auto* nodeList = arrayProperty(src, "nodes")) {
        for (const auto& nVar : *nodeList) {
            auto* nObj = nVar.getDynamicObject();
            if (nObj == nullptr || !nObj->hasProperty("id") || !nObj->hasProperty("type"))
                continue;

            const int oldId = intProperty(nObj, "id", -1);
            if (oldId < 0 || idMap.count(oldId) > 0)
                continue; // malformed or duplicate id — drop rather than alias two nodes together

            const int newId = (int)next++;
            idMap[oldId] = newId;

            juce::DynamicObject::Ptr n = new juce::DynamicObject();
            n->setProperty("id", newId);
            n->setProperty("type", nObj->getProperty("type"));
            if (nObj->hasProperty("params"))
                n->setProperty("params", nObj->getProperty("params"));
            // Dropped unless explicitly asked for: applyJSONToGraph honours `state` on the trusted
            // path, and a snippet read off disk must not be able to carry one.
            if ((includeExtraState || stateIsSafeInSnippetFile(nObj->getProperty("type"))) &&
                nObj->hasProperty("state"))
                n->setProperty("state", nObj->getProperty("state"));
            // The per-instance card layout rides the same rule as "state": kept by the in-app
            // clipboard and duplicate, dropped from a snippet file on disk.
            if (includeExtraState && nObj->getProperty(kCardLayoutNodeProperty).isObject())
                n->setProperty(kCardLayoutNodeProperty, nObj->getProperty(kCardLayoutNodeProperty));
            if (includeExtraState && nObj->getProperty(kControlStyleNodeProperty).isObject())
                n->setProperty(kControlStyleNodeProperty, nObj->getProperty(kControlStyleNodeProperty));
            // Stored settings are numbers and names, clamped on the way in, so a snippet file may carry them too.
            if (nObj->getProperty(kSnapshotsNodeKey).isObject())
                n->setProperty(kSnapshotsNodeKey, nObj->getProperty(kSnapshotsNodeKey));
            if (includeExtraState && nObj->hasProperty(kSavedWithKey))
                n->setProperty(kSavedWithKey, nObj->getProperty(kSavedWithKey));
            auto pos = readPosition(nObj);
            n->setProperty("position", makePosition({pos.x + dropPos.x, pos.y + dropPos.y}));
            nodes.add(juce::var(n.get()));
        }
    }
    snippet_detail::renumberMacroSnapshots(nodes, idMap);
    root->setProperty("nodes", nodes);

    juce::Array<juce::var> connections;
    if (auto* connList = arrayProperty(src, "connections")) {
        for (const auto& cVar : *connList) {
            auto* cObj = cVar.getDynamicObject();
            if (cObj == nullptr)
                continue;
            auto srcIt = idMap.find(intProperty(cObj, "src", -1));
            auto dstIt = idMap.find(intProperty(cObj, "dst", -1));
            if (srcIt == idMap.end() || dstIt == idMap.end())
                continue; // references a node this snippet doesn't carry

            juce::DynamicObject::Ptr c = new juce::DynamicObject();
            c->setProperty("src", srcIt->second);
            c->setProperty("srcPort", intProperty(cObj, "srcPort"));
            c->setProperty("dst", dstIt->second);
            c->setProperty("dstPort", intProperty(cObj, "dstPort"));
            c->setProperty("isMidi", cObj->getProperty("isMidi"));
            connections.add(juce::var(c.get()));
        }
    }
    root->setProperty("connections", connections);

    juce::Array<juce::var> modulations;
    if (auto* modList = arrayProperty(src, "modulations")) {
        for (const auto& mVar : *modList) {
            auto* mObj = mVar.getDynamicObject();
            if (mObj == nullptr)
                continue;
            auto srcIt = idMap.find(intProperty(mObj, "source", -1));
            auto dstIt = idMap.find(intProperty(mObj, "dest", -1));
            if (srcIt == idMap.end() || dstIt == idMap.end())
                continue;

            juce::DynamicObject::Ptr m = new juce::DynamicObject();
            m->setProperty("source", srcIt->second);
            m->setProperty("sourcePort", intProperty(mObj, "sourcePort"));
            m->setProperty("dest", dstIt->second);
            m->setProperty("destPort", intProperty(mObj, "destPort"));
            if (mObj->hasProperty("amount"))
                m->setProperty("amount", mObj->getProperty("amount"));
            if (mObj->hasProperty("bypass"))
                m->setProperty("bypass", mObj->getProperty("bypass"));
            if (mObj->hasProperty("curve"))
                m->setProperty("curve", mObj->getProperty("curve"));
            modulations.add(juce::var(m.get()));
        }
    }
    root->setProperty("modulations", modulations);

    remapMacros(*root, src, idMap, dropPos);

    if (outIdMap != nullptr)
        *outIdMap = idMap;
    return juce::var(root.get());
}

// ---------------------------------------------------------------------------------------
// Insertion
// ---------------------------------------------------------------------------------------

// Second pass of restoreMacros, once every kept macro has its members and parent: each face resolves against the
// macro's restored descendants (minus every port node) and is validated there; a bad face is dropped alone.
static void restoreMacroFaces(std::vector<Macro>& macros, const std::vector<bool>& keep,
                              const juce::Array<juce::var>& macrosList,
                              const std::map<int, juce::String>& uuidForSnippetId, juce::AudioProcessorGraph& graph) {
    MacroSet restored;
    std::set<juce::String> portNodes;
    for (size_t i = 0; i < macros.size(); ++i) {
        if (!keep[i])
            continue;
        restored.add(macros[i]);
        for (const auto& port : macros[i].ports)
            portNodes.insert(port.nodeUuid);
    }
    for (size_t i = 0; i < macros.size(); ++i) {
        auto* macroObj = macrosList[(int)i].getDynamicObject();
        if (!keep[i] || macroObj == nullptr || !macroObj->hasProperty("face"))
            continue;
        auto faceNodes = restored.descendantMembers(macros[i].id);
        for (const auto& port : portNodes)
            faceNodes.erase(port);
        if (auto face = restoreSnippetMacroFace(macroObj->getProperty("face"), uuidForSnippetId, faceNodes, graph))
            macros[i].face = *face;
    }
}

// Turns the prepared snippet's "macros" entries into live synth::Macro values with freshly
// resolved node uuids. Every entry gets a fresh macro id up front so a child's parentId can name
// its parent whichever of the two is listed first (MacroSet::add keeps an id that is already set).
static void restoreMacros(std::vector<Macro>& out, const juce::Array<juce::var>* macrosList,
                          const std::map<int, juce::AudioProcessorGraph::NodeID>& idMap,
                          juce::AudioProcessorGraph& graph) {
    if (macrosList == nullptr)
        return;

    const size_t n = (size_t)macrosList->size();
    const auto parents = snippet_detail::readMacroParents(*macrosList);
    std::vector<Macro> macros(n);
    std::vector<int> counts(n, -1);
    // Every macro's resolved members, snippet-wide: a parent's face may name a nested child's member.
    std::map<int, juce::String> uuidForAnySnippetId;
    for (size_t i = 0; i < n; ++i) {
        auto* macroObj = (*macrosList)[(int)i].getDynamicObject();
        if (macroObj == nullptr)
            continue;
        auto* memberList = arrayProperty(macroObj, "members");
        if (memberList == nullptr)
            continue;

        Macro& macro = macros[i];
        macro.id = juce::Uuid().toDashedString();
        macro.name = macroObj->getProperty("name").toString();
        macro.colour = juce::Colour::fromString(macroObj->getProperty("colour").toString());
        macro.collapsed = (bool)macroObj->getProperty("collapsed");
        if (auto* boundsObj = macroObj->getProperty("bounds").getDynamicObject()) {
            macro.bounds = {intProperty(boundsObj, "x"), intProperty(boundsObj, "y"), intProperty(boundsObj, "w"),
                            intProperty(boundsObj, "h")};
        }
        // Snippet node id -> the uuid just resolved/assigned for it, so the ports loop below can
        // look a port's node up by the same id its "node" field names, without re-walking the
        // graph or re-generating a second uuid for a node this loop already touched.
        std::map<int, juce::String> uuidForSnippetId;
        for (const auto& memberVar : *memberList) {
            const int snippetId = (int)memberVar;
            auto it = idMap.find(snippetId);
            if (it == idMap.end())
                continue;
            auto* node = graph.getNodeForId(it->second);
            if (node == nullptr)
                continue;
            // A freshly pasted node has no "uuid" yet -- applyJSONToGraph only adopts one from the
            // incoming JSON when trusted AND the JSON carried one (it never does for a snippet
            // node, see extractSnippet), so generate it here rather than reading an empty
            // property. ensureNodeUuid is the same lazy-generation graphToJSON itself uses.
            const juce::String uuid = AIStateMapper::ensureNodeUuid(node);
            if (uuid.isNotEmpty()) {
                macro.members.push_back(uuid);
                uuidForSnippetId[snippetId] = uuid;
                uuidForAnySnippetId[snippetId] = uuid;
            }
        }
        counts[i] = (int)macro.members.size();
        macro.snapshotNode = snippet_detail::restoreMacroSnapshotNode(*macroObj, idMap, graph);

        // Ports: resolve each port's snippet node id through the map just built. Built FROM the
        // resolved member map, not independently -- a port whose member failed to resolve (node
        // vanished, uuid generation failed) must drop with it, or MacroSet::fromVar's "every
        // port's nodeUuid must be one of this macro's own members" invariant (MacroSet.h) would
        // reject the WHOLE macro set the next time this project round-trips through save/load.
        if (auto* portList = arrayProperty(macroObj, "ports")) {
            for (const auto& portVar : *portList) {
                auto* portObj = portVar.getDynamicObject();
                if (portObj == nullptr)
                    continue;
                auto uuidIt = uuidForSnippetId.find(intProperty(portObj, "node", -1));
                if (uuidIt == uuidForSnippetId.end())
                    continue;

                MacroPort port;
                port.nodeUuid = uuidIt->second;
                port.isInput = (bool)portObj->getProperty("isInput");
                port.name = portObj->getProperty("name").toString();
                port.order = intProperty(portObj, "order");

                const juce::String kindStr = portObj->getProperty("kind").toString();
                if (kindStr == "midi")
                    port.kind = MacroPortKind::Midi;
                else if (kindStr == "audioCV")
                    port.kind = MacroPortKind::AudioCV;
                else
                    continue; // matches MacroPort::fromVar's strictness on "kind"

                if (portObj->hasProperty("colour"))
                    port.colour = juce::Colour::fromString(portObj->getProperty("colour").toString());
                macro.ports.push_back(std::move(port));
            }
        }
    }

    const auto keep = macrosToKeep(counts, parents);
    // Resolve every parentId before moving anything out: a moved-from parent would have lost its id.
    for (size_t i = 0; i < n; ++i)
        if (keep[i] && parents[i] >= 0 && keep[(size_t)parents[i]])
            macros[i].parentId = macros[(size_t)parents[i]].id;
    restoreMacroFaces(macros, keep, *macrosList, uuidForAnySnippetId, graph);
    for (size_t i = 0; i < n; ++i)
        if (keep[i])
            out.push_back(std::move(macros[i]));
}

// outCopies (optional): each snippet node id (extractSnippet writes the source node's own uid) -> the NodeID of its
// copy, so a caller that extracted from a live graph can re-create the cables that left the selection.
std::vector<SnippetManager::NodeID> SnippetManager::insertSnippet(const juce::var& snippet,
                                                                  juce::AudioProcessorGraph& graph,
                                                                  juce::Point<int> dropPos, bool includeExtraState,
                                                                  std::vector<Macro>* outMacros, bool trustedPayload,
                                                                  std::map<int, NodeID>* outCopies) {
    std::map<int, int> snippetToPrepared;
    auto prepared = prepareForInsert(snippet, dropPos, nextFreeIdBase(graph), includeExtraState, &snippetToPrepared);

    auto* preparedObj = prepared.getDynamicObject();
    auto* preparedNodes = arrayProperty(preparedObj, "nodes");
    if (preparedNodes == nullptr || preparedNodes->isEmpty())
        return {};

    // A snippet is a file on disk, so it can be hand-edited, truncated or copied in from
    // elsewhere: run the STRICT (untrusted) validation first so a malformed snippet is rejected
    // whole rather than applied halfway.
    //
    // The apply itself then runs on the TRUSTED path, and that pairing is deliberate. The
    // untrusted apply path carries a heuristic for AI-authored patches: when a parameter's range
    // extends beyond [0,1] but the incoming value sits inside it, the value is treated as
    // normalised and rescaled. Snippet values come from graphToJSON and are already denormalised,
    // so that heuristic would silently corrupt any legitimate small value (a 0.5 Hz LFO rate
    // would land as several Hz). Validate strictly, apply faithfully.
    //
    // allowInternalModuleTypes: a snippet is our own graphToJSON output, so it may name internal
    // module types the AI is barred from authoring. That restriction guards against a MODEL
    // reaching for them; it is not a property of app-authored files, and applying it here would
    // reject legitimate snippets.
    //
    // validatePatch's untrusted path refuses ANY payload carrying a "macros" key (see
    // AIStateMapperValidation.cpp) - including our own snippet's, since that refusal can't distinguish a
    // patch suggestion smuggling one in from a snippet that legitimately carries one. Strip it for
    // validation only; applyJSONToGraph never reads "macros" and the resolution below reads
    // `preparedObj` directly, so restoring it afterwards is all that's needed.
    juce::var strippedMacros;
    const bool hadMacros = preparedObj->hasProperty("macros");
    if (hadMacros) {
        strippedMacros = preparedObj->getProperty("macros");
        preparedObj->removeProperty("macros");
    }
    if (!trustedPayload) {
        auto validation = AIStateMapper::validatePatch(prepared, graph, /*clearExisting=*/false,
                                                       /*trusted=*/false, /*allowInternalModuleTypes=*/true);
        if (hadMacros)
            preparedObj->setProperty("macros", strippedMacros);
        if (!validation.ok) {
            juce::Logger::writeToLog("SnippetManager::insertSnippet: snippet rejected - " + validation.message);
            return {};
        }
    } else if (hadMacros) {
        // Trusted path skips the untrusted validator (which refuses "macros"/"state"); the strip
        // above was made only for it, so restore the key here rather than leaving it removed.
        preparedObj->setProperty("macros", strippedMacros);
    }

    std::set<juce::uint32> before;
    for (auto* node : graph.getNodes())
        before.insert(node->nodeID.uid);

    // autoConnectNewNodes=false is essential, not incidental. Merge mode otherwise wires every new
    // audio node with no outgoing wire straight to Audio Output (and every MIDI-accepting node to an
    // existing MIDI source) as a convenience for AI-authored patches. A snippet is an exact
    // sub-graph: the wires it does NOT have are as deliberate as the ones it does, and those
    // convenience connections would splice the inserted group into the surrounding patch.
    //
    // idMap: this snippet's own node ids (the "id" prepareForInsert assigned, also what a
    // "macros" entry's members reference) -> the real NodeID applyJSONToGraph actually created.
    // Needed because merge-mode apply does not honour the requested id (see below).
    std::map<int, juce::AudioProcessorGraph::NodeID> idMap;
    if (!AIStateMapper::applyJSONToGraph(prepared, graph, /*clearExisting=*/false, /*trusted=*/true,
                                         /*autoConnectNewNodes=*/false, &idMap))
        return {};

    // Diff rather than trusting the requested ids: merge-mode apply assigns its own ids.
    std::vector<NodeID> added;
    for (auto* node : graph.getNodes()) {
        if (before.count(node->nodeID.uid) > 0)
            continue;
        if (!isSnippetEligible(node->getProcessor()))
            continue; // attenuverters rebuilt for modulations aren't user-selectable
        added.push_back(node->nodeID);
    }

    restoreSavedWith(*preparedNodes, idMap, graph);

    if (outMacros != nullptr)
        restoreMacros(*outMacros, arrayProperty(preparedObj, "macros"), idMap, graph);
    snippet_detail::dropUnclaimedSnapshotNodes(before, outMacros, graph);

    if (outCopies != nullptr)
        for (const auto& [snippetId, preparedId] : snippetToPrepared)
            if (const auto it = idMap.find(preparedId); it != idMap.end())
                (*outCopies)[snippetId] = it->second;

    return added;
}

// ---------------------------------------------------------------------------------------
// Metadata
// ---------------------------------------------------------------------------------------

int SnippetManager::getModuleCount(const juce::var& snippet) {
    if (auto* nodeList = arrayProperty(snippet.getDynamicObject(), "nodes"))
        return (int)std::count_if(nodeList->begin(), nodeList->end(),
                                  [](const auto& node) { return !snippet_detail::isMacroSnapshotsEntry(node); });
    return 0;
}

juce::String SnippetManager::getSnippetName(const juce::var& snippet) {
    if (auto* obj = snippet.getDynamicObject()) {
        if (obj->hasProperty("name"))
            return obj->getProperty("name").toString();
    }
    return {};
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

juce::String SnippetManager::sanitiseName(const juce::String& raw) {
    // createLegalFileName strips path separators and other characters the filesystem rejects;
    // the name doubles as the on-disk filename, so a user-typed string never reaches the
    // filesystem unfiltered.
    auto cleaned = juce::File::createLegalFileName(raw.trim());

    // Leading dots would produce a hidden file whose snippet is invisible in the sidebar.
    while (cleaned.startsWithChar('.'))
        cleaned = cleaned.substring(1);

    cleaned = cleaned.trim();
    if (cleaned.length() > kMaxNameLength)
        cleaned = cleaned.substring(0, kMaxNameLength).trim();

    return cleaned;
}

juce::File SnippetManager::fileForName(const juce::File& dir, const juce::String& name) {
    auto safe = sanitiseName(name);
    if (safe.isEmpty())
        return {};
    return dir.getChildFile(safe + kFileExtension);
}

bool SnippetManager::saveSnippet(const juce::File& dir, const juce::String& name, const juce::var& snippet) {
    auto safe = sanitiseName(name);
    if (safe.isEmpty())
        return false;
    if (getModuleCount(snippet) <= 0)
        return false;

    if (!dir.exists() && !dir.createDirectory())
        return false;

    // Persist the sanitised name so the sidebar label and the filename can never disagree.
    juce::var stored = snippet;
    if (auto* obj = stored.getDynamicObject())
        obj->setProperty("name", safe);

    auto file = dir.getChildFile(safe + kFileExtension);
    return writeTextSafely(file, juce::JSON::toString(stored));
}

juce::var SnippetManager::loadSnippet(const juce::File& file) {
    if (!file.existsAsFile())
        return {};
    auto json = juce::JSON::parse(file.loadFileAsString());
    if (!json.isObject())
        return {};
    return json;
}

juce::Array<SnippetInfo> SnippetManager::listSnippets(const juce::File& dir) {
    juce::Array<SnippetInfo> result;
    if (!dir.isDirectory())
        return result;

    juce::Array<juce::File> files;
    dir.findChildFiles(files, juce::File::findFiles, false, juce::String("*") + kFileExtension);

    for (const auto& file : files) {
        auto json = loadSnippet(file);
        if (!json.isObject())
            continue; // unreadable/corrupt file: skip it rather than surface a broken row

        SnippetInfo info;
        info.file = file;
        info.name = getSnippetName(json);
        if (info.name.isEmpty())
            info.name = file.getFileNameWithoutExtension();
        info.moduleCount = getModuleCount(json);
        info.customModule = isCustomModuleSnippet(json);
        if (info.customModule)
            info.memberTypes = customModuleMemberTypes(json);
        result.add(info);
    }

    SnippetNameComparator comparator;
    result.sort(comparator);

    return result;
}

bool SnippetManager::deleteSnippet(const juce::File& dir, const juce::String& name) {
    auto file = fileForName(dir, name);
    if (file == juce::File() || !file.existsAsFile())
        return false;
    return file.deleteFile();
}

juce::String SnippetManager::nameFromPayload(const juce::String& payload) {
    if (!isSnippetPayload(payload))
        return {};
    return payload.substring((int)juce::String(kPayloadPrefix).length());
}

} // namespace synth
