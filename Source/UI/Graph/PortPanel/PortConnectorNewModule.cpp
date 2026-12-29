// PortConnectorNewModule.cpp -- a new module cabled to a jack, as one undo step: "New <module>" from the port panel's
// search (beside the jack's card, first compatible jack) and the list a cable released on empty canvas opens (at the
// drop point, on a named jack). A sibling of GraphEditor::addModulationSourceModule built on the same pieces.
// docs/layout/cables.md#port-connections-panel.

#include "PortConnector.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/LayoutUtil.h"

namespace synth::ui {

using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

constexpr int kBesideGap = 24; // px between the card and the module made for it
constexpr int kDropRise = 40;  // px the card's top sits above the drop point, so its jacks land near the pointer

// The first visible jack of `module` that can take a cable from `from`; -1 when none.
int firstJackFor(const ModuleBase& module, const PortRef& from) {
    if (from.isMidi)
        return (from.isInput ? module.producesMidi() : module.acceptsMidi())
                   ? juce::AudioProcessorGraph::midiChannelIndex
                   : -1;
    const bool wantInput = !from.isInput;
    const int count = wantInput ? module.getVisibleInputPortCount() : module.getVisibleOutputPortCount();
    for (int i = 0; i < count; ++i) {
        // A parameter CV or a detector key is reached through a knob or by hand, never as a module's first jack.
        bool signalJack = false;
        for (const auto& t : module.getJackTargets(i, wantInput))
            signalJack = signalJack || t.role == PortRole::Audio || t.role == PortRole::Pitch ||
                         t.role == PortRole::Gate || t.role == PortRole::Other;
        if (signalJack)
            return i;
    }
    return -1;
}

// To the right of the card for a cable leaving an output (the new module is where it goes), to its left for an input;
// the other side when there is no room.
juce::Point<int> besideCard(juce::Rectangle<int> card, juce::Point<int> size, bool toTheRight) {
    if (card.isEmpty())
        return {LayoutUtil::kArrangeOriginX, LayoutUtil::kArrangeOriginY};
    const juce::Point<int> right{card.getRight() + kBesideGap, card.getY()};
    const juce::Point<int> left{card.getX() - kBesideGap - size.x, card.getY()};
    if (toTheRight)
        return right;
    return left.x >= LayoutUtil::kArrangeOriginX ? left : right;
}

// The card's near edge at the drop point: its left for a cable leaving an output, its right for one leaving an input.
juce::Point<int> atDropPoint(juce::Point<int> drop, juce::Point<int> size, bool fromInput) {
    return {juce::jmax(0, fromInput ? drop.x - size.x : drop.x), juce::jmax(0, drop.y - kDropRise)};
}

} // namespace

int PortConnector::jackForPortName(const ModuleBase& module, const juce::String& port, bool wantInput, bool isMidi) {
    if (isMidi)
        return (wantInput ? module.acceptsMidi() : module.producesMidi()) ? juce::AudioProcessorGraph::midiChannelIndex
                                                                          : -1;
    const int count = wantInput ? module.getVisibleInputPortCount() : module.getVisibleOutputPortCount();
    for (int i = 0; i < count; ++i) {
        if (port == "Audio") {
            for (const auto& t : module.getJackTargets(i, wantInput))
                if (t.role == PortRole::Audio)
                    return i;
        } else if ((wantInput ? module.getInputPortLabel(i) : module.getOutputPortLabel(i)) == port) {
            return i;
        }
    }
    if (wantInput)
        for (const auto& t : module.getModulationTargets())
            if (t.name == port)
                return module.mapInputChannel(t.channelIndex).visibleJackIndex;
    return -1;
}

int PortConnector::firstCompatibleJack(const juce::String& typeName, const PortRef& jack) {
    auto probe = synth::AIStateMapper::createModule(typeName);
    auto* module = dynamic_cast<ModuleBase*>(probe.get());
    return module != nullptr ? firstJackFor(*module, jack) : -1;
}

