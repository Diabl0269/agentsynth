#include "AppUndoManager.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManagerSnapshotSize.h"
#include "AppUndoManagerStepLabels.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MidiRemote/RemoteModel.h"
#include "Mixer/ChannelMacroLookup.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

using undo_size::sizedOnce;
using NodeIDs = std::vector<juce::AudioProcessorGraph::NodeID>;

namespace {
/**
 * Restores the graph half of a step, keeping every node the target state still contains.
 *
 * The node-preserving apply is tried first: it reaches the same state by diffing, so modules that survive the edit keep
 * their processor instance and all its runtime state (sequencer position, envelope stage, sounding voices) and an undo
 * of a parameter-only change performs no topology operation at all. It refuses -- without touching the graph -- any
 * snapshot whose node identities it cannot establish, and then the original destroy-and-rebuild apply runs, which is
 * always correct.
 *
 * Detaching UI from processors about to be freed is lazy. On the preserving path it happens only when a node is
 * actually removed, and then only for those nodes: `preRemove` gets exactly them, so an undo of a duplicate tears down
 * the copy's cards and keeps every other card (rebuilding all of them was most of that undo's cost). A step with no
 * `preRemove` (an AI patch, whose hook is the AI listeners') and the fallback, which frees everything, run
 * `preRestore`, which detaches all of it.
 */
void restoreGraph(const juce::var& state, juce::AudioProcessorGraph& graph, const std::function<void()>& preRestore,
                  const std::function<void(const NodeIDs&)>& preRemove) {
    auto beforeRemoval = [&preRestore, &preRemove](const NodeIDs& doomed) {
        if (preRemove)
            preRemove(doomed);
        else if (preRestore)
            preRestore();
    };
    if (!synth::AIStateMapper::applySnapshotPreservingNodes(state, graph, beforeRemoval)) {
        if (preRestore)
            preRestore();
        synth::AIStateMapper::applyJSONToGraph(state, graph, true, true);
    }
}
} // namespace

/**
 * @class SnapshotAction
 * @brief Undoable action that restores graph state from JSON snapshots.
 */
class SnapshotAction : public juce::UndoableAction {
public:
    SnapshotAction(const juce::var& beforeState, const juce::var& afterState, juce::AudioProcessorGraph& graph,
                   std::function<void()> preRestore, std::function<void()> postRestore,
                   std::function<void()> beforeRestore = {}, std::function<void()> afterRestore = {},
                   std::function<void(const NodeIDs&)> preRemove = {})
        : beforeState(beforeState)
        , afterState(afterState)
        , graph(graph)
        , preRestore(preRestore)
        , postRestore(postRestore)
        , beforeRestore(std::move(beforeRestore))
        , afterRestore(std::move(afterRestore))
        , preRemove(std::move(preRemove)) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }

        return restore(afterState);
    }

    bool undo() override { return restore(beforeState); }

    int getSizeInUnits() override { return sizedOnce(sizeInUnits, {&beforeState, &afterState}); }

private:
    // One snapshot back into the graph through restoreGraph (above); GraphEditor::updateComponents (postRestore)
    // reconciles the cards afterwards.
    bool restore(const juce::var& state) {
        // Unconditional, unlike preRestore/preRemove -- see AppUndoManager::setRestoreHooks for why the lazy hook is
        // the wrong place for a programmatic-write guard.
        if (beforeRestore)
            beforeRestore();

        restoreGraph(state, graph, preRestore, preRemove);

        if (postRestore)
            postRestore();
        if (afterRestore)
            afterRestore();
        return true;
    }

    juce::var beforeState;
    juce::var afterState;
    int sizeInUnits = -1; // sizedOnce
    juce::AudioProcessorGraph& graph;
    std::function<void()> preRestore;
    std::function<void()> postRestore;
    std::function<void()> beforeRestore;
    std::function<void()> afterRestore;
    std::function<void(const NodeIDs&)> preRemove;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SnapshotAction)
};

/**
 * @class TimelineSnapshotAction
 * @brief Undoable action that restores TimelineDoc state from before/after juce::var snapshots.
 *
 * Deliberately a separate action type from SnapshotAction, not a graph-snapshot variant: it carries
 * only the timeline's JSON, so timeline edits don't inflate the size of every graph undo step (see
 * AppUndoManager::recordTimelineChange). Both push onto the same juce::UndoManager, so the app has
 * one undo stack and Cmd+Z stays chronological across the graph and the timeline.
 *
 * Unlike SnapshotAction, there is no diffing restore here: TimelineDoc::fromVar is already the doc's
 * single all-or-nothing load path (its own "restore" primitive), so perform()/undo() just call it
 * directly. Every var this class is constructed with came from this doc's own toVar() (captured by
 * recordTimelineChange/recordCombinedChange immediately before/after the mutation they wrap), so
 * fromVar() of it must always succeed; a failure here means the doc's round-trip contract itself
 * broke, not a user error — jassert catches that in debug builds, but the bool is still returned so a
 * release build fails the undo/redo cleanly rather than crashing.
 */
