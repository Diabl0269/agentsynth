// GraphEditorSelection.cpp
//
// Selection model (collectModuleBoxes/applySelectionChange/selectModule/etc.), marquee
// selection, and selection group-drag. GraphEditor is declared in GraphEditor.h; sibling
// GraphEditor*.cpp files in this directory hold the rest of the class.

#include "AI/AIStateMapper/GraphRebuildBatch.h"
#include "AudioEngine/AudioEngine.h"
#include "GraphEditor.h"
#include "GraphEditorInternal.h" // GraphEditor::HealSplice's full definition (captureHealSplices)
#include "UI/Graph/CardStack.h"

#include "CanvasAccessibilityClip.h"
#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScrollDriver.h"
#include "UI/Graph/MacroGroupController/MacroNesting.h"
#include "UI/Graph/MacroGroupController/MacroPortMotion.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleStepOrder.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

#include <algorithm>
#include <optional>

// ---------------------------------------------------------------------------------------
// Selection
// ---------------------------------------------------------------------------------------
//
// Gesture contract, chosen so the existing drag-to-pan muscle memory is untouched:
//   plain drag on empty canvas          -> pan (unchanged)
//   Cmd (Ctrl off the Mac) + drag       -> marquee select, replacing the selection
//   Cmd + Shift + drag                  -> marquee select, adding to the selection
//   click a module                      -> select just it
//   Shift/Cmd + click a module          -> toggle it in the selection
//   drag any selected module            -> moves the whole selection together
//   Escape / click empty canvas         -> clear
//   Delete / Backspace                  -> delete the selection

// Bounding boxes of every rendered module, for marquee hit-testing and group collision.
std::vector<synth::LayoutUtil::Box> GraphEditor::collectModuleBoxes(bool selectedOnly, bool excludeSelected) const {
    std::vector<synth::LayoutUtil::Box> boxes;
    for (auto* comp : const_cast<GraphContentComponent&>(content).getModules()) {
        // A hidden member of a collapsed macro is not "on the canvas" as far as marquee
        // hit-testing or group-drag collision are concerned — the visible collapsed card stands
        // in for it (see syncMacroCards).
        if (comp == nullptr || comp->getModule() == nullptr || !comp->isVisible())
            continue;
        const bool isSel = selection.contains(comp->getNodeId());
        if (selectedOnly && !isSel)
            continue;
        if (excludeSelected && isSel)
            continue;
        boxes.push_back({comp->getNodeId(), comp->getBounds()});
    }
    return boxes;
}

// Repaints only the module components whose selected state actually changed. Selection
// changes must never trigger a full-canvas repaint storm during a marquee drag.
void GraphEditor::applySelectionChange(const std::vector<juce::AudioProcessorGraph::NodeID>& newSelection) {
    std::set<juce::AudioProcessorGraph::NodeID> before;
    for (auto id : selection.getSelected())
        before.insert(id);

    selection.setSelection(newSelection);

    std::set<juce::AudioProcessorGraph::NodeID> after;
    for (auto id : selection.getSelected())
        after.insert(id);

    if (before == after)
        return;

    // Repaint ONLY the cards that changed state. ModuleComponent is setBufferedToImage(true), so a
    // blanket repaint of every card would re-rasterize the whole canvas on each marquee frame.
    for (auto* comp : content.getModules()) {
        if (comp == nullptr)
            continue;
        const auto id = comp->getNodeId();
        if ((before.count(id) > 0) != (after.count(id) > 0))
            comp->repaint();
    }
    // A card that just became selected, by mouse or keys, comes on top.
    synth::ui::raiseCards(content, [&before, &after](const juce::Component& c) {
        const auto* card = dynamic_cast<const ModuleComponent*>(&c);
        return card != nullptr && before.count(card->getNodeId()) == 0 && after.count(card->getNodeId()) > 0;
    });
    // A folded macro's card shows whether its members are selected; there are few of them and they are not buffered.
    for (auto* card : content.getMacroCards())
        if (card != nullptr)
            card->repaint();
}

// Selects a single module. When additive, toggles it instead and leaves the rest alone.
void GraphEditor::selectModule(juce::AudioProcessorGraph::NodeID nodeId, bool additive) {
    if (nodeId.uid == 0)
        return;

    auto next = selection.getSelected();
    if (additive) {
        if (selection.contains(nodeId))
            next.erase(std::remove(next.begin(), next.end(), nodeId), next.end());
        else
            next.push_back(nodeId);
    } else {
        next = {nodeId};
    }
    applySelectionChange(next);
}

void GraphEditor::setSelectedNodes(const std::vector<juce::AudioProcessorGraph::NodeID>& ids) {
    applySelectionChange(ids);
}

void GraphEditor::clearSelection() { applySelectionChange({}); }

void GraphEditor::selectAllModules() {
    std::vector<juce::AudioProcessorGraph::NodeID> all;
    for (auto* comp : content.getModules()) {
        if (comp != nullptr && comp->getModule() != nullptr)
            all.push_back(comp->getNodeId());
    }
    applySelectionChange(all);
}

