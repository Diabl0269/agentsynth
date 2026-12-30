// Which card a cable let go on a body lands on, the label while it hovers, and the connection or list on release.

#include "CableCardDrop.h"

#include "AudioEngine/AudioEngine.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "PortModuleMatch.h"
#include "PortPanelController.h"
#include "UI/Graph/CardOrder.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ProjectLoad/LoadRevealAnimator.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"

namespace synth::ui {

namespace {

bool contains(const juce::Component& c, juce::Point<int> screenPos) {
    return c.isVisible() && c.getLocalBounds().contains(c.getLocalPoint(nullptr, screenPos));
}

// The top card under the point, when a cable of this kind is over its body: not on a jack or knob, which take the
// cable themselves, and not a plugin's body, which opens the plugin's own parameter list for an output. Not on a
// Snapshots button or the open panel either: they offer the ring's inputs.
ModuleComponent* bodyUnder(GraphEditor& editor, const PortRef& from, juce::Point<int> screenPos) {
    if (const auto* panels = SnapshotPanels::of(editor); panels != nullptr && panels->covers(screenPos))
        return nullptr;
    for (auto* card : cardsTopDown(editor.getModuleComponents())) {
        if (!contains(*card, screenPos))
            continue;
        const auto local = card->getLocalPoint(nullptr, screenPos);
        if (card->getNodeId() == from.node || card->getPortForPoint(local).has_value())
            return nullptr;
        if (!from.isInput && !from.isMidi) {
            auto* hosted = dynamic_cast<HostedPluginModule*>(card->getModule());
            if (const auto* snapshots = card->getSnapshotsCard();
                snapshots != nullptr && snapshots->isOverButton(local))
                return nullptr;
            if ((hosted != nullptr && hosted->hasInstance()) || card->getModTargetPortForPoint(local).has_value())
                return nullptr;
        }
        if (auto* canvas = card->getParentComponent())
            for (auto* sibling : canvas->getChildren()) // a folded macro there has its own answer to a cable
                if (isFoldedMacroCard(*sibling) && contains(*sibling, screenPos))
                    return nullptr;
        return card;
    }
    return nullptr;
}

PortTargetModule moduleTargets(GraphEditor& editor, const PortRef& from, juce::AudioProcessorGraph::NodeID node) {
    for (auto& module : listPortTargets(editor, from))
        if (module.node == node)
            return module;
    return {};
}

juce::String labelFor(GraphEditor& editor, const PortRef& from, const ModuleComponent& card) {
    const auto module = moduleTargets(editor, from, card.getNodeId());
    const auto match = matchModule(editor, from, module);
    if (match.kind == ModuleMatch::Kind::Nothing && !module.targets.empty())
        return {}; // only its knobs take this cable: their own ring says so
    return moduleMatchLabel(editor, from, match, module.title);
}

} // namespace

CableCardDrop::CableCardDrop(GraphEditor& editor)
    : editor_(editor) {}

CableCardDrop::~CableCardDrop() = default;

std::optional<CableCardDrop::Request> CableCardDrop::at(ModuleComponent& source, int jack, bool isInput, bool isMidi,
                                                        juce::Point<int> screenPos) const {
    if (editor_.getLoadReveal().isBlockingEdits() || !contains(editor_, screenPos))
        return std::nullopt;
    // A jack's hit area reaches past its card's edge: a plain click there is not a drop.
    if (source.getPortForPoint(source.getLocalPoint(nullptr, screenPos)).has_value())
        return std::nullopt;
    const PortRef from{source.getNodeId(), isMidi ? juce::AudioProcessorGraph::midiChannelIndex : jack, isInput,
                       isMidi};
    const auto* card = bodyUnder(editor_, from, screenPos);
    // Dragging out of an input that already has a cable is picking that cable up, not starting a new one.
    if (card == nullptr || (isInput && !listPortConnections(editor_, from).empty()))
        return std::nullopt;
    return Request{from, card->getNodeId(), screenPos};
}

void CableCardDrop::dragMoved(ModuleComponent& source, int jack, bool isInput, bool isMidi,
                              juce::Point<int> screenPos) {
    const auto request = at(source, jack, isInput, isMidi, screenPos);
    if (!request.has_value()) {
        label_.hide();
        return;
    }
    // Asked on every mouse move, worked out once per card.
    if (!hovered_.has_value() || hovered_->node != request->node || !(hovered_->from == request->from)) {
        labelled_.clear();
        for (auto* card : editor_.getModuleComponents())
            if (card != nullptr && card->getNodeId() == request->node)
                labelled_ = labelFor(editor_, request->from, *card);
    }
    hovered_ = request;
    if (label_.getParentComponent() == nullptr)
        editor_.addChildComponent(label_);
    label_.toFront(false);
    label_.showAt(labelled_, editor_.getLocalPoint(nullptr, screenPos));
}

void CableCardDrop::dragEnded() {
    label_.hide();
    hovered_ = std::nullopt;
}

void CableCardDrop::land(const Request& request) {
    const auto match = matchModule(editor_, request.from, request.node);
    if (match.kind == ModuleMatch::Kind::Connect)
        editor_.getPortPanel().connect(request.from, match.target);
    if (match.kind != ModuleMatch::Kind::Choose)
        return;
    std::vector<PickChoice> rows;
    for (const auto& target : match.choices)
        rows.push_back({target.portName, target.connected});
    list_ = std::make_unique<PickChoiceList>(moduleChoiceHeader(editor_, request.from), std::move(rows));
    listFor_ = request;
    list_->onPick = [this, from = request.from, targets = match.choices](int index) {
        if (!editor_.getLoadReveal().refuseEdit())
            editor_.getPortPanel().connect(from, targets[(size_t)index]);
    };
    list_->showAt(editor_, editor_.getLocalPoint(nullptr, request.screenPos), /*closeOnPressOutside=*/true);
}

PickChoiceList* CableCardDrop::choiceList() const noexcept {
    return list_ != nullptr && !list_->isClosing() ? list_.get() : nullptr;
}

void CableCardDrop::tick() {
    if (list_ == nullptr)
        return;
    if (list_->isGone()) {
        list_.reset();
        listFor_ = std::nullopt;
        return;
    }
    auto& graph = editor_.getAudioEngine().getGraph();
    if (listFor_.has_value() && !list_->isClosing() &&
        (graph.getNodeForId(listFor_->node) == nullptr || graph.getNodeForId(listFor_->from.node) == nullptr))
        list_->dismiss();
}

} // namespace synth::ui