class TimelineSnapshotAction : public juce::UndoableAction {
public:
    TimelineSnapshotAction(synth::TimelineDoc& doc, const juce::var& beforeState, const juce::var& afterState,
                           std::function<void()> beforeRestore = {}, std::function<void()> afterRestore = {},
                           std::function<void()> tracksLeaving = {})
        : doc(doc)
        , beforeState(beforeState)
        , afterState(afterState)
        , beforeRestore(std::move(beforeRestore))
        , afterRestore(std::move(afterRestore))
        , tracksLeaving(std::move(tracksLeaving)) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }

        return restore(afterState);
    }

    bool undo() override { return restore(beforeState); }

    int getSizeInUnits() override { return sizedOnce(sizeInUnits, {&beforeState, &afterState}); }

private:
    bool restore(const juce::var& state) {
        if (beforeRestore)
            beforeRestore();
        if (tracksLeaving && timelineRestoreChangesTracks(doc, state))
            tracksLeaving(); // the track list pictures its rows while they are still there
        const bool ok = doc.fromVar(state);
        jassert(ok); // a var this class produced must always be accepted by fromVar
        // Fired even on a failed restore: the owner's pass re-derives orphan flags and republishes,
        // and doing that against whatever state the doc is really in is always the safe answer.
        if (afterRestore)
            afterRestore();
        return ok;
    }

    synth::TimelineDoc& doc;
    juce::var beforeState;
    juce::var afterState;
    int sizeInUnits = -1; // sizedOnce
    std::function<void()> beforeRestore;
    std::function<void()> afterRestore;
    std::function<void()> tracksLeaving;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineSnapshotAction)
};

/**
 * @class MidiRemoteSnapshotAction
 * @brief Undoable action that restores synth::MidiRemoteProjectDoc state from before/after
 *        juce::var snapshots (docs/control/midi-remote.md#undo). Same shape as TimelineSnapshotAction, for
 *        the same reason: a MIDI Remote assignment edit never touches the graph, so folding it
 *        into every graph SnapshotAction would inflate every other undo step for no benefit.
 *        Pushed onto the SAME juce::UndoManager as everything else (see
 *        AppUndoManager::recordMidiRemoteChange), so Cmd+Z stays one chronological stack.
 *
 * Unlike SnapshotAction, there is no diffing restore here: MidiRemoteProjectDoc::fromVar is
 * already the doc's single all-or-nothing load path, so perform()/undo() just call it directly.
 * Every var this class is constructed with came from this doc's own toVar() (captured by
 * recordMidiRemoteChange's caller immediately before/after its own edit), so fromVar() of it must
 * always succeed; a failure here means the doc's round-trip contract itself broke, not a user
 * error — jassert catches that in debug builds, but the bool is still returned so a release build
 * fails the undo/redo cleanly rather than crashing.
 */
class MidiRemoteSnapshotAction : public juce::UndoableAction {
public:
    MidiRemoteSnapshotAction(synth::MidiRemoteProjectDoc& doc, const juce::var& beforeState,
                             const juce::var& afterState, std::function<void()> postRestore = {})
        : doc(doc)
        , beforeState(beforeState)
        , afterState(afterState)
        , postRestore(std::move(postRestore)) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }

        return restore(afterState);
    }

    bool undo() override { return restore(beforeState); }

    int getSizeInUnits() override { return sizedOnce(sizeInUnits, {&beforeState, &afterState}); }

private:
    bool restore(const juce::var& state) {
        const bool ok = doc.fromVar(state);
        jassert(ok); // a var this class produced must always be accepted by fromVar
        if (postRestore)
            postRestore();
        return ok;
    }

    synth::MidiRemoteProjectDoc& doc;
    juce::var beforeState;
    juce::var afterState;
    int sizeInUnits = -1; // sizedOnce
    std::function<void()> postRestore;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiRemoteSnapshotAction)
};

/**
 * @class MacroSnapshotAction
 * @brief Undoable action that restores synth::MacroSet state from before/after juce::var
 *        snapshots. Same shape as TimelineSnapshotAction, for the same reason: a Macro
 *        group/ungroup/rename/recolour/collapse never touches the graph, so folding it into
 *        every graph SnapshotAction would inflate every other undo step for no benefit. Pushed
 *        onto the SAME juce::UndoManager as everything else (see recordGraphAndMacroChange), so
 *        Cmd+Z stays one chronological stack across the graph and macros.
 */
class MacroSnapshotAction : public juce::UndoableAction {
public:
    MacroSnapshotAction(synth::MacroSet& macros, const juce::var& beforeState, const juce::var& afterState,
                        std::function<void()> postRestore)
        : macros(macros)
        , beforeState(beforeState)
        , afterState(afterState)
        , postRestore(std::move(postRestore)) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        return restore(afterState);
    }

    bool undo() override { return restore(beforeState); }

    int getSizeInUnits() override { return sizedOnce(sizeInUnits, {&beforeState, &afterState}); }