// Steps the selection to the next/previous module (see ModuleStepOrder.h for the order). Only
// visible cards count: a collapsed macro hides its members, and stepping onto one the user cannot
// see would select something invisible. The view pans only when the target is not already fully
// on screen, so stepping through a patch that fits does not make the canvas jump.
bool GraphEditor::selectAdjacentModule(int direction) {
    std::vector<synth::ui::StepModule> modules;
    for (auto* comp : content.getModules()) {
        if (comp != nullptr && comp->getModule() != nullptr && comp->isVisible())
            modules.push_back({comp->getNodeId(), comp->getBounds().toFloat()});
    }

    const auto target = synth::ui::adjacentModule(modules, selection.getSelected(), direction);
    if (target.uid == 0)
        return false;

    selectModule(target, /*additive=*/false);
    for (const auto& m : modules) {
        if (m.id == target && !getVisibleCanvasRect().contains(m.bounds))
            flyViewTo(m.bounds.getCentre());
    }
    return true;
}

// Drops selected ids whose nodes no longer exist. Called after any graph mutation that can
// remove nodes (delete, undo/redo, preset load) — a stale id would otherwise be handed to
// snippet extraction or a group drag.
void GraphEditor::pruneSelection() {
    if (selection.isEmpty())
        return;

    std::vector<juce::AudioProcessorGraph::NodeID> alive;
    for (auto* node : audioEngine.getGraph().getNodes())
        alive.push_back(node->nodeID);

    if (selection.retainOnly(alive))
        repaintCanvas();
}

// Snapshots the cards of `ids` for the exit animation (CardGlideAnimatorGhosts.cpp); call it inside an open glide
// Scope, before the removal. The model change itself stays immediate. The macro jacks the removal may leave unused
// (a neighbour, or on a modulation chain next door) are pictured too: one that survives leaves no ghost.
void GraphEditor::noteCardExits(const std::vector<juce::AudioProcessorGraph::NodeID>& ids) {
    cardGlide_.noteMacroBorders(); // an open macro this removes outright shrinks its border away with its cards
    auto leaving = ids;
    for (auto neighbour : macroController_.macroPortDeletionNeighbors(ids)) {
        if (macroController_.nodeIsMacroPort(neighbour))
            leaving.push_back(neighbour);
        for (auto port : modulationChainPorts(neighbour)) // empty unless the neighbour is an attenuverter
            leaving.push_back(port);
    }
    for (auto id : leaving)
        if (auto* card = moduleComponentFor(id))
            cardGlide_.noteExit(card, id.uid);
}

// The removal itself, with no undo record of its own: deleteSelection() wraps it in one, and so does a bigger gesture
// that removes nodes along with something else (MainComponent::deleteTrack, which also takes the timeline row and the
// macro). `healChain` splices the survivors around a removed run ("Reconnect the chain"); `narrowDetach` unbinds and
// drops only these nodes' cards (detachModuleComponentsFor, so the mixer rebuilds just the columns bound to them)
// instead of every card. `closeHoles` false leaves the cards after a removed card where they are (the Poly pill takes
// its Poly MIDI card out of a macro it was slotted into without moving anything, so nothing may slide into its place).
void GraphEditor::removeNodesNow(const std::vector<juce::AudioProcessorGraph::NodeID>& ids, bool healChain,
                                 bool narrowDetach, bool closeHoles) {
    auto& graph = audioEngine.getGraph();
    // One render-sequence rebuild for the whole delete, its heals and port sweeps: a sync rebuild per removed node made
    // deleting a track or a macro cost (nodes x graph size).
    const synth::GraphRebuildScope rebuildScope{graph};
    noteCardExits(ids); // a no-op outside a CardGlideAnimator::Scope, and for a card already pictured
    modMatrix.clearRows();
    const auto portNeighbors = macroController_.macroPortDeletionNeighbors(ids); // Capture BEFORE removal
    // Capture BEFORE removal too -- walking off each deleted node's own connections to
    // find its surviving neighbours (and healing a whole run of them in one pass) needs the
    // graph as it stood before any of `ids` was removed.
    const auto healSplices = healChain ? captureHealSplices(ids) : std::vector<HealSplice>{};
    // Also before removal: where each card stood in an open macro (its hole closes) and what it had pushed aside
    // (the neighbours come home).
    auto reflow = macroController_.captureDeleteReflow(ids);
    if (!closeHoles)
        reflow.slots.clear();
    // The macros that lose a member (a port included) shrink, so neighbours pushed aside when they grew may return.
    std::set<juce::String> shrunkMacros;
    for (auto id : ids)
        if (const auto* owner = macroController_.macroForNode(id))
            shrunkMacros.insert(owner->id);
    // graph.removeNode() below can free each node's processor at once (at the latest when the
    // scope's one rebuild drops the old render sequence), like a graph-replacing restore -- but nothing here reaches
    // MixerPanelComponent::rebuild() until the NEXT unrelated graph edit (this path's own
    // reconcileTimelineBindingsOnly(), installed on onGraphStructureChanged, deliberately does
    // not rebuild the mixer -- see its own comment). A mixer column bound to one of these
    // NodeIDs (fader/pan/EQ thumbnail/send rows) would sit on a dangling pointer until that
    // eventual rebuild destroys it and dereferences it. Reuse the exact seam every
    // graph-replacing restore already unbinds through, same as MixerInsertList::
    // onBeforeNodeRemoved does for a single mixer-row removal -- unbind BEFORE freeing, not
    // after.
    if (narrowDetach)
        detachModuleComponentsFor(ids);
    else {
        fireBeforeDetachAllModuleComponents();
        // The cards stay until updateComponents() below, which is after the processors are freed: a card body that
        // listens to a parameter (the compressor's threshold control) would remove that listener from freed memory.
        for (auto* card : content.getModules())
            if (std::find(ids.begin(), ids.end(), card->getNodeId()) != ids.end())
                card->detachFromProcessor();
    }
    for (auto id : ids)
        graph.removeNode(id, juce::AudioProcessorGraph::UpdateKind::none);
    // Heal BEFORE the macro-port sweeps below, so a macro port a heal just gave a fresh
    // cable to is no longer orphaned by the time they run.
    healDeletedChain(healSplices);
    // The bounded one-extra-hop-through-an-attenuverter case runs on the same
    // pre-captured neighbour list, alongside (order doesn't matter — they touch disjoint node
    // kinds) the plain direct-neighbour sweep below.
    for (auto n : portNeighbors)
        macroController_.autoDeleteOrphanedAttenuverter(n);
    for (auto n : portNeighbors)
        macroController_.autoDeleteOrphanedMacroPort(n);
    selection.clear();
    updateComponents();
    macroController_.applyDeleteReflow(reflow);
    for (const auto& macroId : shrunkMacros)
        macroController_.returnDisplacedNeighbours(macroId, /*keepBlocked=*/true);
}

