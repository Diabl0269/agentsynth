// Concern: the Poly pill's click -> plan -> (question) -> one undo step -> feedback flow, and the join-on-first-cable
// rule. The graph change itself is synth::applyPolyVoiceGraph (Mixer/ChannelFlows/PolyVoiceGraph.cpp).
#include "PolyChainController.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/NewModulePlacement/NewModulePlacement.h"
#include <algorithm>

namespace synth::ui {

namespace {
using NodeID = juce::AudioProcessorGraph::NodeID;

bool isPolyMidiNode(juce::AudioProcessor* processor) {
    auto* module = dynamic_cast<ModuleBase*>(processor);
    return module != nullptr && module->getModuleType() == ModuleType::PolyMidi;
}

// The voice modules whose joined jack carries both legs while mono but only the left voices while poly: an
// Oscillator, a Wavetable and a VCA (their right leg is a block of its own, kRightBase).
bool joinedJackDropsRightLegWhenPoly(const ModuleBase& module) {
    const auto type = module.getModuleType();
    return module.hasDualIOParameter() && module.hasSplitBlockStereo() &&
           (type == ModuleType::Oscillator || type == ModuleType::Wavetable || type == ModuleType::VCA);
}

bool rightLegIsCabled(const ConnectionIndex& index, NodeID id, int rightLeg) {
    for (const auto& c : index.touching(id))
        if (!c.source.isMIDI() && ((c.source.nodeID == id && c.source.channelIndex == rightLeg) ||
                                   (c.destination.nodeID == id && c.destination.channelIndex == rightLeg)))
            return true;
    return false;
}

// Before a Poly ON flip: a mono module of `nodes` whose joined jack carries a cabled right leg splits its jacks, so
// the poly rewire has a Right jack to move that cable onto (the right voice blocks); joined, the right leg would be
// dropped and the track would play on the left only. Split as a track built poly is. Each card hears its dualIO change
// and re-pairs its cables (ModuleComponent::applyDualIOLayoutChange).
//
// The VCA splits before the instrument that feeds it: an instrument split first sums its new Right jack into the VCA's
// still-joined input as a second cable, which the VCA's own split then cannot move (its Right leg is already fed).
void splitJoinedJacksBeforePoly(juce::AudioProcessorGraph& graph, const std::vector<NodeID>& nodes) {
    const ConnectionIndex index(graph);
    std::vector<ModuleBase*> toSplit;
    for (const auto id : nodes) {
        auto* node = graph.getNodeForId(id);
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module == nullptr || module->isDualIO() || synth::isProcessorPoly(module) ||
            !joinedJackDropsRightLegWhenPoly(*module) || !rightLegIsCabled(index, id, module->rightAudioLegChannel()))
            continue;
        toSplit.push_back(module);
    }
    std::stable_partition(toSplit.begin(), toSplit.end(),
                          [](ModuleBase* module) { return module->getModuleType() == ModuleType::VCA; });
    for (auto* module : toSplit)
        if (auto* dual = findParameterByID(module, "dualIO"))
            dual->setValueNotifyingHost(1.0f);
}

// After a Poly OFF flip: a split Oscillator, Wavetable or VCA of `nodes` takes the jacks the preference gives a new
// module again, so a mono -> poly -> mono round trip lands on the layout it started from (and a track built poly
// under the joined preference gets the joined jacks a mono track has). The mono joined jack carries both legs.
void rejoinJacksAfterMono(GraphEditor& editor, const std::vector<NodeID>& nodes) {
    auto& graph = editor.getAudioEngine().getGraph();
    std::vector<juce::AudioProcessorParameter*> toJoin;
    for (const auto id : nodes) {
        auto* node = graph.getNodeForId(id);
        auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (module == nullptr || !module->isDualIO() || synth::isProcessorPoly(module) ||
            !joinedJackDropsRightLegWhenPoly(*module))
            continue;
        bool preferSplit = editor.getDefaultDualIOForNewModules();
        const auto& overrides = editor.getDualIOPerModuleOverrides();
        if (const auto found = overrides.find(module->getName()); found != overrides.end())
            preferSplit = found->second;
        if (preferSplit)
            continue;
        if (auto* dual = findParameterByID(module, "dualIO"))
            toJoin.push_back(dual);
    }
    for (auto* dual : toJoin)
        dual->setValueNotifyingHost(0.0f);
}
} // namespace