private:
    bool restore(const juce::var& state) {
        const bool ok = macros.fromVar(state);
        jassert(ok); // a var this class produced must always be accepted by fromVar
        // Membership, collapse state and cards all live on GraphEditor's canvas, not just the
        // model: a group/ungroup/rename/recolour/collapse that pushes ONLY this action (no graph
        // SnapshotAction alongside it) has no other refresh hook, so this one has to resync
        // macro cards and member-component visibility itself, same as the graph action's own
        // postRestore does for the module list.
        if (postRestore)
            postRestore();
        return ok;
    }

    synth::MacroSet& macros;
    juce::var beforeState;
    juce::var afterState;
    int sizeInUnits = -1; // sizedOnce
    std::function<void()> postRestore;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MacroSnapshotAction)
};

/**
 * @class GraphAndMacroSnapshotAction
 * @brief Undoable action that restores BOTH graph and synth::MacroSet state together, in ONE
 *        step, for a mutation that changes both (adding, removing, or changing the shape
 *        of a Macro I/O port always touches both — a port's node lives in the graph, and its name/
 *        order/kind live on the macro).
 *
 * Deliberately NOT two separate actions (SnapshotAction + MacroSnapshotAction) pushed into one
 * transaction, which is what an earlier version of recordGraphAndMacroChange did and which a
 * ChangeShapeIsOneUndoStepAndPreservesCablesOnStillActiveChannels-shaped test caught: JUCE's
 * UndoManager performs a transaction's actions in FORWARD push order and undoes them in REVERSE
 * order (juce_UndoManager.cpp's ActionSet::perform/undo), so whichever action's postRestore runs
 * LAST — and therefore whose MacroSet::retainOnly (fired from GraphEditor::updateComponents)
 * prunes against the FINAL, correctly-restored graph rather than a stale one — flips between undo
 * and redo. No fixed two-action push order gets both directions right: a port's macro-side entry
 * would survive redo but vanish on undo (or the reverse), because `retainOnly` only ever REMOVES a
 * port whose node isn't (yet) alive in whichever graph state happens to be current at the moment
 * it runs, and once removed nothing re-adds it — the later action's own `macros.fromVar` fully
 * replaces the MacroSet's state, but that replacement already carries the missing port forward.
 *
 * One action restoring both in a FIXED internal order — graph first, then `macros.fromVar`, then
 * exactly ONE UI refresh — has no such race, in either direction: by the time `macros.fromVar` and
 * `postRestore` run, the graph has already settled to its final state for this step.
 */
class GraphAndMacroSnapshotAction : public juce::UndoableAction {
public:
    GraphAndMacroSnapshotAction(juce::AudioProcessorGraph& graph, synth::MacroSet& macros, const juce::var& graphBefore,
                                const juce::var& graphAfter, const juce::var& macrosBefore,
                                const juce::var& macrosAfter, std::function<void()> preRestore,
                                std::function<void()> postRestore, std::function<void()> beforeRestore,
                                std::function<void()> afterRestore, std::function<void(const NodeIDs&)> preRemove)
        : graph(graph)
        , macros(macros)
        , graphBefore(graphBefore)
        , graphAfter(graphAfter)
        , macrosBefore(macrosBefore)
        , macrosAfter(macrosAfter)
        , preRestore(std::move(preRestore))
        , postRestore(std::move(postRestore))
        , beforeRestore(std::move(beforeRestore))
        , afterRestore(std::move(afterRestore))
        , preRemove(std::move(preRemove)) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        return restore(graphAfter, macrosAfter);
    }

    bool undo() override { return restore(graphBefore, macrosBefore); }

    int getSizeInUnits() override {
        return sizedOnce(sizeInUnits, {&graphBefore, &graphAfter, &macrosBefore, &macrosAfter});
    }

private:
    bool restore(const juce::var& graphState, const juce::var& macrosState) {
        if (beforeRestore)
            beforeRestore();

        // Graph FIRST — see the class comment. Same restore SnapshotAction uses.
        restoreGraph(graphState, graph, preRestore, preRemove);

        // Macros SECOND, now that the graph this snapshot pairs with is the live state — the one
        // ordering guarantee the whole class exists to provide.
        const bool macrosOk = macros.fromVar(macrosState);
        jassert(macrosOk); // a var this class produced must always be accepted by fromVar

        if (postRestore)
            postRestore();
        if (afterRestore)
            afterRestore();
        return macrosOk;
    }

    juce::AudioProcessorGraph& graph;
    synth::MacroSet& macros;
    juce::var graphBefore;
    juce::var graphAfter;
    juce::var macrosBefore;
    juce::var macrosAfter;
    int sizeInUnits = -1; // sizedOnce
    std::function<void()> preRestore;
    std::function<void()> postRestore;
    std::function<void()> beforeRestore;
    std::function<void()> afterRestore;
    std::function<void(const NodeIDs&)> preRemove;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GraphAndMacroSnapshotAction)
};

// =============================================================================