// Removes every selected module as ONE undoable change, so Cmd+Z restores the whole group.
// Also GraphCanvasHost::deleteSelection() — MacroGroupController's deleteMacroAndMembers/
// removeMacroPort select the nodes to remove, then call this through the host.
void GraphEditor::deleteSelection() {
    auto ids = selection.getSelected();
    removeUndeletableOutputNodes(ids); // Audio Output never; Master while the mixer has channels
    if (ids.empty())
        return;

    auto& graph = audioEngine.getGraph();

    // One transaction for the whole group: Cmd+Z must bring back every module at once, not peel
    // them back one at a time. Deleting a collapsed macro card's members (see
    // deleteMacroAndMembers) flows through here too, so the macro half of the change has to be
    // captured in the SAME undo step as the graph half — recordGraphAndMacroChange, not
    // recordStructuralChange. updateComponents() prunes `macros` against whatever survives. This batch can also strand
    // a DIFFERENT macro port that isn't itself being deleted (an ordinary member was that port's only remaining
    // connection) — macroPortDeletionNeighbors() captures the candidates before removal, then
    // autoDeleteOrphanedMacroPort sweeps them after.
    auto doDelete = [this, ids] { removeNodesNow(ids, /*healChain=*/true, /*narrowDetach=*/false); };

    const auto cablesBefore = snapshotCablesForRetract();
    const auto hullsBefore = snapshotPaintedHulls();
    const auto macroCountBefore = macros.getAll().size();
    const auto jacksBefore = macro_port_motion::jackCount(macros);
    {
        CardGlideAnimator::Scope glideScope(cardGlide_); // each card shrinks away, see noteCardExits
        noteCardExits(ids);
        if (undoManager)
            undoManager->recordGraphAndMacroChange(graph, macros, doDelete);
        else
            doDelete();
    }

    // A delete that removed a macro or a jack takes its cables with it: they pull back into their sources first and
    // then the card shrinks away, rather than blinking out. Otherwise only the neighbours a delete healed run together
    // into one cable, before the card shrinks (docs/layout/animation.md "Cables after their card"; the Scope above
    // armed it).
    if (macros.getAll().size() < macroCountBefore || macro_port_motion::jackCount(macros) < jacksBefore)
        retractCablesGoneSince(cablesBefore);
    else
        morphCablesSince(cablesBefore);
    glideHullsFrom(hullsBefore); // the border closes with the cards that left, on their timeline
    repaint();
}

// ---- Marquee ----

namespace {
// A press on an open macro's empty space (not its chip) that never became a box: endMarquee toggles that macro.
juce::String clickedHull(const MacroGroupController& controller, juce::Point<int> anchor) {
    return controller.macroChipAt(anchor).isEmpty() ? controller.macroHullAt(anchor) : juce::String();
}
bool isClickSized(juce::Rectangle<int> band) { return band.getWidth() < 4 && band.getHeight() < 4; }
} // namespace

void GraphEditor::beginMarquee(juce::Point<int> canvasAnchor, bool additive) {
    marqueeActive = true;
    marqueeAdditive = additive;
    marqueeAnchor = canvasAnchor;
    marqueeRect = juce::Rectangle<int>(canvasAnchor, canvasAnchor);
    // Kept for a non-additive press too: a Cmd-click on an open macro's empty space restores it in endMarquee.
    marqueeBaseSelection = selection.getSelected();

    // A non-additive marquee starts from nothing, so dragging over no module deselects. Inside an open macro the
    // press may still be a click that adds the macro, so the selection is only replaced once the box is drawn.
    if (!additive && clickedHull(macroController_, canvasAnchor).isEmpty())
        applySelectionChange({});
    edgeScroll_->beginCanvasDrag(); // held at the edge of the view, the canvas scrolls and the box grows with it
}

