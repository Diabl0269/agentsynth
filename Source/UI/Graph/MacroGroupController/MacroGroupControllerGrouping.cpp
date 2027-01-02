// MacroGroupControllerGrouping.cpp
//
// Group/ungroup into a macro, collapse/expand, and membership add/remove. MacroGroupController is
// declared in MacroGroupController.h; sibling MacroGroupController*.cpp files in this directory
// hold the rest of the class. The colour picker, "Rename..." dialog and the macro context menu
// stay on GraphEditor (GraphEditorMacroPrompts.cpp) — see MacroGroupController.h's class comment
// for why (juce::Component::SafePointer<GraphEditor> needs a genuine GraphEditor&).

#include "MacroColourGlide.h"
#include "MacroGroupController.h"
#include "MacroGroupControllerInternal.h"
#include "MacroNesting.h"
#include "MacroSelectionUnits.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/AIStateMapper/GraphRebuildBatch.h"
#include "Mixer/MasterSplice.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/MacroGroupController/MacroPortMotion.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

#include <algorithm>

using namespace detail;

namespace {
using macro_units::Unit;

// Status text for a selection that can't be grouped, or empty when it can: at least two units that
// share one container (docs/macros/menu-and-membership.md#grouping-rules).
juce::String groupRefusal(const std::vector<Unit>& units) {
    if (units.size() < 2)
        return "Select at least two modules or macros to group into a macro.";
    if (!macro_units::commonContainer(units))
        return "Can't group: the selection spans different macros. Select modules inside one macro, or whole "
               "macros side by side.";
    return {};
}

// The loose units' own uuids, in selection order: a new macro's direct members.
std::vector<juce::String> looseUuids(const std::vector<Unit>& units) {
    std::vector<juce::String> out;
    for (const auto& unit : units)
        if (!unit.isMacro())
            out.push_back(unit.uuid);
    return out;
}

// Moves `units` under `newId`: each loose node leaves its container's direct members (a uuid is a
// direct member of exactly one macro, and MacroSet::fromVar rejects a save that breaks that), each
// whole macro is re-parented. Runs after MacroSet::add(newId), so the container keeps a child and
// never reads as empty.
void nestUnitsUnder(synth::MacroSet& macros, const juce::String& newId, const std::vector<Unit>& units) {
    for (const auto& unit : units) {
        if (unit.isMacro()) {
            macros.setParent(unit.macroId, newId);
            continue;
        }
        if (auto* owner = macros.find(unit.container); owner != nullptr && owner->id != newId)
            owner->members.erase(std::remove(owner->members.begin(), owner->members.end(), unit.uuid),
                                 owner->members.end());
    }
}

// The canvas footprint of `units`: each loose module's card, each whole macro's hull (expanded) or
// card (collapsed) — where the new macro's own collapsed card is seeded.
juce::Rectangle<int> unitsFootprint(const MacroGroupController& controller, GraphCanvasHost& host,
                                    const std::vector<Unit>& units) {
    juce::Rectangle<int> bounds;
    auto add = [&bounds](juce::Rectangle<int> r) {
        if (!r.isEmpty())
            bounds = bounds.isEmpty() ? r : bounds.getUnion(r);
    };
    for (const auto& unit : units) {
        if (unit.isMacro()) {
            if (const auto* m = host.getMacros().find(unit.macroId))
                add(m->collapsed ? controller.macroCableAnchorBounds(*m) : controller.macroHullBounds(unit.macroId));
            continue;
        }
        for (auto* comp : host.modules())
            if (comp != nullptr && comp->getNodeId() == unit.nodeId) {
                add(comp->getBounds());
                break;
            }
    }
    return bounds;
}

// The output dock (Master / Rec Tap / Audio Output) is owned by GraphEditor::reflowOutputDock and never joins a macro.
bool isDockUuid(GraphCanvasHost& host, const juce::String& uuid) {
    for (auto* node : host.graph().getNodes())
        if (node != nullptr && node->properties["uuid"].toString() == uuid)
            return synth::isOutputDockProcessor(node->getProcessor());
    return false;
}
} // namespace

// The grouping itself, inside the caller's undo record: `ids`' units become a new collapsed macro whose parent is the
// units' shared container: loose modules become its direct members, whole macros its children. So "nest whole macros"
// and "group modules inside an open macro" are the same operation.
juce::String MacroGroupController::groupNodes(const std::vector<juce::AudioProcessorGraph::NodeID>& ids,
                                              const juce::String& name, synth::MacroFaceRef face,
                                              bool autoCreatePorts) {
    const auto units = macro_units::unitsFor(*this, host_.getMacros(), ids);
    const auto container = macro_units::commonContainer(units);
    if (!container)
        return {};
    // The crossing plan is read off the LIVE graph, before the macro exists: resolveMemberNodeId (which
    // buildMacroPortCrossingPlan uses internally) only knows about macros already in the macro set, so this has to
    // work off the uuid list directly (see docs/macros/auto-ports.md#the-auto-port-preference). The inside set
    // holds every nested module and port of a whole child macro, so a cable leaving a child's outlet port gets a
    // port on the new macro too.
    std::vector<MacroPortCrossingGroup> portPlan;
    if (autoCreatePorts)
        portPlan = buildMacroPortCrossingPlan(macro_units::insideUuids(host_.getMacros(), units));

    synth::Macro macro;
    macro.name = name;
    macro.members = looseUuids(units);
    macro.parentId = *container;
    macro.collapsed = true;
    macro.face = std::move(face);
    const auto footprint = unitsFootprint(*this, host_, units);
    const auto origin = footprint.isEmpty() ? juce::Point<int>() : footprint.getTopLeft();
    macro.bounds = juce::Rectangle<int>(origin.x, origin.y, synth::LayoutUtil::kSingleWidth, kMacroCardHeight);

    CardGlideAnimator::Scope glide(host_.cardGlide()); // the neighbours makeRoomFor pushes glide
    const auto newId = host_.getMacros().add(macro);
    nestUnitsUnder(host_.getMacros(), newId, units);
    // Splice BEFORE updateComponents(): the spliced port nodes must exist, and be macro members, before the card/hull
    // layout that updateComponents() triggers runs against them, never group-then-add as a second pass.
    if (!portPlan.empty())
        spliceMacroPorts(newId, portPlan);
    host_.updateComponents();
    makeRoomFor("m:" + newId);
    return newId;
}