namespace {
// The label of a step that changed two domains: the one that says more (a module added beats its macro's members).
undo_label::StepLabel heavier(undo_label::StepLabel a, undo_label::StepLabel b) { return b.weight > a.weight ? b : a; }

// Every restore that replaces graph or macro state lands here: the module cards' make-room records describe the
// arrangement that was just replaced (the macro ones are lost with the MacroSet), so they go before the rebuild.
void refreshCanvasAfterRestore(GraphEditor& ge, const std::set<juce::AudioProcessorGraph::NodeID>& idsBeforeRestore) {
    ge.getMacroController().clearModuleDisplacements();
    // The restore rebuilt the returned nodes from their base type ("Track Audio"), so those, and only those, take
    // their numbered name again; every other module keeps its name, so no card or mixer column is rebuilt for it.
    // Before the canvas rebuild, so the mixer columns are built with the final names.
    std::set<juce::AudioProcessorGraph::NodeID> returned;
    for (auto* node : ge.getAudioEngine().getGraph().getNodes())
        if (idsBeforeRestore.count(node->nodeID) == 0)
            returned.insert(node->nodeID);
    if (!returned.empty())
        ge.getAudioEngine().updateModuleNames(&returned);
    ge.updateComponents();
}
} // namespace

AppUndoManager::AppUndoManager() {}

// A module an AI edit adds is numbered with the rest at once, as one the user adds is, so the card that grows in never
// changes its title on the way.
void AppUndoManager::refreshCanvasInRestore() {
    if (graphEditor == nullptr)
        return;
    if (newNodes_ == NewNodes::comeBack) {
        refreshCanvasAfterRestore(*graphEditor, idsBeforeRestore_);
        return;
    }
    graphEditor->getAudioEngine().updateModuleNames();
    graphEditor->updateComponents();
}

// The canvas an undo or redo keeps in step: it detaches the cards of the nodes a restore frees and reconciles the rest
// afterwards. A GraphEditor built with this manager registers itself, so a restore can never free a module under a
// live card. Held weakly: the editor may go first.
void AppUndoManager::setGraphEditor(GraphEditor* ge) { graphEditor = ge; }

// The serial counts here so it can never drift from what the undo stack actually holds. The step is sized inside
// perform(), against the graph snapshot cache's counts, so a graph step costs only the nodes its edit changed.
// A card's row open state rides in the transaction its gesture's edits opened, so one Cmd+Z undoes it with them. Make
// the action's perform() a no-op when the change is already made.
bool AppUndoManager::recordUiAction(std::unique_ptr<juce::UndoableAction> action) {
    return performAction(action.release());
}

// Every step is named here, as it is pushed, so the Undo History never shows a nameless row whichever entry point
// recorded it. The name lives on JUCE's own transaction (it travels with it through undo, redo and the history limit)
// and carries the step's id, so a list can tell a new step from one it already shows. A transaction built from several
// actions keeps the label that says most (undo_label::Weight); a name the caller gave the transaction (an AI patch)
// wins over any of them.
bool AppUndoManager::performAction(juce::UndoableAction* action) { return performAction(action, {}); }

bool AppUndoManager::performAction(juce::UndoableAction* action, const undo_label::StepLabel& label) {
    ++editSerial_;
    const undo_size::KnownSizes known([this](const void* id) { return graphSnapshots_.knownSize(id); });
    if (!undoManager.perform(action))
        return false;
    undo_label::StepLabel current;
    int id = 0;
    const auto name = undoManager.getCurrentTransactionName();
    const bool ours = undo_label::decode(name, current, id);
    if (!ours) {
        id = ++stepSerial_;
        current = name.isNotEmpty() ? undo_label::fixed(name, undo_label::kNamed) : undo_label::fixed("Edit");
        current.weight = name.isNotEmpty() ? undo_label::kNamed : -1;
    }
    if (label.text.isNotEmpty() && label.weight > current.weight) {
        current = label;
        // A channel's mute or solo says the channel's name, which is its macro's ("Audio 1"), not the strip's own.
        if (label.channelUuid.isNotEmpty() && graphEditor.getComponent() != nullptr)
            if (const auto* channel = synth::nearestChannelMacro(graphEditor->getAudioEngine().getGraph(),
                                                                 graphEditor->getMacros(), label.channelUuid))
                current.detail = channel->name;
    }
    if (current.weight < 0)
        current.weight = undo_label::kFallback;
    undoManager.setCurrentTransactionName(undo_label::encode(current, id));
    return true;
}

juce::UndoableAction* AppUndoManager::createGraphSnapshotAction(juce::AudioProcessorGraph& graph,
                                                                const juce::var& beforeState,
                                                                const juce::var& afterState) {
    juce::Component::SafePointer<GraphEditor> ge(graphEditor);
    return new SnapshotAction(
        beforeState, afterState, graph,
        [ge] {
            if (ge)
                ge->detachAllModuleComponents();
        },
        [this, ge] {
            if (ge)
                refreshCanvasAfterRestore(*ge, idsBeforeRestore_);
        },
        [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); },
        [ge](const NodeIDs& doomed) {
            if (ge)
                ge->detachModuleComponentsFor(doomed);
        });
}

void AppUndoManager::setLaneRehomer(synth::TimelineDoc* doc, LaneRehomer rehomer) {
    laneDoc_ = doc;
    laneRehomer_ = std::move(rehomer);
}