void GraphEditor::updateMarquee(juce::Point<int> canvasCurrent) {
    if (!marqueeActive)
        return;

    marqueeRect = synth::ui::marqueeRectFrom(marqueeAnchor, canvasCurrent);
    auto hits = synth::ui::hitTestMarquee(marqueeRect, collectModuleBoxes(false, false));
    // A folded macro's members are hidden, so its card stands in for them: sweeping the card selects the macro.
    for (auto* card : content.getMacroCards())
        if (card != nullptr && card->isVisible() && marqueeRect.intersects(card->getBounds())) {
            const auto ids = macroController_.macroSelectionIds(card->getMacroId());
            hits.insert(hits.end(), ids.begin(), ids.end());
        }
    applySelectionChange(marqueeAdditive ? synth::ui::unionSelection(marqueeBaseSelection, hits) : hits);

    repaintCanvas();
}

void GraphEditor::endMarquee() {
    if (!marqueeActive)
        return;
    // Cmd-click (no box) on an open macro's empty space adds that macro to the selection or takes it out, as
    // Cmd-click on its name chip does.
    if (const auto hullId = clickedHull(macroController_, marqueeAnchor);
        hullId.isNotEmpty() && isClickSized(marqueeRect)) {
        applySelectionChange(marqueeBaseSelection);
        macroController_.toggleMacroInSelection(hullId);
    }
    edgeScroll_->end();
    marqueeActive = false;
    marqueeAdditive = false;
    marqueeRect = {};
    marqueeBaseSelection.clear();
    repaintCanvas();
}

// ---- Group drag ----

