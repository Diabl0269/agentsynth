#include "AppUndoManager.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManagerSnapshotSize.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MidiRemote/RemoteModel.h"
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

/**
 * @class ParameterChangeAction
 * @brief Undoable action for individual parameter value changes.
 */
class ParameterChangeAction : public juce::UndoableAction {
public:
    ParameterChangeAction(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                          const juce::String& paramId, float oldValue, float newValue)
        : graph(graph)
        , nodeId(nodeId)
        , paramId(paramId)
        , oldValue(oldValue)
        , newValue(newValue) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        if (auto* p = findParameter())
            p->setValueNotifyingHost(newValue);
        return true; // Always return true — node may not exist after structural undo
    }

    bool undo() override {
        if (auto* p = findParameter())
            p->setValueNotifyingHost(oldValue);
        return true;
    }

    int getSizeInUnits() override { return 1; }

    UndoableAction* createCoalescedAction(UndoableAction* nextAction) override {
        if (auto* next = dynamic_cast<ParameterChangeAction*>(nextAction)) {
            if (next->nodeId == nodeId && next->paramId == paramId) {
                return new ParameterChangeAction(graph, nodeId, paramId, oldValue, next->newValue);
            }
        }
        return nullptr;
    }

    juce::AudioProcessorGraph::NodeID getNodeId() const { return nodeId; }
    const juce::String& getParamId() const { return paramId; }

private:
    juce::RangedAudioParameter* findParameter() const {
        if (auto* node = graph.getNodeForId(nodeId)) {
            for (auto* param : node->getProcessor()->getParameters()) {
                if (auto* p = dynamic_cast<juce::AudioProcessorParameterWithID*>(param)) {
                    if (p->paramID == paramId)
                        return dynamic_cast<juce::RangedAudioParameter*>(param);
                }
            }
        }
        return nullptr;
    }

    juce::AudioProcessorGraph& graph;
    juce::AudioProcessorGraph::NodeID nodeId;
    juce::String paramId;
    float oldValue;
    float newValue;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParameterChangeAction)
};

/**
 * @class MixerPanLawAction
 * @brief Undoable action for the project's mixer-pan-law setting (docs/mixer/mixer.md#pan-law).
 *
 * Same firstPerform-skips-the-already-applied-edit shape as ParameterChangeAction, but the payload
 * is a plain enum written through a caller-supplied setter rather than a graph parameter -- there is
 * no node to look up, so perform()/undo() can never fail to find their target.
 */
class MixerPanLawAction : public juce::UndoableAction {
public:
    MixerPanLawAction(std::function<void(synth::MixerPanLaw)> apply, synth::MixerPanLaw before,
                      synth::MixerPanLaw after)
        : apply(std::move(apply))
        , before(before)
        , after(after) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        apply(after);
        return true;
    }

    bool undo() override {
        apply(before);
        return true;
    }

    int getSizeInUnits() override { return 1; }

private:
    std::function<void(synth::MixerPanLaw)> apply;
    synth::MixerPanLaw before;
    synth::MixerPanLaw after;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerPanLawAction)
};

/**
 * @class PositionChangeAction
 * @brief Undoable action for module position changes on the canvas.
 */
class PositionChangeAction : public juce::UndoableAction {
public:
    PositionChangeAction(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId, int oldX, int oldY,
                         int newX, int newY, std::function<void()> postRestore)
        : graph(graph)
        , nodeId(nodeId)
        , oldX(oldX)
        , oldY(oldY)
        , newX(newX)
        , newY(newY)
        , postRestore(postRestore) {}

    bool perform() override {
        // Skip the first perform() since the position was already changed
        // by the user dragging on the canvas.
        if (firstPerform) {
            firstPerform = false;
            return true;
        }

        // On redo: apply new position
        return applyPosition(newX, newY);
    }

    bool undo() override {
        // On undo: apply old position
        return applyPosition(oldX, oldY);
    }

    int getSizeInUnits() override {
        return 64; // Small fixed size for position changes
    }

private:
    bool applyPosition(int x, int y) {
        if (auto* node = graph.getNodeForId(nodeId)) {
            node->properties.set("x", x);
            node->properties.set("y", y);
        }
        if (postRestore)
            postRestore();
        return true; // Always return true — node may not exist after structural undo
    }

    juce::AudioProcessorGraph& graph;
    juce::AudioProcessorGraph::NodeID nodeId;
    int oldX, oldY, newX, newY;
    std::function<void()> postRestore;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PositionChangeAction)
};

// =============================================================================