// Groups the selection into one macro as one undo step, and selects it.
juce::String MacroGroupController::groupSelectionIntoMacro(bool autoCreatePorts) {
    const synth::GraphRebuildScope rebuildScope{host_.graph()};
    auto ids = host_.getSelection().getSelected();
    ids.erase(std::remove_if(ids.begin(), ids.end(),
                             [this](juce::AudioProcessorGraph::NodeID id) {
                                 auto* node = host_.graph().getNodeForId(id);
                                 // A node that is gone has no persistent identity to group by.
                                 return node == nullptr || synth::isOutputDockProcessor(node->getProcessor());
                             }),
              ids.end());
    // A module freshly dropped onto the canvas has no "uuid" property yet: it's only ever lazily assigned on first
    // save (synth::AIStateMapper::graphToJSON). Assign it here too, the same way, so grouping newly-placed modules
    // doesn't drop them from the selection.
    for (auto id : ids)
        synth::AIStateMapper::ensureNodeUuid(host_.graph().getNodeForId(id));

    if (const auto refusal = groupRefusal(macro_units::unitsFor(*this, host_.getMacros(), ids)); refusal.isNotEmpty()) {
        host_.reportStatusMessage(refusal);
        return {};
    }

    juce::String newId;
    // The pictures and places of every card as they stand now: the new macro has no entry of its own, so its fold is
    // built from these once it exists (foldChangedMacros) and the members fly into the closed card like a collapse.
    const auto foldBefore = snapshotFoldState();
    auto doGroup = [this, &ids, &newId, &foldBefore, autoCreatePorts] {
        CardGlideAnimator::Scope glide(host_.cardGlide());
        newId = groupNodes(ids, "Macro", {}, autoCreatePorts);
        foldChangedMacros(foldBefore); // every card is final; this only animates how the members got into the card
    };

    if (host_.undo())
        host_.undo()->recordGraphAndMacroChange(host_.graph(), host_.getMacros(), doGroup);
    else
        doGroup();

    if (!newId.isEmpty()) {
        selectMacro(newId, false);
        if (onMacroCreated) // a user grouped a selection into a macro (usage statistics)
            onMacroCreated();
    }

    host_.requestRepaint();
    return newId;
}

// Track creation's grouping: `memberUuids` (fresh nodes) must all sit directly in one container
// (usually top level), and the new macro nests there; members spread across containers abort the call.
juce::String MacroGroupController::addMacroForMembers(const std::vector<juce::String>& memberUuids,
                                                      const juce::String& name, juce::Point<int> origin) {
    if (memberUuids.empty())
        return {};

    auto containerOf = [this](const juce::String& uuid) {
        const auto* owner = host_.getMacros().findByMember(uuid);
        return owner != nullptr ? owner->id : juce::String();
    };
    const juce::String container = containerOf(memberUuids.front());
    for (const auto& uuid : memberUuids)
        if (containerOf(uuid) != container)
            return {};

    synth::Macro macro;
    macro.name = name;
    macro.members = memberUuids;
    macro.parentId = container;
    macro.collapsed = true;
    macro.bounds = juce::Rectangle<int>(origin.x, origin.y, synth::LayoutUtil::kSingleWidth, kMacroCardHeight);

    if (auto* owner = host_.getMacros().find(container))
        for (const auto& uuid : memberUuids)
            owner->members.erase(std::remove(owner->members.begin(), owner->members.end(), uuid), owner->members.end());
    return host_.getMacros().add(macro);
}

namespace {
// What an add into `macroId` moves, resolved as grouping units (MacroSelectionUnits.h): loose nodes
// that sit in no macro or directly beside the macro (in its own container), and whole macros beside
// it, which become its children. Anything already inside `macroId` is skipped. `refused` is set when
// a unit sits at another level, and the whole add is then abandoned (all-or-nothing, like grouping).
struct AddPlan {
    std::vector<Unit> units;
    bool refused = false;
};

// An ownerless node is accepted at any depth: the Cmd-drag finalize and a library drop hand this
// method a node they have just taken out of (or never put in) any macro.
AddPlan planAdd(const MacroGroupController& controller, const synth::MacroSet& macros, const synth::Macro& macro,
                const std::vector<juce::String>& memberUuids) {
    const auto inside = macros.descendantMembers(macro.id);
    std::vector<macro_units::SelectedNode> candidates;
    for (const auto& uuid : memberUuids)
        if (inside.count(uuid) == 0)
            candidates.push_back({controller.resolveMemberNodeId(uuid), uuid});

    AddPlan plan;
    plan.units = macro_units::resolveUnits(macros, candidates);
    for (const auto& unit : plan.units) {
        const bool beside = unit.container == macro.parentId;
        const bool ownerless = !unit.isMacro() && unit.container.isEmpty();
        if (!beside && !ownerless)
            plan.refused = true;
    }
    return plan;
}
} // namespace