namespace {
using DragStarts = std::vector<std::pair<juce::AudioProcessorGraph::NodeID, juce::Point<int>>>;

// Uuids of the nodes a selection drag is moving; empty when no macro is folded, since only a folded
// macro's card can be carried (macro_nesting::collapsedMacrosCarriedBy), so a patch without one pays nothing.
std::set<juce::String> movedUuidsForCarry(const synth::MacroSet& macros, const MacroGroupController& controller,
                                          const DragStarts& starts) {
    std::set<juce::String> uuids;
    const auto& all = macros.getAll();
    if (std::none_of(all.begin(), all.end(), [](const synth::Macro& m) { return m.collapsed; }))
        return uuids;
    for (const auto& [nodeId, startPos] : starts) {
        juce::ignoreUnused(startPos);
        if (auto uuid = controller.nodeUuidFor(nodeId); uuid.isNotEmpty())
            uuids.insert(uuid);
    }
    return uuids;
}

// A folded macro carried by the drag (riding inside a moving container, or selected beside the unit
// being dragged) is drawn as its own card component, which the member drag does not move. Mid-drag
// (`commit` false) its live card follows at bounds + delta — `bounds` is untouched until the drop, so
// it is still the start position — except the card under the pointer, which follows the pointer
// itself; on the drop (`commit` true) `bounds` itself shifts, so the macro does not reappear in its
// old place when its parent expands, and the card lands on it.
void shiftCarriedMacroCards(synth::MacroSet& macros, juce::OwnedArray<MacroCardComponent>& cards,
                            const std::set<juce::String>& movedUuids, juce::Point<int> delta, bool commit) {
    if (movedUuids.empty())
        return;
    for (const auto& id : macro_nesting::collapsedMacrosCarriedBy(macros, movedUuids)) {
        auto* macro = macros.find(id);
        if (commit)
            macro->bounds.setPosition(macro->bounds.getPosition() + delta);
        const auto cardPos = commit ? macro->bounds.getPosition() : macro->bounds.getPosition() + delta;
        for (auto* card : cards)
            if (card != nullptr && card->getMacroId() == id && (commit || !card->isBodyDragActive()))
                card->setTopLeftPosition(cardPos);
    }
}

// What a group drop resolves as one rigid body: the visible cards it moves and the folded cards it carries. A folded
// macro's hidden members sit at their pre-fold positions, so they never count (their card stands in for them).
juce::Rectangle<int> visibleGroupBounds(const std::vector<ModuleComponent*>& members,
                                        juce::OwnedArray<MacroCardComponent>& cards,
                                        const std::vector<juce::String>& carried) {
    juce::Rectangle<int> bounds;
    const auto add = [&bounds](juce::Rectangle<int> r) { bounds = bounds.isEmpty() ? r : bounds.getUnion(r); };
    for (auto* comp : members)
        if (comp->isVisible())
            add(comp->getBounds());
    for (auto* card : cards)
        if (card != nullptr && card->isVisible() &&
            std::find(carried.begin(), carried.end(), card->getMacroId()) != carried.end())
            add(card->getBounds());
    return bounds;
}

std::vector<ModuleComponent*> selectionDragMembers(const DragStarts& starts,
                                                   juce::OwnedArray<ModuleComponent>& modules) {
    std::vector<ModuleComponent*> members;
    for (const auto& [nodeId, startPos] : starts) {
        juce::ignoreUnused(startPos);
        for (auto* comp : modules)
            if (comp != nullptr && comp->getNodeId() == nodeId) {
                members.push_back(comp);
                break;
            }
    }
    return members;
}

std::vector<juce::AudioProcessorGraph::NodeID> movingNodeIds(const DragStarts& starts) {
    std::vector<juce::AudioProcessorGraph::NodeID> ids;
    for (const auto& [nodeId, startPos] : starts) {
        juce::ignoreUnused(startPos);
        ids.push_back(nodeId);
    }
    return ids;
}

// The one placement a group drop applies (finalizeSelectionDrag) and its landing ghost shows (refreshGroupGhost): the
// group's visible bounding box snapped and moved to the nearest free slot as one rigid body, colliding only with what
// it does not move. A macro dragged by its chip, or a group, onto an open macro lands inside it (it joins or nests
// there on drop), so that border is not an obstacle. Returns the offset from where the cards are now.
std::optional<juce::Point<int>> groupLandingOffset(juce::Rectangle<int> groupBounds, const DragStarts& starts,
                                                   const MacroGroupController& ctl) {
    if (groupBounds.isEmpty())
        return std::nullopt;
    const auto& joinTarget = ctl.macroNestCandidate().isNotEmpty() ? ctl.macroNestCandidate() : ctl.groupDropTarget();
    const auto clear = synth::LayoutUtil::findFreeSlot(
        synth::LayoutUtil::snap(groupBounds.getTopLeft()), groupBounds.getWidth(), groupBounds.getHeight(),
        ctl.placementBlockers(movingNodeIds(starts), joinTarget), juce::AudioProcessorGraph::NodeID{});
    return clear - groupBounds.getTopLeft();
}

// The one placement a lone folded macro card's drop applies (finalizeMacroCardDrag) and its ghost shows: the card's
// rect alone through findFreeSlot, its hidden members excluded; over an open macro it lands inside that border.
juce::Point<int> foldedCardLanding(const synth::Macro& m, juce::Point<int> cardTopLeft, const DragStarts& starts,
                                   const MacroGroupController& ctl) {
    const auto cardSize = ctl.macroCableAnchorBounds(m);
    return synth::LayoutUtil::findFreeSlot(
        synth::LayoutUtil::snap(cardTopLeft), cardSize.getWidth(), cardSize.getHeight(),
        ctl.placementBlockers(movingNodeIds(starts), ctl.macroNestCandidate()), juce::AudioProcessorGraph::NodeID{});
}

// The landing ghost of a group drag: every visible card it moves and every folded card it carries, at the rect the
// drop would give it if released now. It goes through the same placement the drop calls (groupLandingOffset, or
// foldedCardLanding for a lone folded card), so preview and drop cannot disagree. `foldedCardId` names the folded card
// being dragged by its body, when that is the gesture.
void refreshGroupGhost(bool active, const DragStarts& starts, const juce::String& foldedCardId, synth::MacroSet& macros,
                       const MacroGroupController& ctl, juce::OwnedArray<ModuleComponent>& modules,
                       juce::OwnedArray<MacroCardComponent>& cards, GraphDragDropController& dragDrop) {
    std::vector<juce::Rectangle<int>> ghosts;
    if (active) {
        const auto* m = foldedCardId.isNotEmpty() ? macros.find(foldedCardId) : nullptr;
        if (m != nullptr && ctl.isMacroSelected(foldedCardId)) {
            for (auto* card : cards)
                if (card != nullptr && card->getMacroId() == foldedCardId)
                    ghosts.push_back(
                        card->getBounds().withPosition(foldedCardLanding(*m, card->getPosition(), starts, ctl)));
        } else {
            const auto members = selectionDragMembers(starts, modules);
            const auto carried =
                macro_nesting::collapsedMacrosCarriedBy(macros, movedUuidsForCarry(macros, ctl, starts));
            const auto bounds = visibleGroupBounds(members, cards, carried);
            if (const auto offset = groupLandingOffset(bounds, starts, ctl)) {
                for (auto* comp : members)
                    if (comp->isVisible())
                        ghosts.push_back(comp->getBounds() + *offset);
                for (auto* card : cards)
                    if (card != nullptr && card->isVisible() &&
                        std::find(carried.begin(), carried.end(), card->getMacroId()) != carried.end())
                        ghosts.push_back(card->getBounds() + *offset);
            }
        }
    }
    dragDrop.setGroupGhosts(std::move(ghosts));
}
} // namespace

void GraphEditor::beginSelectionDrag(juce::AudioProcessorGraph::NodeID initiator) {
    selectionDragStartPositions.clear();
    for (auto* comp : content.getModules()) {
        // Dock cards (Master / Rec Tap / Audio Output) never travel with a selection: they stay put.
        if (comp != nullptr && selection.contains(comp->getNodeId()) && !isOutputDockNode(comp->getNodeId()))
            selectionDragStartPositions.emplace_back(comp->getNodeId(), comp->getPosition());
    }
    selectionDragActive = selectionDragStartPositions.size() > 1 && !isOutputDockNode(initiator);
    if (selectionDragActive) {
        std::vector<juce::AudioProcessorGraph::NodeID> moving;
        for (const auto& [nodeId, startPos] : selectionDragStartPositions)
            moving.push_back(nodeId);
        macroController_.beginGroupDrag(moving); // a macro's own card or chip drag ends it again (beginMacroUnitDrag)
    } else {
        macroController_.endGroupDrag();
    }
    beginCanvasEdgeDrag();
}

