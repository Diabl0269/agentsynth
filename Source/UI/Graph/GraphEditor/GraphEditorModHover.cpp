// GraphEditorModHover.cpp -- re-anchoring a cable's destination endpoint onto its
// target knob's modulation-ring landing point (docs/layout/cables.md#knob-landing),
// and the two-directional hover correlation between a cable and the knob it lands on
// (docs/modules/modulation.md#modulation-rings-on-knobs). GraphEditor is declared in GraphEditor.h;
// sibling GraphEditor*.cpp files in this directory hold the rest of the class.

#include "AudioEngine/AudioEngine.h"
#include "GraphEditor.h"
#include "GraphEditorPaintMemo.h"

#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"

#include <map>
#include <set>
#include <unordered_map>

// The ModuleComponent hosting a given graph node, or nullptr if none exists right now (a routing to
// a node whose card hasn't been created/synced yet -- transient during a graph rebuild). One node
// lookup plus one pass over the cards; the re-anchor pass below builds its own map instead, since it
// asks once per cable.
ModuleComponent* GraphEditor::moduleComponentForNode(juce::AudioProcessorGraph::NodeID id) {
    ++graph_editor_paint::workCounters().nodeScans;
    auto* node = audioEngine.getGraph().getNodeForId(id);
    if (node == nullptr)
        return nullptr;
    for (auto* comp : content.getModules())
        if (comp != nullptr && comp->getModule() == node->getProcessor())
            return comp;
    return nullptr;
}

void GraphEditor::endPluginAddingControls(juce::AudioProcessorGraph::NodeID nodeId) {
    if (auto* card = moduleComponentForNode(nodeId))
        card->setPluginTouchToAdd(false);
}

// For every cable (every KIND, not just AttenuverterChain -- once a knob-bound jack's
// gutter dot is hidden, ANY routing landing on it -- DirectCV, PolyBus or AttenuverterChain --
// lands on the knob, since there is no gutter position left for it to draw at; portPos
// (GraphEditorCables.cpp) already resolves this through ModuleComponent::getPortCenter's own
// knob-redirect, so cable.p2 is normally already correct by the time this runs), ask the
// destination card whether its logical destination channel (cable.destChannel, a RAW channel)
// resolves to a bound, visible knob; if so, re-anchor cable.p2 onto that knob's ring-landing point
// (canvas space, defensively recomputed here too -- cheap, and the one source of truth either way)
// and mark landsOnKnob so paint can draw the landing dot (GraphEditorCables.cpp's
// paintOverChildren). A hidden-page knob (sliderIndexForModTarget says -1) keeps the gutter jack pass 1/2 already
// gave it, unless its target is knob-only: that cable has no jack, so it parks (ModuleComponent::parkedCableEnd).
// Runs on every cable rebuild (each 30 Hz tick and each glide frame), so the node -> card lookup is
// one map built here in O(nodes + cards): a per-cable moduleComponentForNode() made this pass
// O(cables x cards) and dominated the tick on a many-track project.
void GraphEditor::reanchorCablesToKnobTargets(std::vector<VisibleCable>& cables) {
    std::unordered_map<const juce::AudioProcessor*, ModuleComponent*> compForProcessor;
    for (auto* comp : content.getModules())
        if (comp != nullptr)
            compForProcessor.emplace(comp->getModule(), comp);
    std::unordered_map<uint32_t, ModuleComponent*> compForNode;
    for (auto* node : audioEngine.getGraph().getNodes())
        if (auto it = compForProcessor.find(node->getProcessor()); it != compForProcessor.end())
            compForNode.emplace(node->nodeID.uid, it->second);

    // A cable whose knob-only target is out of view (an unselected tab, an unpicked pad) parks on the tab button or pad
    // tile that brings the knob back; the parked targets sharing one tab or tile are ranked by channel so each cable
    // keeps an end of its own.
    std::map<ModuleComponent*, std::map<int, std::set<int>>> parked;
    for (auto& cable : cables) {
        const auto found = compForNode.find(cable.destNodeId);
        if (found == compForNode.end())
            continue;
        auto* dstComp = found->second;
        auto anchor = dstComp->getModTargetKnobAnchor(cable.destChannel);
        if (!anchor.has_value()) {
            if (const int slot = dstComp->parkedCableSlot(cable.destChannel); slot >= 0)
                parked[dstComp][slot].insert(cable.destChannel);
            continue;
        }
        cable.p2 = dstComp->getBounds().getPosition().toFloat() + *anchor;
        cable.landsOnKnob = true;
    }
    // Where each card's parked dots stand, so a tab title moves aside only for a dot on its tab (and back, when the
    // dot goes). Cards with none are told too, once, so a dot that left releases its title.
    std::map<ModuleComponent*, std::vector<juce::Point<float>>> dotsOn;
    const auto tellTabs = [&] {
        for (auto* comp : content.getModules())
            if (comp != nullptr && comp->getCardBody() != nullptr) {
                const auto at = dotsOn.find(comp);
                comp->getCardBody()->setParkedTabDots(at == dotsOn.end() ? std::vector<juce::Point<float>>{}
                                                                         : at->second);
            }
    };
    if (parked.empty()) {
        tellTabs();
        return;
    }
    for (auto& cable : cables) {
        const auto found = compForNode.find(cable.destNodeId);
        if (found == compForNode.end() || parked.count(found->second) == 0)
            continue;
        auto* dstComp = found->second;
        const int slot = dstComp->parkedCableSlot(cable.destChannel);
        if (slot < 0)
            continue;
        const auto& channels = parked[dstComp][slot];
        const auto at = channels.find(cable.destChannel);
        if (at == channels.end())
            continue;
        const int rank = (int)std::distance(channels.begin(), at);
        if (const auto end = dstComp->parkedCableEnd(cable.destChannel, rank)) {
            cable.p2 = dstComp->getBounds().getPosition().toFloat() + *end;
            cable.parkedEnd = true;
            if (const auto* snapshots = dstComp->getSnapshotsCard())
                cable.endsOnSnapshotsButton = snapshots->isSnapChannel(cable.destChannel);
            dotsOn[dstComp].push_back(*end);
        }
    }
    tellTabs();
}