// Adds the selection to an existing macro under the same unit rule grouping uses: modules beside the
// macro join it directly, whole macros beside it nest under it.
void MacroGroupController::addSelectionToMacro(const juce::String& macroId,
                                               const std::vector<juce::String>& requestedUuids, bool recordUndo) {
    const synth::GraphRebuildScope rebuildScope{host_.graph()};
    std::vector<juce::String> memberUuids;
    for (const auto& uuid : requestedUuids)
        if (!isDockUuid(host_, uuid))
            memberUuids.push_back(uuid);
    const auto* macro = host_.getMacros().find(macroId);
    if (macro == nullptr || memberUuids.empty())
        return;

    // Abort the WHOLE add rather than adding the rest and silently skipping a module at another level.
    const auto plan = planAdd(*this, host_.getMacros(), *macro, memberUuids);
    if (plan.refused) {
        host_.reportStatusMessage("Can't add: a selected module is inside a different macro. Ungroup it first.");
        return;
    }
    if (plan.units.empty())
        return;

    // Every uuid genuinely new to THIS macro's subtree — the ones the port-crossing plan below cares
    // about, a nested child's modules and ports included.
    const auto toAdd = macro_units::insideUuids(host_.getMacros(), plan.units);

    // Computed off the PRE-add graph/macro state — pure reads, no mutation yet.
    const auto addPlan = buildMacroPortCrossingPlanForNewMembers(macroId, toAdd);
    const auto portsToSpliceOut = macroPortsThatBecomeInteriorOnAdd(macroId, toAdd);

    auto& graph = host_.graph();
    std::vector<juce::AudioProcessorGraph::NodeID> leaving;
    for (const auto& portUuid : portsToSpliceOut)
        leaving.push_back(resolveMemberNodeId(portUuid));
    auto doAdd = [this, macroId, units = plan.units, addPlan, portsToSpliceOut] {
        nestUnitsUnder(host_.getMacros(), macroId, units);
        for (const auto& unit : units)
            if (!unit.isMacro())
                host_.getMacros().addMember(macroId, unit.uuid);
        if (!addPlan.empty())
            spliceMacroPorts(macroId, addPlan);
        // Splice-out AFTER splice-in — see this method's header comment for the ordering
        // rationale (kept in MacroGroupController.h's declaration).
        for (const auto& portUuid : portsToSpliceOut) {
            if (auto* liveMacro = host_.getMacros().find(macroId))
                spliceOutMacroPort(*liveMacro, portUuid);
        }
        host_.updateComponents();
        makeRoomFor("m:" + macroId);
    };

    // recordUndo=false runs doAdd() directly — an outer caller (GraphEditor's Cmd/Ctrl-drag
    // reparent finalize) already opened its own recordGraphAndMacroChange around a bigger gesture
    // and needs this membership change inside THAT one undo step, not a second one of its own.
    const auto record = [&] {
        if (recordUndo && host_.undo())
            host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doAdd);
        else
            doAdd();
    };
    if (leaving.empty())
        record();
    else if (recordUndo)
        macro_port_motion::run(host_, leaving, /*dissolving=*/false, record);
    else // an outer gesture slides the cables itself
        macro_port_motion::ghostLeaving(host_, leaving, record);

    host_.requestRepaint();
}

namespace {
// Takes `uuid` out of `macroId` one level: into the parent macro when there is one (a nested
// macro's member leaves to its parent's own space), out of every macro otherwise. A macro left
// with no direct members and no children dissolves, exactly as removeMemberEverywhere does.
void moveMemberUpOneLevel(synth::MacroSet& macros, const juce::String& macroId, const juce::String& uuid) {
    const juce::String parentId = macros.parentOf(macroId);
    auto* macro = macros.find(macroId);
    if (parentId.isEmpty() || macro == nullptr) {
        macros.removeMemberEverywhere(uuid);
        return;
    }
    macro->members.erase(std::remove(macro->members.begin(), macro->members.end(), uuid), macro->members.end());
    macros.addMember(parentId, uuid);
    if (macro->members.empty() && macros.childrenOf(macroId).empty())
        macros.remove(macroId);
}
} // namespace