struct PolyChainController::Batch {
    std::vector<synth::PolyTrackRef> tracks;
    synth::ConnectionIndex index;
    synth::PolyTrackOwners owners;
    synth::PolyNodeFacts facts;
};

PolyChainController::PolyChainController(GraphEditor& editor)
    : editor_(editor) {}

PolyChainController::StateBatch::StateBatch(PolyChainController& controller)
    : controller_(controller) {
    ++controller_.batchDepth_;
}

PolyChainController::StateBatch::~StateBatch() {
    if (--controller_.batchDepth_ == 0)
        controller_.batch_.reset();
}

PolyChainController::~PolyChainController() { *alive_ = false; }

// The click. The plan is made now only to know whether to ask; the change re-plans nothing -- it applies the node set
// the user chose, and a node that vanished while the question was open is simply skipped by applyPolyVoiceGraph.
void PolyChainController::polyPillClicked(NodeID clicked, bool poly) { switchVoiceGraph(clicked, poly, true); }

void PolyChainController::trackPolyClicked(NodeID trackSource, bool poly) {
    switchVoiceGraph(trackSource, poly, false);
}

TrackPolyState PolyChainController::trackPolyState(NodeID trackSource) const {
    auto& graph = editor_.getAudioEngine().getGraph();
    if (graph.getNodeForId(trackSource) == nullptr)
        return TrackPolyState::none;
    if (batchDepth_ > 0 && batch_ == nullptr) {
        auto tracks = trackProvider ? trackProvider() : std::vector<synth::PolyTrackRef>{};
        synth::ConnectionIndex index(graph);
        auto owners = synth::polyTrackOwners(graph, index, tracks);
        batch_.reset(new Batch{std::move(tracks), std::move(index), std::move(owners)});
    }
    const auto plan = batch_ != nullptr ? synth::planPolyVoiceGraph(graph, trackSource, batch_->tracks, batch_->index,
                                                                    batch_->owners, &batch_->facts)
                                        : synth::planPolyVoiceGraph(graph, trackSource,
                                                                    trackProvider ? trackProvider()
                                                                                  : std::vector<synth::PolyTrackRef>{});
    int poly = 0;
    int mono = 0;
    for (const auto id : plan.thisTrackNodes) {
        auto* node = graph.getNodeForId(id);
        if (node == nullptr)
            continue;
        if (!(batch_ != nullptr ? batch_->facts.hasPoly(graph, id) : synth::hasPolyParameter(node->getProcessor())))
            continue;
        ++(synth::isProcessorPoly(node->getProcessor()) ? poly : mono);
    }
    if (poly == 0 && mono == 0)
        return TrackPolyState::none;
    return mono == 0 ? TrackPolyState::poly : poly == 0 ? TrackPolyState::mono : TrackPolyState::mixed;
}

// Direct Midi cables only: a Poly MIDI node in between has no Poly switch, so a chain it feeds is the poly chain.
std::optional<MonoNoteDestination> PolyChainController::monoNoteDestination(NodeID sequencer) const {
    auto& graph = editor_.getAudioEngine().getGraph();
    const synth::ConnectionIndex index(graph);
    for (const auto& connection : index.outOf(sequencer)) {
        if (connection.source.channelIndex != juce::AudioProcessorGraph::midiChannelIndex)
            continue;
        auto* node = graph.getNodeForId(connection.destination.nodeID);
        if (node == nullptr)
            continue;
        auto* processor = node->getProcessor();
        if (synth::hasPolyParameter(processor) && !synth::isProcessorPoly(processor))
            return MonoNoteDestination{node->nodeID, processor->getName()};
    }
    return std::nullopt;
}