void GraphEditor::dragSelectionBy(juce::Point<int> delta, ModuleComponent* initiator) {
    if (!selectionDragActive)
        return;

    // Place each follower from ITS OWN recorded origin. Applying per-frame deltas incrementally
    // would accumulate rounding error at non-1.0 zoom and shear the group apart.
    for (auto& [nodeId, startPos] : selectionDragStartPositions) {
        for (auto* comp : content.getModules()) {
            if (comp == nullptr || comp == initiator || comp->getNodeId() != nodeId)
                continue;
            comp->setTopLeftPosition(startPos + delta);
            break;
        }
    }
    shiftCarriedMacroCards(macros, content.getMacroCards(),
                           movedUuidsForCarry(macros, macroController_, selectionDragStartPositions), delta, false);
    // The grabbed card's centre aims a module-led group drop, as a single module's centre aims its drag. A card or
    // chip drag aims from its own call site; a keyboard nudge (no initiator) never aims, so it changes no membership.
    if (initiator != nullptr)
        macroController_.updateGroupDropCandidate(initiator->getBounds().getCentre());
    refreshGroupGhost(selectionDragActive, selectionDragStartPositions, {}, macros, macroController_,
                      content.getModules(), content.getMacroCards(), dragDropController_);
}

void GraphEditor::finalizeSelectionDrag() {
    edgeScroll_->end();
    // Every exit path: a drop can both grow and shrink the canvas frame.
    const juce::ScopeGuard frameRefresh{[this] { refreshCanvasFrame(CanvasFrame::Mode::Animate); }};
    if (!selectionDragActive) {
        selectionDragStartPositions.clear();
        dragDropController_.setGroupGhosts({});
        macroController_.endGroupDrag();
        return;
    }
    const auto hullsBefore = snapshotPaintedHulls(); // the borders held during the drag glide to their new bounds
    slidePatchForEdgeDrop(); // a drag held at the canvas origin: the rest of the patch makes room

    // Resolve the group as a single rigid body: snap and de-overlap its bounding box, then apply
    // that one offset to every member. Running finalizeModuleDrag() per module would let members
    // spiral away from each other and destroy the layout the user arranged.
    const auto members = selectionDragMembers(selectionDragStartPositions, content.getModules());
    const auto carriedUuids = movedUuidsForCarry(macros, macroController_, selectionDragStartPositions);
    const auto groupBounds = visibleGroupBounds(members, content.getMacroCards(),
                                                macro_nesting::collapsedMacrosCarriedBy(macros, carriedUuids));

    if (!members.empty() && !groupBounds.isEmpty()) {
        const auto offset =
            groupLandingOffset(groupBounds, selectionDragStartPositions, macroController_).value_or(juce::Point<int>());
        for (auto* comp : members) {
            comp->setTopLeftPosition(comp->getPosition() + offset);
            updateModulePosition(comp);
        }

        // Every member moved by the same drag delta + snap offset; carried nested cards take exactly that.
        for (const auto& [nodeId, startPos] : selectionDragStartPositions)
            if (members.front()->getNodeId() == nodeId) {
                shiftCarriedMacroCards(macros, content.getMacroCards(), carriedUuids,
                                       members.front()->getPosition() - startPos, true);
                break;
            }
    }

    // A WHOLE-macro selection (selectMacro() — chip drag, or Cmd/Shift-selecting a macro's every
    // member) moves the hull by the same uniform delta+offset every port widget above just moved
    // by, so it stays consistent for free (macroHullBounds' docs/macros/ports.md#how-a-port-is-drawn doc). A PARTIAL
    // selection — a marquee that happens to catch one port widget plus an unrelated module, without the macro's other
    // members — has no such guarantee: the hull (built from non-port members, selected or not) may not have moved by
    // that same delta, desyncing the port from its dock. Re-deriving here (idempotent — a no-op for the whole-macro
    // case, which already agrees) is the guard for that gap.
    // Dropped over an open macro the group joins it (modules) and nests in it (macros); dropped outside the border
    // its macro had at press, it leaves. Inside the caller's undo record, like a single drag's membership change.
    macroController_.applyGroupDrop();
    glideHullsFrom(hullsBefore);

    macroController_.dockMacroPortWidgets();

    // A group drag can carry the whole selection outside the visible rect in one gesture.
    detail::applyCanvasAccessibilityClip(content.getModules(), content.getMacroCards(), getVisibleCanvasRect());

    selectionDragActive = false;
    selectionDragStartPositions.clear();
    dragDropController_.setGroupGhosts({});
    reflowOutputDock(); // the group may now be the rightmost thing on the canvas
    repaintCanvas();
}

// Discards the recorded drag origins without re-resolving any position — for a press that
// never moved (positions loaded from a preset are not necessarily grid-aligned, so a
// finalize on a zero-delta drag would visibly nudge the group).
void GraphEditor::cancelSelectionDrag() {
    edgeScroll_->end();
    edgeDrag_.reset();
    selectionDragActive = false;
    selectionDragStartPositions.clear();
    dragDropController_.setGroupGhosts({});
    macroController_.endGroupDrag();
    // A drag that came back to where it started grew the frame on the way: fit it again.
    refreshCanvasFrame(CanvasFrame::Mode::Animate);
}