void MacroGroupController::removeSelectionFromMacro(const juce::String& macroId,
                                                    const std::vector<juce::String>& memberUuids, bool recordUndo) {
    const synth::GraphRebuildScope rebuildScope{host_.graph()};
    const auto* macro = host_.getMacros().find(macroId);
    if (macro == nullptr || memberUuids.empty())
        return;

    // Ports have their own delete affordance — pulling one out of `members` here would desync
    // Macro::ports without splicing its cable back the way that affordance does.
    std::vector<juce::String> toRemove;
    for (const auto& uuid : memberUuids)
        if (macro->hasMember(uuid) && !macro->memberIsPort(uuid))
            toRemove.push_back(uuid);
    if (toRemove.empty())
        return;

    // A cable from a departing member to one that's staying is about to become a real
    // boundary crossing — computed off the PRE-remove graph, before anything moves.
    const auto removePlan = buildMacroPortCrossingPlanForRemovedMembers(macroId, toRemove);
    // The mirror image of addSelectionToMacro's macroPortsThatBecomeInteriorOnAdd — an
    // EXISTING port whose interior leg was exactly one of the departing members is now bridging
    // two things that are both external, so splice it out the same way ungroup does, instead of
    // leaving it stranded on the hull.
    const auto obsoletePorts = macroPortsThatBecomeObsoleteOnRemove(macroId, toRemove);

    auto& graph = host_.graph();
    auto doRemove = [this, macroId, toRemove, removePlan, obsoletePorts] {
        // Splice BEFORE the membership removal below: spliceMacroPorts/spliceOutMacroPort both
        // need the macro to still resolve, and removeMemberEverywhere can dissolve the macro
        // record outright if this drops its last member.
        if (!removePlan.empty())
            spliceMacroPorts(macroId, removePlan);
        for (const auto& portUuid : obsoletePorts)
            if (auto* liveMacro = host_.getMacros().find(macroId))
                spliceOutMacroPort(*liveMacro, portUuid);
        for (const auto& uuid : toRemove)
            moveMemberUpOneLevel(host_.getMacros(), macroId, uuid);
        host_.updateComponents();
        // The hull shrank: neighbours its growth pushed aside may return (a no-op when the macro dissolved).
        returnDisplacedNeighbours(macroId, /*keepBlocked=*/true);
    };

    // See addSelectionToMacro's matching comment above: an outer gesture (a drag) records the change and slides the
    // cables itself, so only the jacks' exit is left to do here.
    std::vector<juce::AudioProcessorGraph::NodeID> leaving;
    for (const auto& portUuid : obsoletePorts)
        leaving.push_back(resolveMemberNodeId(portUuid));
    if (!recordUndo) {
        macro_port_motion::ghostLeaving(host_, leaving, doRemove);
    } else {
        macro_port_motion::run(host_, leaving, /*dissolving=*/true, [&] {
            if (host_.undo())
                host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doRemove);
            else
                doRemove();
        });
    }

    host_.requestRepaint();
}

void MacroGroupController::removeNodeFromMacro(juce::AudioProcessorGraph::NodeID nodeId) {
    const juce::String uuid = nodeUuidFor(nodeId);
    if (uuid.isEmpty())
        return;
    const auto* macro = host_.getMacros().findByMember(uuid);
    if (macro == nullptr)
        return;
    removeSelectionFromMacro(macro->id, {uuid});
}

// True when grouping the selection would create a macro with a cable crossing its boundary — what
// gates the auto-port modal. False for a selection grouping would refuse, so the refusal's status
// message shows instead of a modal. NodeID-based: a freshly-dropped, never-saved module has no "uuid"
// property yet, so gating on resolvable uuids would silently miss the crossing cable on the single
// most common real path. buildMacroPortCrossingPlan()'s NodeID overload needs no uuid at all.
bool MacroGroupController::selectionHasCrossingMacroCable() const {
    const auto units = macro_units::unitsFor(*this, host_.getMacros(), host_.getSelection().getSelected());
    if (units.size() < 2 || !macro_units::commonContainer(units))
        return false;
    return !buildMacroPortCrossingPlan(macro_units::insideNodeIdsFor(*this, host_.getMacros(), units)).empty();
}

namespace {
// The macros an ungroup acts on: each selected node's direct owner, widened to the OUTERMOST ancestor
// whose whole subtree is selected (selecting a parent selects every nested module, and that means
// "ungroup the parent", not "ungroup every level").
std::set<juce::String> ungroupTargets(const synth::MacroSet& macros, const std::set<juce::String>& selectedUuids) {
    std::set<juce::String> targets;
    for (const auto& uuid : selectedUuids) {
        const auto* owner = macros.findByMember(uuid);
        if (owner == nullptr)
            continue;
        juce::String target = owner->id;
        for (const auto& ancestorId : macros.ancestorChain(owner->id)) {
            const auto subtree = macros.descendantMembers(ancestorId);
            if (std::includes(selectedUuids.begin(), selectedUuids.end(), subtree.begin(), subtree.end()))
                target = ancestorId; // chain runs inner -> outer, so the last hit is the outermost
        }
        targets.insert(target);
    }
    return targets;
}
} // namespace