// `includeStart`: the clicked module is switched even when the plan leaves it out (a pill's own module). A track's
// source node has no poly parameter, so it is not.
void PolyChainController::switchVoiceGraph(NodeID start, bool poly, bool includeStart) {
    auto& graph = editor_.getAudioEngine().getGraph();
    const auto tracks = trackProvider ? trackProvider() : std::vector<synth::PolyTrackRef>{};
    auto plan = synth::planPolyVoiceGraph(graph, start, tracks);
    if (includeStart && plan.thisTrackNodes.empty())
        plan.thisTrackNodes.push_back(start);

    if (plan.otherTrackNodes.empty()) {
        commit(plan.thisTrackNodes, poly);
        return;
    }

    std::weak_ptr<bool> alive = alive_;
    ask(plan, [this, alive, plan, poly](PolyChainChoice choice) {
        if (alive.expired() || choice == PolyChainChoice::cancel)
            return;
        auto nodes = plan.thisTrackNodes;
        if (choice == PolyChainChoice::includeConnectedTracks)
            nodes.insert(nodes.end(), plan.otherTrackNodes.begin(), plan.otherTrackNodes.end());
        commit(nodes, poly);
    });
}

// "This track only" is the first button, so Return picks it; the last button is Escape and answers 0, the same
// 1 / 2 / 0 mapping LookAndFeel_V2::createAlertWindow gives any three-button MessageBoxOptions.
void PolyChainController::ask(const synth::PolyVoiceGraphPlan& plan, std::function<void(PolyChainChoice)> answer) {
    PolyChainPrompt prompt;
    prompt.otherModuleCount = (int)plan.otherTrackNodes.size();
    prompt.trackNames = synth::describeTrackNames(plan.otherTrackNames);
    prompt.message = "This also changes " + juce::String(prompt.otherModuleCount) +
                     (prompt.otherModuleCount == 1 ? " module on " : " modules on ") + prompt.trackNames + ".";
    if (confirmForTest) {
        confirmForTest(prompt, std::move(answer));
        return;
    }
    auto options = juce::MessageBoxOptions()
                       .withIconType(juce::MessageBoxIconType::QuestionIcon)
                       .withTitle("Switch connected tracks too?")
                       .withMessage(prompt.message)
                       .withButton("This track only")
                       .withButton("Include connected tracks")
                       .withButton("Cancel")
                       .withAssociatedComponent(&editor_);
    juce::AlertWindow::showAsync(options, [answer = std::move(answer)](int result) {
        answer(result == 1   ? PolyChainChoice::thisTrackOnly
               : result == 2 ? PolyChainChoice::includeConnectedTracks
                             : PolyChainChoice::cancel);
    });
}