std::function<void()> AppUndoManager::prepareLaneRehome(const juce::var& macrosBefore) {
    if (laneRehomeDepth_ > 0 || restoring_ || !laneRehomer_)
        return {};
    return laneRehomer_(macrosBefore);
}

AppUndoManager::LaneRehome::LaneRehome(AppUndoManager& manager, const juce::var& macrosBefore)
    : manager_(manager)
    , move_(manager.prepareLaneRehome(macrosBefore)) {
    ++manager_.laneRehomeDepth_;
}

AppUndoManager::LaneRehome::LaneRehome(AppUndoManager& manager, std::function<void()> prepared)
    : manager_(manager) {
    if (manager_.laneRehomeDepth_++ == 0 && !manager_.restoring_)
        move_ = std::move(prepared);
}

void AppUndoManager::LaneRehome::apply() {
    if (move_)
        std::exchange(move_, nullptr)();
}

void AppUndoManager::LaneRehome::push() {
    if (!move_)
        return;
    auto& doc = *manager_.laneDoc_;
    const juce::var before = doc.toVar();
    apply();
    const juce::var after = doc.toVar();
    if (!synth::sameJson(before, after))
        manager_.performAction(new TimelineSnapshotAction(
            doc, before, after, [m = &manager_] { m->fireBeforeRestore(); }, [m = &manager_] { m->fireAfterRestore(); },
            [m = &manager_] { m->fireTracksLeaving(); }));
}

void AppUndoManager::recordStructuralChange(juce::AudioProcessorGraph& graph, std::function<void()> mutation) {
    auto beforeState = captureGraph(graph);

    beginTransaction();

    LaneRehome lanes(*this);
    mutation();

    auto afterState = captureGraph(graph);

    performAction(createGraphSnapshotAction(graph, beforeState, afterState),
                  undo_label::forGraph(beforeState, afterState, &graph));
    lanes.push();
}

bool AppUndoManager::recordAIPatch(juce::AudioProcessorGraph& graph, const juce::String& actionName,
                                   std::function<bool()> mutation, std::function<void()> preRestore,
                                   std::function<void()> postRestore) {
    if (!mutation)
        return false;

    auto beforeState = captureGraph(graph);

    // The mutation performs the apply itself (including its own listener notifications). If the patch is
    // rejected the graph is untouched — return without pushing so the undo stack keeps no no-op entry.
    LaneRehome lanes(*this);
    if (!mutation())
        return false;

    auto afterState = captureGraph(graph);

    beginTransaction(actionName);
    performAction(new SnapshotAction(
        beforeState, afterState, graph, preRestore, postRestore, [this] { fireBeforeRestore(); },
        [this] { fireAfterRestore(); }));
    lanes.push();
    return true;
}

// The graph half is recordAIPatch's: a rejected mutation pushes nothing. When the apply changed only the graph
// (no port minted) the macro half is dropped, so such a step is the plain AI snapshot it always was.
bool AppUndoManager::recordAIPatchWithMacros(juce::AudioProcessorGraph& graph, synth::MacroSet& macros,
                                             const juce::String& actionName, std::function<bool()> mutation,
                                             std::function<void()> preRestore, std::function<void()> postRestore) {
    if (!mutation)
        return false;

    const auto graphBefore = captureGraph(graph);
    const auto macrosBefore = macros.toVar();

    LaneRehome lanes(*this, macrosBefore);
    if (!mutation())
        return false;

    macros.pruneFaces(); // a membership change drops face items it orphaned, inside this same step
    const auto graphAfter = captureGraph(graph);
    const auto macrosAfter = macros.toVar();

    beginTransaction(actionName);
    if (synth::sameJson(macrosBefore, macrosAfter)) {
        performAction(new SnapshotAction(
            graphBefore, graphAfter, graph, preRestore, postRestore, [this] { fireBeforeRestore(); },
            [this] { fireAfterRestore(); }));
        lanes.push();
        return true;
    }

    juce::Component::SafePointer<GraphEditor> ge(graphEditor);
    performAction(new GraphAndMacroSnapshotAction(
        graph, macros, graphBefore, graphAfter, macrosBefore, macrosAfter, preRestore,
        [this, ge, postRestore] {
            if (postRestore)
                postRestore();
            if (ge)
                refreshCanvasAfterRestore(*ge, idsBeforeRestore_);
        },
        [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); }, /*preRemove=*/nullptr));
    lanes.push();
    return true;
}

void AppUndoManager::captureBeforeState(juce::AudioProcessorGraph& graph) {
    capturedBeforeState = captureGraph(graph);
    capturedRehome_ = prepareLaneRehome({});
}

void AppUndoManager::pushSnapshotFromCapture(juce::AudioProcessorGraph& graph) {
    if (capturedBeforeState.isVoid())
        return;

    auto afterState = captureGraph(graph);

    if (!synth::sameJson(capturedBeforeState, afterState)) {
        beginTransaction();
        LaneRehome lanes(*this, std::move(capturedRehome_));
        performAction(createGraphSnapshotAction(graph, capturedBeforeState, afterState),
                      undo_label::forGraph(capturedBeforeState, afterState, &graph));
        lanes.push();
    }

    capturedBeforeState = juce::var();
    capturedRehome_ = nullptr;
}