void MacroGroupController::ungroupSelection() {
    const synth::GraphRebuildScope rebuildScope{host_.graph()};
    std::set<juce::String> selectedUuids;
    for (auto id : host_.getSelection().getSelected())
        if (const auto uuid = nodeUuidFor(id); uuid.isNotEmpty())
            selectedUuids.insert(uuid);
    const auto macroIdsToRemove = ungroupTargets(host_.getMacros(), selectedUuids);

    if (macroIdsToRemove.empty()) {
        host_.reportStatusMessage("Select a macro's modules to ungroup it.");
        return;
    }

    auto& graph = host_.graph();
    const auto foldBefore = snapshotFoldState(); // a closed macro's modules unfold out of its card
    auto doUngroup = [this, macroIdsToRemove] {
        std::vector<juce::AudioProcessorGraph::NodeID> newSelection;
        for (const auto& macroId : macroIdsToRemove) {
            auto* m = host_.getMacros().find(macroId);
            if (m == nullptr)
                continue; // defensive: shouldn't happen mid-transaction

            // What the ungrouped macro held, for the re-selection below: its own modules and every nested
            // child's (never a port node: those are spliced out or belong to a surviving child).
            std::vector<juce::String> promoted;
            for (const auto& uuid : macro_nesting::orderedDescendantMembers(host_.getMacros(), macroId)) {
                const auto* owner = host_.getMacros().findByMember(uuid);
                if (owner == nullptr || !owner->memberIsPort(uuid))
                    promoted.push_back(uuid);
            }

            // Ungroup removes THIS macro's input/output ports (a child keeps its own). Splice every one of them back
            // out FIRST — auto-created and hand-added alike — restoring the external<->internal wiring each one
            // proxied, before falling through to the plain-module behaviour below. Iterate a COPY: each call mutates
            // m->ports/m->members as it goes.
            const auto portsToSplice = m->ports;
            for (const auto& port : portsToSplice)
                spliceOutMacroPort(*m, port.nodeUuid);

            // Ungrouping is still presentation-only for the macro's real modules — every member left in m->members
            // at this point is an ordinary module, never deleted, never disconnected. Its direct members move up to
            // the parent macro (or top level); MacroSet::remove re-parents its child macros the same way.
            m = host_.getMacros().find(macroId);
            if (m == nullptr)
                continue;
            const juce::String parentId = m->parentId;
            if (parentId.isNotEmpty())
                for (const auto& uuid : m->members)
                    host_.getMacros().addMember(parentId, uuid);
            host_.getMacros().remove(macroId);

            for (const auto& uuid : promoted) {
                auto nodeId = resolveMemberNodeId(uuid);
                if (nodeId.uid != 0 &&
                    std::find(newSelection.begin(), newSelection.end(), nodeId) == newSelection.end())
                    newSelection.push_back(nodeId);
            }
        }
        host_.updateComponents();
        host_.setSelectedNodes(newSelection);
    };

    const auto recordUngroup = [&] {
        if (host_.undo())
            host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doUngroup);
        else
            doUngroup();
    };
    // A closed macro unfolds out of its card (foldChangedMacros); an open one only has its jacks to take away.
    bool anyClosed = false;
    std::vector<juce::AudioProcessorGraph::NodeID> leaving; // the open macros' jacks: a closed one's are in its card
    for (const auto& macroId : macroIdsToRemove) {
        const bool closed = host_.getMacros().isEffectivelyCollapsed(macroId);
        anyClosed = anyClosed || closed;
        if (const auto* macro = host_.getMacros().find(macroId); macro != nullptr && !closed)
            for (const auto& port : macro->ports)
                leaving.push_back(resolveMemberNodeId(port.nodeUuid));
    }
    if (anyClosed)
        macro_port_motion::runBesideUnfold(host_, leaving, recordUngroup);
    else
        macro_port_motion::run(host_, leaving, /*dissolving=*/false, recordUngroup);

    foldChangedMacros(foldBefore);
    host_.requestRepaint();
}

void MacroGroupController::toggleSelectionMacrosCollapsed() {
    bool anyExpanded = false;
    const auto touchedMacroIds = selectionFoldTargets(anyExpanded);

    // Refused only when the selection touches NO macro at all.
    if (touchedMacroIds.empty()) {
        host_.reportStatusMessage("Select a macro's modules to collapse or expand it.");
        return;
    }

    // DETERMINISTIC RULE: if any touched macro is expanded, collapse them ALL; otherwise every
    // touched macro is already collapsed, so expand them all.
    const bool targetCollapsed = anyExpanded;

    // ONE undo entry for the whole gesture, not one per macro — applyMacroCollapsed (the raw
    // mutation) runs inside one recorded change.
    auto& graph = host_.graph();
    const auto foldBefore = snapshotFoldState();
    auto doToggleAll = [this, touchedMacroIds, targetCollapsed] {
        batchingFolds_ = true;
        {
            GraphCanvasHost::StructureNotifyHold hold(host_); // a fold changes no structure: notify once
            for (const auto& macroId : touchedMacroIds)
                applyMacroCollapsed(macroId, targetCollapsed);
        }
        batchingFolds_ = false;
        returnDeferredNeighbours();
    };

    if (host_.undo())
        host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doToggleAll);
    else
        doToggleAll();

    foldChangedMacros(foldBefore);
    host_.requestRepaint();
}

// Cmd+G's single entry point (docs/macros/menu-and-membership.md#cmdg). In order:
//  1. only whole macros selected -> toggle them collapsed/expanded, as always;
//  2. two or more units under one container -> group them (nesting when the container is a macro, or
//     when a unit is itself a macro);
//  3. otherwise, a selection touching no macro goes to the group path, which refuses with a status
//     message; one touching a macro toggles the touched macros and leaves loose modules alone.
void MacroGroupController::groupOrToggleSelectionMacros() {
    const auto ids = host_.getSelection().getSelected();
    const auto units = macro_units::unitsFor(*this, host_.getMacros(), ids);
    if (macro_units::allWholeMacros(units)) {
        toggleSelectionMacrosCollapsed();
        return;
    }
    if (units.size() >= 2 && macro_units::commonContainer(units)) {
        // requestGroupSelectionIntoMacro() (GraphEditor, stays behind) additionally gates the
        // auto-port-preference modal.
        host_.requestGroupSelectionIntoMacro();
        return;
    }

    std::set<juce::String> touchedMacroIds;
    int looseCount = 0;
    for (auto id : ids) {
        const juce::String uuid = nodeUuidFor(id);
        const auto* m = uuid.isEmpty() ? nullptr : macro_toggle::targetFor(host_.getMacros(), uuid);
        if (m != nullptr)
            touchedMacroIds.insert(m->id);
        else
            ++looseCount;
    }

    if (touchedMacroIds.empty()) {
        host_.requestGroupSelectionIntoMacro();
        return;
    }

    toggleSelectionMacrosCollapsed();

    if (looseCount > 0) {
        const juce::String macroWord = touchedMacroIds.size() == 1 ? "macro" : "macros";
        const juce::String moduleWord = looseCount == 1 ? "module" : "modules";
        const juce::String verb = looseCount == 1 ? "was" : "were";
        host_.reportStatusMessage("Toggled " + juce::String((int)touchedMacroIds.size()) + " " + macroWord + "; " +
                                  moduleWord + " outside a macro " + verb + " left alone.");
    }
}