NodeID PortConnector::addModuleAndConnect(GraphEditor& editor, const PortRef& jack, const juce::String& typeName,
                                          std::optional<DropTarget> drop, juce::Rectangle<int> growFrom) {
    auto& graph = editor.audioEngine.getGraph();
    auto* anchor = graph.getNodeForId(jack.node);
    if (anchor == nullptr || GraphEditor::isSingletonIOModule(typeName))
        return {};
    auto processor = synth::AIStateMapper::createModule(typeName);
    if (processor == nullptr)
        return {};
    editor.applyDefaultDualIOForNewModule(*processor, typeName);
    auto* moduleBase = dynamic_cast<ModuleBase*>(processor.get());
    int newJack = -1;
    if (moduleBase != nullptr)
        newJack = drop ? jackForPortName(*moduleBase, drop->port, !jack.isInput, jack.isMidi)
                       : firstJackFor(*moduleBase, jack);
    if (newJack < 0)
        return {};
    // A drop joins the macro border it lands in; the panel's new module joins the macro of the jack it comes from.
    juce::String macroId;
    if (drop)
        macroId = editor.macroController_.macroHullAt(drop->canvasPos);
    else if (const auto* macro = editor.macros.findByMember(synth::AIStateMapper::ensureNodeUuid(anchor)))
        macroId = macro->id;

    NodeID created;
    auto proc = std::make_shared<std::unique_ptr<juce::AudioProcessor>>(std::move(processor));
    auto mutation = [&editor, &graph, &created, proc, jack, typeName, macroId, newJack, drop, growFrom] {
        // The hull the module is about to join is where it should land, not an obstacle (resolvePlacement).
        juce::ScopedValueSetter<juce::String> joinScope(editor.macroDragJoinId_, macroId);
        const auto hullsBefore = editor.snapshotPaintedHulls();
        {
            CardGlideAnimator::Scope glide(editor.cardGlide_); // the card grows in; its cable is held until then
            auto node = graph.addNode(std::move(*proc));
            if (node == nullptr)
                return;
            created = node->nodeID;
            const auto uuid = synth::AIStateMapper::ensureNodeUuid(node.get());

            // Two passes, like a library drop: an estimated size places the node before its card exists, then the real
            // card's size re-resolves it. Final at once (nothing was dragged), before the cable reads the positions.
            const auto estimate = GraphEditor::estimateModuleSize(typeName);
            auto* anchorCard = editor.moduleComponentFor(jack.node);
            const auto desired =
                drop ? atDropPoint(drop->canvasPos, estimate, jack.isInput)
                     : besideCard(anchorCard != nullptr ? anchorCard->getBounds() : juce::Rectangle<int>{}, estimate,
                                  /*toTheRight=*/!jack.isInput);
            // A card dropped inside a macro lands where it was dropped; the macro then makes room.
            const bool asDropped = drop.has_value() && macroId.isNotEmpty();
            const auto initial = asDropped ? synth::LayoutUtil::snap(desired)
                                           : editor.resolvePlacement(desired, estimate.x, estimate.y, NodeID{});
            node->properties.set("x", initial.x);
            node->properties.set("y", initial.y);
            editor.updateComponents();
            if (auto* comp = editor.moduleComponentFor(created)) {
                if (drop)
                    comp->setTopLeftPosition(
                        atDropPoint(drop->canvasPos, {comp->getWidth(), comp->getHeight()}, jack.isInput));
                if (!asDropped)
                    comp->setTopLeftPosition(
                        editor.resolvePlacement(comp->getPosition(), comp->getWidth(), comp->getHeight(), created));
                editor.updateModulePosition(comp);
                editor.cardGlide_.noteEnterFrom(comp, created.uid, growFrom);
            }
            // Joined before the cable, so both ends are in the same macro and no port is minted for it.
            if (macroId.isNotEmpty())
                editor.macroController_.addSelectionToMacro(macroId, {uuid}, /*recordUndo=*/false);
            if (macroId.isEmpty() || drop)
                editor.macroController_.makeRoomFor("n:" + juce::String((juce::int64)created.uid));

            const auto& src = jack.isInput ? PortRef{created, newJack, false, jack.isMidi} : jack;
            const auto& dst = jack.isInput ? jack : PortRef{created, newJack, true, jack.isMidi};
            connectJacks(editor, src.node, src.jack, dst.node, dst.jack, jack.isMidi, /*recordUndo=*/false);
            editor.reflowOutputDock();
            editor.updateComponents();
        }
        editor.glideHullsFrom(hullsBefore);
    };
    const auto before = editor.snapshotCablesForRetract();
    if (editor.undoManager != nullptr)
        editor.undoManager->recordGraphAndMacroChange(graph, editor.macros, mutation);
    else
        mutation();
    editor.repaintCanvas();
    editor.retractCablesGoneSince(before, /*growAdded=*/true);
    // A card pushed past the view would look like the pick did nothing: bring it in.
    if (auto* comp = editor.moduleComponentFor(created))
        if (const auto centre = comp->getBounds().getCentre().toFloat();
            !editor.getVisibleCanvasRect().contains(centre))
            editor.flyViewTo(centre);
    return created;
}

} // namespace synth::ui