// ONE undo step for everything: the parameter flips (each card re-anchors its own cables as it hears them), the
// inserted or removed Poly MIDI node with its cables, and any macro membership. The pill's own attachment opens no
// gesture because the pill does not toggle itself (CardBody::installPolyPill), so no second or half step exists.
void PolyChainController::commit(const std::vector<NodeID>& nodes, bool poly) {
    auto& graph = editor_.getAudioEngine().getGraph();
    int changed = 0;
    auto change = [&] {
        synth::PolyVoiceGraphOptions options;
        options.macros = &editor_.getMacros();
        options.leavePolyMidiUnplaced = true;
        options.removeNodes = [this](const std::vector<NodeID>& ids) {
            editor_.removeNodesNow(ids, /*healChain=*/false, /*narrowDetach=*/false, /*closeHoles=*/false);
        };
        if (poly)
            splitJoinedJacksBeforePoly(graph, nodes);
        const auto result = synth::applyPolyVoiceGraph(graph, nodes, poly, options);
        if (!poly)
            rejoinJacksAfterMono(editor_, result.flipped);
        changed = (int)result.flipped.size();
        // Placed from the model (the inserted node has no card yet), then its card is built where it landed.
        synth::placeNewModulesBesideConnections(editor_, result.addedPolyMidi);
        editor_.updateComponents();
    };

    // The same bracket undo and redo use (AppUndoManager::applyHistoryStep): the card the click adds grows in, the one
    // it removes shrinks away, and the cables it adds or removes grow out of and pull back into their jacks, so a
    // Poly click moves like Cmd+Z of it does (docs/layout/undo-glide.md). The Scope outlives the change and closes
    // after it; reduced motion and Animations Off are decided inside the shared helpers. The cables are diffed after
    // the Scope has armed the card, as undo does: the Poly MIDI card grows in first and its cables then grow out of
    // its jacks; switching back pulls the cables in first and then shrinks the card (docs/layout/animation.md
    // "Cables after their card").
    const auto cablesBefore = editor_.snapshotCablesForRetract();
    const auto hullsBefore = editor_.snapshotPaintedHulls();
    {
        CardGlideAnimator::Scope glideScope(editor_.getCardGlide(), /*restore=*/true);
        auto* undo = editor_.getUndoManager();
        if (undo != nullptr)
            undo->recordGraphAndMacroChange(graph, editor_.getMacros(), change);
        else
            change();
    }
    editor_.retractCablesGoneSince(cablesBefore, /*growAdded=*/true);
    // After the cables, like undo: the border rides the card timeline, whose lead the cable motion sets.
    editor_.glideHullsFrom(hullsBefore);
    auto* undo = editor_.getUndoManager();
    announce(changed, poly, undo != nullptr ? undo->getEditSerial() : 0);
    if (onVoiceGraphChanged)
        onVoiceGraphChanged();
}

// Only a change that reached beyond the clicked module is worth a message: the pill itself already shows the click.
// The action undoes the step only while it is still the last thing done.
void PolyChainController::announce(int changed, bool poly, int editSerialAfter) {
    if (changed <= 1 || !showToast)
        return;
    std::weak_ptr<bool> alive = alive_;
    showToast(
        "Made " + juce::String(changed) + (poly ? " modules poly" : " modules mono"), "Undo",
        [this, alive, editSerialAfter] {
            if (alive.expired())
                return;
            if (auto* undo = editor_.getUndoManager(); undo != nullptr && undo->getEditSerial() == editSerialAfter)
                undo->undo();
        },
        "Undo this change");
}

bool PolyChainController::hasCables(NodeID node) const {
    for (const auto& c : editor_.getAudioEngine().getGraph().getConnections())
        if (c.source.nodeID == node || c.destination.nodeID == node)
            return true;
    return false;
}

// Decided from the state BEFORE the cable exists, for both ends at once, so the first cable of two fresh modules
// cannot make them chase each other. Only a module with no cables at all joins; one that already has any is left alone.
void PolyChainController::joinConnectedModules(NodeID source, NodeID destination) {
    if (suppressJoin_ > 0 || source == destination)
        return;
    auto& graph = editor_.getAudioEngine().getGraph();
    auto* sourceProcessor =
        graph.getNodeForId(source) != nullptr ? graph.getNodeForId(source)->getProcessor() : nullptr;
    auto* destProcessor =
        graph.getNodeForId(destination) != nullptr ? graph.getNodeForId(destination)->getProcessor() : nullptr;
    if (sourceProcessor == nullptr || destProcessor == nullptr)
        return;

    auto pushesPoly = [](juce::AudioProcessor* p) { return synth::isProcessorPoly(p) || isPolyMidiNode(p); };
    auto joinable = [&](juce::AudioProcessor* p, NodeID id) {
        return synth::hasPolyParameter(p) && !synth::isProcessorPoly(p) && !hasCables(id);
    };
    const bool sourceJoins = joinable(sourceProcessor, source) && pushesPoly(destProcessor);
    const bool destJoins = joinable(destProcessor, destination) && pushesPoly(sourceProcessor);
    if (sourceJoins)
        synth::setProcessorPoly(sourceProcessor, true);
    if (destJoins)
        synth::setProcessorPoly(destProcessor, true);
}

} // namespace synth::ui