const synth::Macro* MacroGroupController::macroForNode(juce::AudioProcessorGraph::NodeID nodeId) const {
    const juce::String uuid = nodeUuidFor(nodeId);
    if (uuid.isEmpty())
        return nullptr;
    return host_.getMacros().findByMember(uuid);
}

// Selects the macro's members TRANSITIVELY (a nested child's members too), so a chip or card drag of
// a parent carries everything drawn inside it.
void MacroGroupController::selectMacro(const juce::String& macroId, bool additive) {
    if (host_.getMacros().find(macroId) == nullptr)
        return;

    const auto memberIds = macroSelectionIds(macroId);
    host_.applySelectionChange(additive ? synth::ui::unionSelection(host_.getSelection().getSelected(), memberIds)
                                        : memberIds);
}

std::vector<juce::AudioProcessorGraph::NodeID>
MacroGroupController::macroSelectionIds(const juce::String& macroId) const {
    std::vector<juce::AudioProcessorGraph::NodeID> memberIds;
    if (host_.getMacros().find(macroId) == nullptr)
        return memberIds;
    for (const auto& uuid : macro_nesting::orderedDescendantMembers(host_.getMacros(), macroId)) {
        auto nodeId = resolveMemberNodeId(uuid);
        if (nodeId.uid != 0)
            memberIds.push_back(nodeId);
    }
    return memberIds;
}

// A macro is "in" the selection when all its members are, so several macros can be selected together (the exact-match
// test below would call each of two selected macros unselected). The selection's other nodes do not matter.
bool MacroGroupController::isMacroInSelection(const juce::String& macroId) const {
    const auto ids = macroSelectionIds(macroId);
    return !ids.empty() &&
           std::all_of(ids.begin(), ids.end(), [this](auto id) { return host_.getSelection().contains(id); });
}

// Adds the macro's members, or takes exactly them out, leaving every other selected node as it was.
void MacroGroupController::toggleMacroInSelection(const juce::String& macroId) {
    const auto ids = macroSelectionIds(macroId);
    if (ids.empty())
        return;
    auto next = host_.getSelection().getSelected();
    if (isMacroInSelection(macroId)) {
        next.erase(std::remove_if(next.begin(), next.end(),
                                  [&ids](auto id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }),
                   next.end());
    } else {
        next = synth::ui::unionSelection(next, ids);
    }
    host_.applySelectionChange(next);
}

// True when the selection is exactly the set selectMacro(macroId) would make.
bool MacroGroupController::isMacroSelected(const juce::String& macroId) const {
    if (host_.getMacros().find(macroId) == nullptr)
        return false;
    const auto members = host_.getMacros().descendantMembers(macroId);
    if (members.empty() || host_.getSelection().size() != (int)members.size())
        return false;

    for (const auto& uuid : members) {
        auto nodeId = resolveMemberNodeId(uuid);
        if (nodeId.uid == 0 || !host_.getSelection().contains(nodeId))
            return false;
    }
    return true;
}

// The macros the selection is exactly now, for an undo or redo step to hand back to restoreSelectedMacro.
std::vector<juce::String> MacroGroupController::selectedMacroIds() const {
    std::vector<juce::String> ids;
    for (const auto& macro : host_.getMacros().getAll())
        if (isMacroSelected(macro.id))
            ids.push_back(macro.id);
    return ids;
}

juce::String MacroGroupController::soleSelectedMacroName() const {
    const synth::Macro* sole = nullptr;
    for (const auto& id : selectedMacroIds()) {
        const auto* macro = host_.getMacros().find(id);
        if (macro == nullptr || !macro->parentId.isEmpty())
            continue;
        if (sole != nullptr)
            return {};
        sole = macro;
    }
    return sole != nullptr ? sole->name : juce::String();
}

// A step that adds or removes a member (a port row, a join or leave) leaves the old selection short of or past the
// macro's new member set, so the macro would stop reading as selected. When it was selected before the step and no
// longer is, select it again over its new members: the outermost of `before`, as the keyboard picks it.
void MacroGroupController::restoreSelectedMacro(const std::vector<juce::String>& before) {
    const synth::Macro* pick = nullptr;
    for (const auto& id : before) {
        const auto* macro = host_.getMacros().find(id);
        if (macro == nullptr)
            continue;
        if (isMacroSelected(id))
            return;
        if (pick == nullptr || macro->parentId.isEmpty())
            pick = macro;
    }
    if (pick != nullptr)
        selectMacro(pick->id, false);
}