// For an edit session that applies live and records once when it ends (the card layout editor):
// the shared captureBeforeState() slot cannot be held that long, since any gesture in between would
// overwrite it, so the session keeps its own "before" and hands it in here.
bool AppUndoManager::recordGraphChangeSince(juce::AudioProcessorGraph& graph, const juce::var& beforeState) {
    if (beforeState.isVoid())
        return false;
    auto afterState = captureGraph(graph);
    if (synth::sameJson(beforeState, afterState))
        return false;
    beginTransaction();
    performAction(createGraphSnapshotAction(graph, beforeState, afterState),
                  undo_label::forGraph(beforeState, afterState, &graph));
    return true;
}

// Consumes a captureBeforeState() capture for a DIFFERENT recording mechanism.
//
// For a gesture that captures "before" state expecting the plain snapshot path above, then
// discovers mid-gesture it needs recordGraphAndMacroChange's combined transaction instead — a
// Cmd/Ctrl-drag that turns out to cross a macro hull boundary. A fresh graphToJSON() taken at
// FINALIZE time is too late to stand in for the true pre-drag state: every intervening mouseDrag
// tick already wrote the live (unsnapped) drag position into the moved node's graph properties via
// ModuleComponent::moved(), so recordGraphAndMacroChange's own default capture would only ever see
// that already-contaminated position. Pass the return value as recordGraphAndMacroChange's
// `graphBeforeOverride` instead. Clears the capture as a side effect (same as discarding it) —
// never left live for the NEXT unrelated captureBeforeState/pushSnapshotFromCapture pair to
// wrongly diff against. Void if nothing was captured.
juce::var AppUndoManager::takeCapturedGraphBeforeState() {
    juce::var result = capturedBeforeState;
    capturedBeforeState = juce::var();
    takenCapture_ = result;
    takenRehome_ = std::exchange(capturedRehome_, nullptr);
    return result;
}

bool AppUndoManager::recordTimelineChange(synth::TimelineDoc& doc, const std::function<void()>& mutation) {
    if (!mutation)
        return false;

    const juce::var beforeState = doc.toVar();

    doc.takeRefusal(); // drop one left by an edit made outside this seam
    mutation();
    if (const auto refusal = doc.takeRefusal(); refusal.isNotEmpty() && onTimelineEditRefused)
        onTimelineEditRefused(refusal);

    const juce::var afterState = doc.toVar();

    if (synth::sameJson(beforeState, afterState))
        return false; // no-op mutation: don't create an undo step

    beginTransaction();
    performAction(new TimelineSnapshotAction(
                      doc, beforeState, afterState, [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); },
                      [this] { fireTracksLeaving(); }),
                  undo_label::forTimeline(beforeState, afterState));
    return true;
}

// No-op check: if beforeJson/afterJson serialise identically, nothing is pushed -- a no-op edit
// must not create an undo step. Lifetime note: exactly like TimelineSnapshotAction, the pushed
// MidiRemoteSnapshotAction holds a reference to `doc` for as long as it sits on the undo stack --
// `doc` must outlive this AppUndoManager, or clearUndoHistory() must run before it is destroyed.
bool AppUndoManager::recordMidiRemoteChange(synth::MidiRemoteProjectDoc& doc, const juce::var& beforeJson,
                                            const juce::var& afterJson, std::function<void()> postRestore) {
    if (synth::sameJson(beforeJson, afterJson))
        return false; // no-op edit: don't create an undo step

    beginTransaction();
    performAction(new MidiRemoteSnapshotAction(doc, beforeJson, afterJson, std::move(postRestore)),
                  undo_label::fixed("Edit MIDI Remote assignment", undo_label::kValue));
    return true;
}

bool AppUndoManager::recordCombinedChange(juce::AudioProcessorGraph& graph, synth::TimelineDoc& doc,
                                          const std::function<void()>& mutation) {
    if (!mutation)
        return false;

    beginTransaction();

    const juce::var graphBefore = captureGraph(graph);
    const juce::var timelineBefore = doc.toVar();

    LaneRehome lanes(*this);
    mutation();
    lanes.apply();

    const juce::var graphAfter = captureGraph(graph);
    const juce::var timelineAfter = doc.toVar();

    const bool graphChanged = !synth::sameJson(graphBefore, graphAfter);
    const bool timelineChanged = !synth::sameJson(timelineBefore, timelineAfter);

    if (!graphChanged && !timelineChanged)
        return false; // neither domain changed: no transaction pushed

    // Both perform() calls land in the same transaction (no beginNewTransaction between them), so a
    // single undo()/redo() reverts or re-applies whichever of the two actually changed, together.
    if (graphChanged)
        performAction(createGraphSnapshotAction(graph, graphBefore, graphAfter),
                      undo_label::forGraph(graphBefore, graphAfter, &graph));
    if (timelineChanged)
        performAction(new TimelineSnapshotAction(
                          doc, timelineBefore, timelineAfter, [this] { fireBeforeRestore(); },
                          [this] { fireAfterRestore(); }, [this] { fireTracksLeaving(); }),
                      undo_label::forTimeline(timelineBefore, timelineAfter));

    return true;
}