// Sets/clears the shared hover-correlation target (see the HoveredModTarget doc comment in
// GraphEditor.h) and repaints exactly the card(s) whose ring treatment that changes -- the OLD
// target's card (if the highlight is going away or moving elsewhere) and the NEW one -- never the
// whole canvas. repaintCanvas() still runs afterwards for the cable side of the correlation (the
// cable paint loop reads getHoveredModTarget() every frame, same as hoveredCableId).
void GraphEditor::setHoveredModTarget(std::optional<HoveredModTarget> target) {
    if (hoveredModTarget_ == target)
        return;

    auto repaintTargetCard = [this](const std::optional<HoveredModTarget>& t) {
        if (!t.has_value())
            return;
        if (auto* comp = moduleComponentForNode(t->nodeId))
            comp->repaint();
        else if (auto* snapshots = canvasMemo_->snapshotPanels().cardFor(t->nodeId); // a macro's own ring
                 snapshots != nullptr)
            snapshots->repaintPanel();
    };
    repaintTargetCard(hoveredModTarget_);
    hoveredModTarget_ = target;
    repaintTargetCard(hoveredModTarget_);

    repaintCanvas();
}

bool GraphEditor::isCableHovered(const VisibleCable& cable) const {
    // A cable under the pointer is the only one lit: its own hover also names its knob as the hovered target, which
    // must not light the other cables landing on the same knob.
    if (hoveredCableId.has_value())
        return *hoveredCableId == cable.id;
    return cable.landsOnKnob && hoveredModTarget_.has_value() &&
           hoveredModTarget_->nodeId == juce::AudioProcessorGraph::NodeID{cable.destNodeId} &&
           hoveredModTarget_->channel == cable.destChannel;
}