void MacroGroupController::applyMacroCollapsed(const juce::String& macroId, bool collapsed) {
    auto* m = host_.getMacros().find(macroId);
    if (m == nullptr || m->collapsed == collapsed)
        return;

    // The modules' pictures and the border as they stand now, for the fold that flies them into (or out of) the card.
    // A multi-macro toggle takes one snapshot for all of them and folds them together.
    const auto foldBefore = batchingFolds_ ? nullptr : snapshotFoldState();
    const auto unitKey = "m:" + macroId;
    const auto unitBefore = layoutUnitTopLeft(unitKey);
    auto retargetRecords = [this, &unitKey, &unitBefore] {
        if (const auto unitAfter = layoutUnitTopLeft(unitKey); unitBefore && unitAfter)
            retargetPushRecords(unitKey, *unitBefore, *unitAfter);
    };

    if (collapsed)
        m->bounds = foldedCardBounds(macroId); // seeded at what the border wraps, card-sized
    const auto preExpandOrigin = m->bounds.getTopLeft();
    m->collapsed = collapsed;
    CardGlideAnimator::Scope glide(host_.cardGlide()); // one glide for the whole expand/collapse
    const auto glideNeighbourBorders = beginNeighbourBorderGlide(macroId);
    host_.updateComponents();
    if (!collapsed) {
        const auto nudge = nudgeHullIntoCanvas(macroId);
        if (auto* live = host_.getMacros().find(macroId)) {
            live->hasExpandRecord = true;
            live->expandNudge = nudge;
            live->preExpandCardOrigin = preExpandOrigin;
        }
        retargetRecords(); // before makeRoomFor, whose own pushes are recorded against the open border
        // The folded card is where it sat before the border grew around it: the macros beside it are pushed away
        // from it, so one below the card goes down rather than up past the grown border.
        const auto* grown = host_.getMacros().find(macroId);
        const auto* card = getMacroCard(macroId);
        makeRoomFor("m:" + macroId,
                    card != nullptr ? card->getBounds() : (grown != nullptr ? grown->bounds : juce::Rectangle<int>()));
    } else {
        restoreCardAfterCollapse(macroId);
        // A folded macro with a face is bigger than the standard card the fold seeded: its neighbours make room.
        if (const auto* folded = host_.getMacros().find(macroId); folded != nullptr && folded->face.has_value())
            if (const auto* card = getMacroCard(macroId); card != nullptr && card->isShowingFace())
                makeRoomFor("m:" + macroId, foldedCardBounds(macroId));
        retargetRecords();
        if (auto* folded = host_.getMacros().find(macroId); folded != nullptr && batchingFolds_) {
            deferredReturns_.insert(deferredReturns_.end(), folded->displaced.begin(), folded->displaced.end());
            folded->displaced.clear(); // returned with the whole batch (returnDeferredNeighbours)
        } else {
            returnDisplacedNeighbours(macroId); // neighbours pushed aside when it opened come back if they still can
        }
    }
    foldChangedMacros(foldBefore); // every card is final; this only animates how they got there
    if (glideNeighbourBorders)
        glideNeighbourBorders();
}

// The open macros a fold pushes aside (or lets come back) slide their borders with their cards, so no frame draws a
// border at its new place around cards still gliding from the old one. The folding macro, its ancestors and its
// nested macros are left to the fold, which draws their borders itself. Reduce Motion and Off move them at once.
std::function<void()> MacroGroupController::beginNeighbourBorderGlide(const juce::String& macroId) {
    if (!borderGlideHook_ || synth::ui::prefersReducedMotion())
        return {};
    const auto& macros = host_.getMacros();
    std::set<juce::String> skip{macroId};
    for (const auto& id : macros.ancestorChain(macroId))
        skip.insert(id);
    for (const auto& macro : macros.getAll()) {
        const auto chain = macros.ancestorChain(macro.id);
        if (std::find(chain.begin(), chain.end(), macroId) != chain.end())
            skip.insert(macro.id);
    }
    return borderGlideHook_(skip);
}

// The card a collapse seeds: at the top-left of the direct non-port members and every nested macro's footprint (its
// border while open, its card while folded), sized to the standard card footprint. A macro whose only content is a
// nested child seeds its card where that child is drawn; one with nothing to wrap keeps its last place.
juce::Rectangle<int> MacroGroupController::foldedCardBounds(const juce::String& macroId) {
    const auto* m = host_.getMacros().find(macroId);
    if (m == nullptr)
        return {};
    const auto content = macroContentBounds(macroId);
    const auto origin = content.isEmpty() ? m->bounds.getTopLeft() : content.getTopLeft();
    return {origin.x, origin.y, synth::LayoutUtil::kSingleWidth, kMacroCardHeight};
}

// The canvas content is (0,0) to the canvas frame plus slack (it grows right/down only) and anything left of or above
// the origin is clipped and unclickable, while the hull grows outward by the fixed strip widths and an input port's
// widget overhangs the hull by LayoutUtil::kMacroPortOverhang. So a hull that would poke past the top-left (an expand,
// a new port, a member dropped in) translates everything that defines it, rigidly: every non-port member module
// (persisted the way a finished selection drag does, as node x/y) and the collapsed nested cards a drag of those
// members carries (their `bounds`). Always called inside the caller's undo record, so undo restores the old positions
// with the rest of the graph and macro state; a project that is merely opened never comes through here.
juce::Point<int> MacroGroupController::nudgeHullIntoCanvas(const juce::String& macroId) {
    const auto hull = macroHullBounds(macroId);
    const int dx = juce::jmax(0, synth::LayoutUtil::kMacroPortOverhang - hull.getX());
    const int dy = juce::jmax(0, -hull.getY());
    if (hull.isEmpty() || (dx == 0 && dy == 0))
        return {};

    moveUnitBy("m:" + macroId, {dx, dy});
    host_.updateComponents();
    return {dx, dy};
}

void MacroGroupController::setMacroCollapsed(const juce::String& macroId, bool collapsed) {
    auto& graph = host_.graph();
    auto doToggle = [this, macroId, collapsed] { applyMacroCollapsed(macroId, collapsed); };

    if (host_.undo())
        host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doToggle);
    else
        doToggle();

    host_.requestRepaint();
}