// Same shape as recordCombinedChange just above (graph + TimelineDoc), for graph +
// MidiRemoteProjectDoc instead -- GraphEditor's replaceModule() is the one caller today (a module
// replace that re-targets the old node's assignments onto the new one, inside the SAME mutation
// lambda this brackets). `postRestore` is passed straight through to the MidiRemoteSnapshotAction
// this pushes (mirrors recordMidiRemoteChange's own contract): the graph half already re-resolves
// live targets against the restored graph via createGraphSnapshotAction's afterRestore hook, but
// RemoteEngine's own assignment cache only follows a restored doc if the caller's postRestore
// republishes it (e.g. MidiLearnController::publishAssignments())
// (see docs/control/midi-remote.md#replace-and-duplicate).
bool AppUndoManager::recordGraphAndMidiRemoteChange(juce::AudioProcessorGraph& graph, synth::MidiRemoteProjectDoc& doc,
                                                    const std::function<void()>& mutation,
                                                    std::function<void()> postRestore, synth::MacroSet* macros) {
    if (!mutation)
        return false;

    beginTransaction();

    const juce::var graphBefore = captureGraph(graph);
    const juce::var midiRemoteBefore = doc.toVar();
    const juce::var macrosBefore = macros != nullptr ? macros->toVar() : juce::var();

    LaneRehome lanes(*this, macrosBefore);
    mutation();

    const juce::var graphAfter = captureGraph(graph);
    const juce::var midiRemoteAfter = doc.toVar();
    const juce::var macrosAfter = macros != nullptr ? macros->toVar() : juce::var();

    const bool graphChanged = !synth::sameJson(graphBefore, graphAfter);
    const bool midiRemoteChanged = !synth::sameJson(midiRemoteBefore, midiRemoteAfter);
    const bool macrosChanged = macros != nullptr && !synth::sameJson(macrosBefore, macrosAfter);

    if (!graphChanged && !midiRemoteChanged && !macrosChanged)
        return false; // no domain changed: no transaction pushed

    // Every perform() call lands in the same transaction (no beginNewTransaction between them), so a
    // single undo()/redo() reverts or re-applies whichever domains actually changed, together.
    if (macrosChanged)
        pushGraphAndMacroActions(graph, *macros, graphBefore, graphAfter, macrosBefore, macrosAfter, graphChanged,
                                 macrosChanged);
    else if (graphChanged)
        performAction(createGraphSnapshotAction(graph, graphBefore, graphAfter),
                      undo_label::forGraph(graphBefore, graphAfter, &graph));
    if (midiRemoteChanged)
        performAction(new MidiRemoteSnapshotAction(doc, midiRemoteBefore, midiRemoteAfter, postRestore),
                      undo_label::fixed("Edit MIDI Remote assignment", undo_label::kValue));
    lanes.push();

    return true;
}

void AppUndoManager::pushGraphAndMacroActions(juce::AudioProcessorGraph& graph, synth::MacroSet& macros,
                                              const juce::var& graphBefore, const juce::var& graphAfter,
                                              const juce::var& macrosBefore, const juce::var& macrosAfter,
                                              bool graphChanged, bool macrosChanged) {
    juce::Component::SafePointer<GraphEditor> ge(graphEditor);

    if (graphChanged && macrosChanged) {
        // ONE action restoring both together, not two separate ones pushed into this transaction
        // — see GraphAndMacroSnapshotAction's own comment for why a fixed two-action push order
        // cannot get both undo AND redo right when the macro side (MacroSet::retainOnly) prunes
        // against live graph state. This is the case a Macro I/O port add/remove/shape-change
        // always hits: the port's node is a graph change, its name/order/kind is a macro change.
        performAction(new GraphAndMacroSnapshotAction(
                          graph, macros, graphBefore, graphAfter, macrosBefore, macrosAfter,
                          [ge] {
                              if (ge)
                                  ge->detachAllModuleComponents();
                          },
                          [this, ge] {
                              if (ge)
                                  refreshCanvasAfterRestore(*ge, idsBeforeRestore_);
                          },
                          [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); },
                          [ge](const NodeIDs& doomed) {
                              if (ge)
                                  ge->detachModuleComponentsFor(doomed);
                          }),
                      heavier(undo_label::forGraph(graphBefore, graphAfter, &graph),
                              undo_label::forMacros(macrosBefore, macrosAfter)));
    } else if (graphChanged) {
        performAction(createGraphSnapshotAction(graph, graphBefore, graphAfter),
                      undo_label::forGraph(graphBefore, graphAfter, &graph));
    } else if (macrosChanged) {
        performAction(new MacroSnapshotAction(macros, macrosBefore, macrosAfter,
                                              [this, ge] {
                                                  if (ge)
                                                      refreshCanvasAfterRestore(*ge, idsBeforeRestore_);
                                              }),
                      undo_label::forMacros(macrosBefore, macrosAfter));
    }
}