// Cancels a live drag when the component that armed it (ModuleComponent or
// MacroCardComponent) is destroyed/detached mid-gesture (see docs/layout/selection.md).
//
// ---- Live-drag cancellation on component destruction/detach ----------------------------------
//
// ModuleComponent::mouseDown arms selectionDragActive/dragPreviewActive itself and clears them only
// from its own mouseUp (ModuleComponentInteraction.cpp); MacroCardComponent::mouseDown arms
// selectionDragActive the same way via beginMacroCardDrag. Both rely on a real mouseUp that JUCE
// never delivers to a component already destroyed. An async graph rebuild landing mid-gesture (an
// AI patch apply's detachAllModuleComponents(), or the dragged node/macro itself vanishing via undo
// or a doc removal, which updateComponents()/syncMacroCards() then prune) can destroy that component
// with no mouseUp ever coming, leaving the drag-preview ghost and/or selection-drag bookkeeping
// stuck armed forever. Call sites cancel this unconditionally when EVERY component is going
// (detachAllModuleComponents), or only when the specific component being removed is the drag's own
// initiator (updateComponents' dragPreviewSelfId check, syncMacroCards' isBodyDragActive() check) —
// a non-initiating group member vanishing on its own is harmless: the initiator survives, its real
// mouseUp is still coming, and finalizeSelectionDrag's lookup simply skips a stale id it can't find.
// See docs/layout/selection.md.
void GraphEditor::cancelLiveDragGestures() {
    edgeScroll_->end();
    if (selectionDragActive)
        cancelSelectionDrag();
    if (dragDropController_.isDragPreviewActive())
        dragDropController_.endDragPreview();
    // A component destroyed mid-Cmd/Ctrl-drag would otherwise leave the candidate hull
    // highlighted forever — no-op when nothing was armed, same as the two clears above.
    clearMacroDragCandidate();
    macroController_.clearMacroNestCandidate(); // a macro body drag's nest target, likewise
    macroDragUndo_.reset();
}

// ---- Macro card drag (MacroCardComponent's own ComponentDragger calls these) -------------------
//
// Thin wrappers over the plain multi-select drag primitives above — kept on GraphEditor rather
// than moved into MacroGroupController, since moving them would need four more GraphCanvasHost
// methods (beginSelectionDrag/dragSelectionBy/finalizeSelectionDrag/cancelSelectionDrag) purely to
// call straight back into selection machinery that isn't a macro concern at all. See
// MacroGroupController.h's class comment.

// The name chip's rigid-body drag, shared with the hull-drag preference so both run the one
// beginSelectionDrag/dragSelectionBy/finalizeSelectionDrag path.
void GraphEditor::beginMacroBodyDrag(const juce::String& macroId, juce::Point<int> pressCanvasPos) {
    macroController_.selectMacroForDrag(macroId); // kept when it is selected with others: they all move
    if (undoManager)
        macroDragUndo_ = undoManager->beginGesture(audioEngine.getGraph());
    beginSelectionDrag();
    macroController_.beginMacroUnitDrag(macroId); // holds the parent's border still while it drags
    macroChipDragId = macroId;
    macroChipDragStartCanvasPos = pressCanvasPos;
    pendingEmptyCanvasClick = false;
    edgeScroll_->beginCanvasDrag(); // a lone member never arms the move, so nothing scrolls for it
}

void GraphEditor::beginMacroCardDrag(const juce::String& macroId) {
    macroController_.selectMacroForDrag(macroId); // a macro already selected with others drags them all
    // Every drag tick writes the members' live positions into the graph, so undo's "before" is taken here, not at drop.
    if (undoManager)
        macroDragUndo_ = undoManager->beginGesture(audioEngine.getGraph());
    beginSelectionDrag();
    macroController_.beginMacroUnitDrag(macroId); // holds the parent's border still while it drags
}

void GraphEditor::dragMacroCardBy(const juce::String& macroId, juce::Point<int> delta) {
    dragSelectionBy(delta, nullptr);
    // The card's centre decides the open macro it would nest into, like a dragged module's (outlined live); a group
    // led by this card aims from it too.
    for (auto* card : content.getMacroCards())
        if (card != nullptr && card->getMacroId() == macroId) {
            macroController_.updateMacroNestCandidate(macroId, card->getBounds().getCentre());
            macroController_.updateGroupDropCandidate(card->getBounds().getCentre());
        }
    refreshGroupGhost(selectionDragActive, selectionDragStartPositions, macroId, macros, macroController_,
                      content.getModules(), content.getMacroCards(), dragDropController_); // aimed at the candidate
    refreshCanvasFrame(CanvasFrame::Mode::GrowOnly); // the frame steps out ahead of the card
    // Matches ModuleComponent::mouseDrag's own per-frame repaint call exactly (one repaint per
    // drag tick), but goes through repaintCanvas() rather than a bare Component::repaint(): once
    // rebuildVisibleCables() anchors a collapsed macro's boundary cables on the LIVE
    // MacroCardComponent bounds (macroCableAnchorBounds), a bare repaint() would just re-paint
    // whatever cable geometry is already cached rather than recomputing it against the card's new
    // position. MacroCardComponent::mouseDrag deliberately does NOT also call
    // getParentComponent()->repaint() — this is the one repaint call for the gesture.
    repaintCanvas();
}