void MacroGroupController::renameMacro(const juce::String& macroId, const juce::String& newName) {
    auto& graph = host_.graph();
    auto doRename = [this, macroId, newName] {
        if (auto* m = host_.getMacros().find(macroId))
            m->name = newName;
    };

    // An installed hook owns the whole transaction (so a linked track's rename joins this
    // one); anything else falls through to the plain graph+macro step this has always pushed.
    if (!(recordMacroRenameHook && recordMacroRenameHook(macroId, newName, doRename))) {
        if (host_.undo())
            host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doRename);
        else
            doRename();
    }

    host_.syncMacroCards();
    host_.requestRepaint();
}

void MacroGroupController::setMacroColour(const juce::String& macroId, juce::Colour colour) {
    auto& graph = host_.graph();
    auto doRecolour = [this, macroId, colour] {
        if (auto* m = host_.getMacros().find(macroId))
            m->colour = colour;
    };

    if (!(recordMacroColourHook && recordMacroColourHook(macroId, colour, doRecolour))) {
        if (host_.undo())
            host_.undo()->recordGraphAndMacroChange(graph, host_.getMacros(), doRecolour);
        else
            doRecolour();
    }

    host_.syncMacroCards();
    host_.requestRepaint();
}

void MacroGroupController::showMacroColour(const juce::String& macroId, juce::Colour colour) {
    auto* m = host_.getMacros().find(macroId);
    if (m == nullptr)
        return;
    m->colour = colour;
    if (makeMacroColourMirror)
        if (const auto mirror = makeMacroColourMirror(macroId))
            mirror(colour);
    host_.syncMacroCards();
    host_.requestRepaint();
}

MacroGroupController::MacroGroupController(GraphCanvasHost& host)
    : host_(host) {}
MacroGroupController::~MacroGroupController() = default;

void MacroGroupController::bindColourGlide(juce::Component& owner, AppUndoManager* undo,
                                           std::function<void()> onDirty) {
    if (colourGlide_ == nullptr)
        colourGlide_ = std::make_unique<synth::ui::MacroColourGlide>(owner, undo, std::move(onDirty));
}

juce::Colour MacroGroupController::drawnMacroColour(const juce::String& macroId, juce::Colour resting) const {
    return colourGlide_ != nullptr ? colourGlide_->macroColour(macroId, resting) : resting;
}

juce::Colour MacroGroupController::drawnPortColour(const juce::String& macroId, const juce::String& portUuid,
                                                   juce::Colour resting) const {
    return colourGlide_ != nullptr ? colourGlide_->portColour(macroId, portUuid, resting) : resting;
}

void MacroGroupController::refreshCardColours() {
    ++cardColourRefreshes_;
    host_.syncMacroCards();
    for (auto* card : host_.macroCards())
        card->repaint();
    host_.requestRepaint();
    if (onMacroColourShown)
        onMacroColourShown();
}

namespace {
// Every module a macro's card lists: its transitive members in stable order, minus port nodes.
std::vector<juce::String> previewableMembers(const synth::MacroSet& macros, const juce::String& macroId) {
    std::vector<juce::String> out;
    for (const auto& uuid : macro_nesting::orderedDescendantMembers(macros, macroId)) {
        const auto* owner = macros.findByMember(uuid);
        if (owner == nullptr || !owner->memberIsPort(uuid))
            out.push_back(uuid);
    }
    return out;
}
} // namespace

// A card previews what opening it shows: its own modules (a member that fronts one of its ports is a boundary jack, not
// a module, and is skipped), then each macro nested directly in it as ONE box at its footprint.
std::vector<MacroGroupController::MacroMemberPreview>
MacroGroupController::macroMemberPreviews(const juce::String& macroId) const {
    std::vector<MacroMemberPreview> result;
    const auto& macros = host_.getMacros();
    const auto* macro = macros.find(macroId);
    if (macro == nullptr)
        return result;
    auto& graph = host_.graph();
    for (const auto& uuid : macro->members) {
        if (macro->memberIsPort(uuid))
            continue;
        auto nodeId = resolveMemberNodeId(uuid);
        if (nodeId.uid == 0)
            continue;

        ModuleComponent* comp = nullptr;
        for (auto* c : host_.modules()) {
            if (c != nullptr && c->getNodeId() == nodeId) {
                comp = c;
                break;
            }
        }
        if (comp == nullptr)
            continue;

        MacroMemberPreview preview;
        preview.bounds = comp->getBounds();
        preview.nodeUid = nodeId.uid;
        preview.comp = comp;
        preview.category = categoryForNode(graph.getNodeForId(nodeId));
        result.push_back(preview);
    }
    for (const auto& childId : macros.childrenOf(macroId)) {
        const auto* child = macros.find(childId);
        const auto footprint = macroFootprint(childId);
        if (child == nullptr || footprint.isEmpty())
            continue;
        MacroMemberPreview preview;
        preview.bounds = footprint;
        preview.macroId = childId;
        preview.colour = child->colour;
        result.push_back(preview);
    }
    return result;
}

juce::StringArray MacroGroupController::macroMemberNames(const juce::String& macroId) const {
    juce::StringArray names;
    auto& graph = host_.graph();
    // Every module the card stands for, nested ones included (the card's tooltip), ports left out.
    for (const auto& uuid : previewableMembers(host_.getMacros(), macroId)) {
        auto nodeId = resolveMemberNodeId(uuid);
        if (nodeId.uid == 0)
            continue;
        auto* node = graph.getNodeForId(nodeId);
        names.add(host_.getModuleTitle(nodeId, node != nullptr ? node->getProcessor() : nullptr));
    }
    return names;
}