bool AppUndoManager::recordGraphAndMacroChange(juce::AudioProcessorGraph& graph, synth::MacroSet& macros,
                                               const std::function<void()>& mutation,
                                               const juce::var& graphBeforeOverride,
                                               const juce::var& macrosBeforeOverride) {
    if (!mutation)
        return false;

    beginTransaction();

    // graphBeforeOverride wins when supplied, INSTEAD of a fresh graphToJSON(graph)
    // capture — for a caller whose live gesture already wrote intermediate state into the graph
    // before this ever runs (typically ModuleComponent's own captureBeforeState(), handed back via
    // takeCapturedGraphBeforeState() just above — see its own comment for why a fresh capture here
    // would be too late). Every other caller passes the default and keeps today's behaviour exactly.
    const juce::var graphBefore = graphBeforeOverride.isVoid() ? captureGraph(graph) : graphBeforeOverride;
    const juce::var macrosBefore = macrosBeforeOverride.isVoid() ? macros.toVar() : macrosBeforeOverride;

    // A handed-over capture means the graph has already changed, so only the homes read with it can be compared.
    std::function<void()> taken;
    if (!graphBeforeOverride.isVoid() && graphBeforeOverride.getDynamicObject() == takenCapture_.getDynamicObject())
        taken = std::exchange(takenRehome_, nullptr);
    LaneRehome lanes(*this, taken ? std::move(taken) : prepareLaneRehome(macrosBefore));
    mutation();
    macros.pruneFaces();

    const juce::var graphAfter = captureGraph(graph);
    const juce::var macrosAfter = macros.toVar();

    const bool graphChanged = !synth::sameJson(graphBefore, graphAfter);
    const bool macrosChanged = !synth::sameJson(macrosBefore, macrosAfter);

    if (!graphChanged && !macrosChanged)
        return false; // neither domain changed: no transaction pushed

    pushGraphAndMacroActions(graph, macros, graphBefore, graphAfter, macrosBefore, macrosAfter, graphChanged,
                             macrosChanged);
    lanes.push();
    return true;
}

// The optional fourth (MidiRemoteProjectDoc) domain follows the exact same before/after/
// push shape recordGraphAndMidiRemoteChange uses for its own MidiRemoteSnapshotAction -- captured
// and diffed only when `midiRemoteDoc` is non-null, so every caller that never passes
// one) does exactly the same work as before.
bool AppUndoManager::recordGraphTimelineAndMacroChange(juce::AudioProcessorGraph& graph, synth::TimelineDoc& doc,
                                                       synth::MacroSet& macros, const std::function<void()>& mutation,
                                                       synth::MidiRemoteProjectDoc* midiRemoteDoc,
                                                       std::function<void()> midiRemotePostRestore) {
    if (!mutation)
        return false;

    beginTransaction();

    const juce::var graphBefore = captureGraph(graph);
    const juce::var timelineBefore = doc.toVar();
    const juce::var macrosBefore = macros.toVar();
    const juce::var midiRemoteBefore = midiRemoteDoc != nullptr ? midiRemoteDoc->toVar() : juce::var();

    LaneRehome lanes(*this, macrosBefore);
    mutation();
    macros.pruneFaces();
    lanes.apply();

    const juce::var graphAfter = captureGraph(graph);
    const juce::var timelineAfter = doc.toVar();
    const juce::var macrosAfter = macros.toVar();
    const juce::var midiRemoteAfter = midiRemoteDoc != nullptr ? midiRemoteDoc->toVar() : juce::var();

    const bool graphChanged = !synth::sameJson(graphBefore, graphAfter);
    const bool timelineChanged = !synth::sameJson(timelineBefore, timelineAfter);
    const bool macrosChanged = !synth::sameJson(macrosBefore, macrosAfter);
    const bool midiRemoteChanged = midiRemoteDoc != nullptr && !synth::sameJson(midiRemoteBefore, midiRemoteAfter);

    if (!graphChanged && !timelineChanged && !macrosChanged && !midiRemoteChanged)
        return false; // no domain changed: no transaction pushed

    // All halves land in the same transaction (no beginNewTransaction between them), so a single
    // undo()/redo() reverts or re-applies whichever domains actually changed, together.
    if (graphChanged || macrosChanged)
        pushGraphAndMacroActions(graph, macros, graphBefore, graphAfter, macrosBefore, macrosAfter, graphChanged,
                                 macrosChanged);
    if (timelineChanged)
        performAction(new TimelineSnapshotAction(
                          doc, timelineBefore, timelineAfter, [this] { fireBeforeRestore(); },
                          [this] { fireAfterRestore(); }, [this] { fireTracksLeaving(); }),
                      undo_label::forTimeline(timelineBefore, timelineAfter));
    if (midiRemoteChanged)
        performAction(
            new MidiRemoteSnapshotAction(*midiRemoteDoc, midiRemoteBefore, midiRemoteAfter, midiRemotePostRestore),
            undo_label::fixed("Edit MIDI Remote assignment", undo_label::kValue));

    return true;
}