namespace {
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

bool AppUndoManager::performAction(juce::UndoableAction* action) {
    ++editSerial_;
    const undo_size::KnownSizes known([this](const void* id) { return graphSnapshots_.knownSize(id); });
    return undoManager.perform(action);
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

void AppUndoManager::recordStructuralChange(juce::AudioProcessorGraph& graph, std::function<void()> mutation) {
    auto beforeState = captureGraph(graph);

    beginTransaction();

    mutation();

    auto afterState = captureGraph(graph);

    performAction(createGraphSnapshotAction(graph, beforeState, afterState));
}

void AppUndoManager::recordParameterChange(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                                           const juce::String& paramId, float oldValue, float newValue) {
    // The firstPerform flag will skip the first perform() since the parameter
    // was already changed by the user.
    performAction(new ParameterChangeAction(graph, nodeId, paramId, oldValue, newValue));
}

void AppUndoManager::recordMixerPanLawChange(std::function<void(synth::MixerPanLaw)> apply, synth::MixerPanLaw before,
                                             synth::MixerPanLaw after) {
    if (before == after)
        return;
    // Same firstPerform convention as recordParameterChange above -- the caller already applied
    // `after` before calling this.
    performAction(new MixerPanLawAction(std::move(apply), before, after));
}

void AppUndoManager::recordPositionChange(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                                          int oldX, int oldY, int newX, int newY, std::function<void()> postRestore) {
    beginTransaction();

    // The firstPerform flag will skip the first perform() since the position
    // was already changed by the user dragging on the canvas.
    performAction(new PositionChangeAction(graph, nodeId, oldX, oldY, newX, newY, postRestore));
}

bool AppUndoManager::recordAIPatch(juce::AudioProcessorGraph& graph, const juce::String& actionName,
                                   std::function<bool()> mutation, std::function<void()> preRestore,
                                   std::function<void()> postRestore) {
    if (!mutation)
        return false;

    auto beforeState = captureGraph(graph);

    // The mutation performs the apply itself (including its own listener notifications). If the patch is
    // rejected the graph is untouched — return without pushing so the undo stack keeps no no-op entry.
    if (!mutation())
        return false;

    auto afterState = captureGraph(graph);

    beginTransaction(actionName);
    performAction(new SnapshotAction(
        beforeState, afterState, graph, preRestore, postRestore, [this] { fireBeforeRestore(); },
        [this] { fireAfterRestore(); }));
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
    return true;
}

void AppUndoManager::captureBeforeState(juce::AudioProcessorGraph& graph) { capturedBeforeState = captureGraph(graph); }

void AppUndoManager::pushSnapshotFromCapture(juce::AudioProcessorGraph& graph) {
    if (capturedBeforeState.isVoid())
        return;

    auto afterState = captureGraph(graph);

    if (!synth::sameJson(capturedBeforeState, afterState)) {
        beginTransaction();
        performAction(createGraphSnapshotAction(graph, capturedBeforeState, afterState));
    }

    capturedBeforeState = juce::var();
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
    performAction(createGraphSnapshotAction(graph, beforeState, afterState));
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
    return result;
}

bool AppUndoManager::recordTimelineChange(synth::TimelineDoc& doc, const std::function<void()>& mutation) {
    if (!mutation)
        return false;

    const juce::var beforeState = doc.toVar();

    mutation();

    const juce::var afterState = doc.toVar();

    if (synth::sameJson(beforeState, afterState))
        return false; // no-op mutation: don't create an undo step

    beginTransaction();
    performAction(new TimelineSnapshotAction(
        doc, beforeState, afterState, [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); },
        [this] { fireTracksLeaving(); }));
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
    performAction(new MidiRemoteSnapshotAction(doc, beforeJson, afterJson, std::move(postRestore)));
    return true;
}

bool AppUndoManager::recordCombinedChange(juce::AudioProcessorGraph& graph, synth::TimelineDoc& doc,
                                          const std::function<void()>& mutation) {
    if (!mutation)
        return false;

    beginTransaction();

    const juce::var graphBefore = captureGraph(graph);
    const juce::var timelineBefore = doc.toVar();

    mutation();

    const juce::var graphAfter = captureGraph(graph);
    const juce::var timelineAfter = doc.toVar();

    const bool graphChanged = !synth::sameJson(graphBefore, graphAfter);
    const bool timelineChanged = !synth::sameJson(timelineBefore, timelineAfter);

    if (!graphChanged && !timelineChanged)
        return false; // neither domain changed: no transaction pushed

    // Both perform() calls land in the same transaction (no beginNewTransaction between them), so a
    // single undo()/redo() reverts or re-applies whichever of the two actually changed, together.
    if (graphChanged)
        performAction(createGraphSnapshotAction(graph, graphBefore, graphAfter));
    if (timelineChanged)
        performAction(new TimelineSnapshotAction(
            doc, timelineBefore, timelineAfter, [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); },
            [this] { fireTracksLeaving(); }));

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
        performAction(createGraphSnapshotAction(graph, graphBefore, graphAfter));
    if (midiRemoteChanged)
        performAction(new MidiRemoteSnapshotAction(doc, midiRemoteBefore, midiRemoteAfter, postRestore));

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
            }));
    } else if (graphChanged) {
        performAction(createGraphSnapshotAction(graph, graphBefore, graphAfter));
    } else if (macrosChanged) {
        performAction(new MacroSnapshotAction(macros, macrosBefore, macrosAfter, [this, ge] {
            if (ge)
                refreshCanvasAfterRestore(*ge, idsBeforeRestore_);
        }));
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

    mutation();
    macros.pruneFaces();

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
            doc, timelineBefore, timelineAfter, [this] { fireBeforeRestore(); }, [this] { fireAfterRestore(); },
            [this] { fireTracksLeaving(); }));
    if (midiRemoteChanged)
        performAction(
            new MidiRemoteSnapshotAction(*midiRemoteDoc, midiRemoteBefore, midiRemoteAfter, midiRemotePostRestore));

    return true;
}