// Resolves the card's own drop slot AND moves the hidden members with it as one undo step.
//
// The card is placed like any other drop: its rect goes through findFreeSlot against the placement blockers (visible
// modules, other collapsed cards, open hulls; never the macro itself, its hidden members or its ancestors). The members
// then take exactly the card's resolved delta from their recorded start positions, so card and members never drift
// apart. They are NOT resolved as a group of their own the way finalizeSelectionDrag does: they are hidden under the
// card, so a collision test on their own bounds would shove them away from a card that landed in free space.
// Dropped over an open macro (the live nest candidate), the card lands where it was released, inside that border, and
// nests there in the same undo step; the borders that change glide. A card dragged with other macros or modules
// selected moves the whole selection as one rigid body (finalizeSelectionDrag, which carries every folded card), and
// the group joins, nests in or leaves macros as one (applyGroupDrop).
void GraphEditor::finalizeMacroCardDrag(const juce::String& macroId, juce::Point<int> newCardTopLeft) {
    // Every exit path: a drop can both grow and shrink the canvas frame.
    const juce::ScopeGuard frameRefresh{[this] { refreshCanvasFrame(CanvasFrame::Mode::Animate); }};
    auto& graph = audioEngine.getGraph();
    const auto hullsBefore = snapshotPaintedHulls();
    auto doFinalize = [this, macroId, newCardTopLeft] {
        slidePatchForEdgeDrop(); // a card held at the canvas origin: the rest of the patch makes room
        auto* m = macros.find(macroId);
        const bool group = m != nullptr && !macroController_.isMacroSelected(macroId);
        if (m == nullptr || selectionDragStartPositions.empty() || group) {
            finalizeSelectionDrag();
            if (m != nullptr && !group)
                m->bounds.setPosition(synth::LayoutUtil::snap(newCardTopLeft));
            macroController_.moveDraggedMacroToCandidate(macroId);
            reflowOutputDock();
            return;
        }

        const auto resolved = foldedCardLanding(*m, newCardTopLeft, selectionDragStartPositions, macroController_);
        const auto delta = resolved - m->bounds.getPosition();

        for (const auto& [nodeId, startPos] : selectionDragStartPositions)
            for (auto* comp : content.getModules())
                if (comp != nullptr && comp->getNodeId() == nodeId) {
                    comp->setTopLeftPosition(startPos + delta);
                    updateModulePosition(comp);
                    break;
                }
        shiftCarriedMacroCards(macros, content.getMacroCards(),
                               movedUuidsForCarry(macros, macroController_, selectionDragStartPositions), delta, true);
        m->bounds.setPosition(resolved);
        for (auto* card : content.getMacroCards())
            if (card != nullptr && card->getMacroId() == macroId)
                card->setTopLeftPosition(resolved);

        macroController_.dockMacroPortWidgets();
        detail::applyCanvasAccessibilityClip(content.getModules(), content.getMacroCards(), getVisibleCanvasRect());
        selectionDragActive = false;
        selectionDragStartPositions.clear();
        dragDropController_.setGroupGhosts({});
        macroController_.moveDraggedMacroToCandidate(macroId);
        reflowOutputDock(); // a collapsed card dropped right of the dock pushes the dock along
    };

    if (undoManager)
        undoManager->recordGraphAndMacroChange(graph, macros, doFinalize, undoManager->takeCapturedGraphBeforeState());
    else
        doFinalize();

    glideHullsFrom(hullsBefore);
    repaintCanvas();
}

// Esc while a whole macro is dragged by its card or chip: the members, the card and every carried card go back to
// where they were at press, nothing joins or leaves, and no undo step is recorded. The card stops following the
// pointer, and the chip's mouseDrag stops (the selection drag is no longer active), until the release.
bool GraphEditor::cancelMacroUnitDrag() {
    if (macroController_.draggedMacroUnit().isEmpty() || !selectionDragActive)
        return false;
    dragSelectionBy({}, nullptr);
    for (auto* card : content.getMacroCards())
        if (card != nullptr && card->isBodyDragActive())
            card->abandonBodyDrag();
    macroController_.clearMacroNestCandidate();
    macroDragUndo_.reset(); // nothing moved: let the "before" capture go
    edgeScroll_->end();
    cancelSelectionDrag();
    repaintCanvas();
    return true;
}

// A press on a card or chip that never moved — mirrors cancelSelectionDrag, no re-resolve. The press kept a
// multi-selection so a drag could move it; a plain click selects just this macro, as a click on a module does.
void GraphEditor::cancelMacroCardDrag(const juce::String& macroId) {
    macroController_.clearMacroNestCandidate();
    macroDragUndo_.reset(); // nothing moved: let the "before" capture go
    cancelSelectionDrag();
    if (!macroController_.isMacroSelected(macroId))
        macroController_.selectMacro(macroId, false);
}
