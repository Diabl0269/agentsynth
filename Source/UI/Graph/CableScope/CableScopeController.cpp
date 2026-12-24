// CableScopeController.cpp -- see CableScopeController.h.
//
// Everything that hides the scope is read on the tick rather than pushed by each gesture: the hovered cable, the
// panel's highlight, the canvas transform and the cables on show. A press is the one push, since a drag sends no
// mouseMove and leaves the hovered cable set. After a press, a pan or a zoom the pointer may stand on another cable
// than the one the canvas last resolved, so nothing shows again before the next mouseMove.
#include "UI/Graph/CableScope/CableScopeController.h"

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/CableProbe.h"
#include "UI/Graph/CableScope/CableScopePopup.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorCableCurveChips.h"
#include "UI/Graph/PortPanel/PortConnectionList.h"
#include "UI/Graph/PortPanel/PortConnectionsPanel.h"
#include "UI/Graph/PortPanel/PortPanelController.h"

namespace synth::ui {

CableScopeController::CableScopeController(GraphEditor& editor, juce::Component& content, AudioEngine& engine)
    : nowMs([] { return juce::Time::getMillisecondCounterHiRes(); })
    , editor_(editor)
    , content_(content)
    , engine_(engine) {}

CableScopeController::~CableScopeController() { engine_.unwatchCable(); }

void CableScopeController::pointerMoved(juce::Point<int> pos, const std::optional<VisibleCable>& cable) {
    pointer_ = pos;
    const bool onChip = editor_.getTooltip() != cable_curve_chips::canvasHintTooltip();
    pointerLive_ = !onChip;
    if (!cable.has_value() || onChip || !tapFor(engine_, *cable).has_value())
        return;
    editor_.setTooltip({});
    if (popup_ != nullptr && popup_->isShown() && current_ == cable->id)
        popup_->setBounds(CableScopePopup::placeAt(pos, editor_.getLocalBounds()));
}

void CableScopeController::pressed() {
    pointerLive_ = false;
    drop();
}

void CableScopeController::drop() {
    if (!current_.has_value())
        return;
    current_.reset();
    engine_.unwatchCable(); // the last picture stands while the box fades
    if (popup_ != nullptr)
        popup_->setShown(false);
}

bool CableScopeController::viewMoved() {
    const auto now = content_.getTransform();
    const bool moved = now != view_;
    view_ = now;
    return moved;
}

// The panel's highlight wins: it is the cable its row speaks about, whatever the pointer rests on. A modal window (a
// menu, a dialog) owns the pointer, but the panel may be one itself, so that rule is the pointer's alone.
std::optional<CableScopeController::Target> CableScopeController::findTarget(const std::optional<CableId>& hovered) {
    std::optional<CableId> id = editor_.getPortPanel().highlightedCable();
    const bool fromPanel = id.has_value();
    if (!fromPanel && pointerLive_ && juce::Component::getCurrentlyModalComponent() == nullptr)
        id = hovered;
    if (!id.has_value())
        return std::nullopt;
    for (const auto& cable : editor_.buildVisibleCables())
        if (cable.id == *id)
            return Target{cable, fromPanel};
    return std::nullopt;
}

// The probe is aimed one tick after the pointer came to a cable, not at once: a sweep over many cables aims at none,
// and by the time the box fades in an audio cable's ring is full (a slow one fills over its 2 s in view). While the box
// still fades out from another cable nothing is aimed, so it never shows the next cable's signal under the last one's
// name.
void CableScopeController::tick(const std::optional<CableId>& hovered) {
    if (viewMoved()) {
        pointerLive_ = false;
        drop();
    }
    const auto target = findTarget(hovered);
    if (!target.has_value()) {
        drop();
        return;
    }
    if (current_ != target->cable.id) {
        drop();
        current_ = target->cable.id;
        since_ = nowMs();
        return;
    }
    if (popup_ != nullptr && popup_->isVisible() && !popup_->isShown())
        return;
    const auto tap = tapFor(engine_, target->cable);
    if (!tap.has_value() || !engine_.watchCable(*tap)) {
        if (popup_ != nullptr)
            popup_->setShown(false);
        return;
    }
    if (nowMs() - since_ >= kShowDelayMs && (popup_ == nullptr || !popup_->isShown()))
        show(*target);
}

void CableScopeController::show(const Target& target) {
    if (popup_ == nullptr) {
        popup_ = std::make_unique<CableScopePopup>(engine_.getCableProbe().ring());
        editor_.addChildComponent(*popup_);
    }
    const juce::AudioProcessorGraph::NodeID source{target.cable.id.srcUid};
    int jack = target.cable.id.srcPort;
    if (auto* node = engine_.getGraph().getNodeForId(source))
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            jack = module->mapOutputChannel(jack).visibleJackIndex;
    popup_->setCaption(portTitle(editor_, {source, jack, false, false}));
    popup_->setBounds(target.fromPanel ? placeOnWire(target.cable)
                                       : CableScopePopup::placeAt(pointer_, editor_.getLocalBounds()));
    popup_->toFront(false);
    popup_->setShown(true);
}

// With no pointer to stand beside, the box stands on the wire: at its middle, or the nearest spot along it that shows.
juce::Rectangle<int> CableScopeController::placeOnWire(const VisibleCable& cable) const {
    juce::Rectangle<int> panelBounds;
    if (auto* panel = editor_.getPortPanel().getPanel())
        if (auto* window = panel->getTopLevelComponent(); window != nullptr && window != editor_.getTopLevelComponent())
            panelBounds = editor_.getLocalArea(nullptr, window->getScreenBounds());
    const auto wire = GraphEditor::buildCablePath(cable.p1, cable.p2);
    std::vector<juce::Point<int>> spots;
    for (const float t : {0.5f, 0.6f, 0.4f, 0.7f, 0.3f, 0.8f, 0.2f, 0.9f, 0.1f})
        spots.push_back(editor_.getLocalPoint(&content_, wire.getPointAlongPath(wire.getLength() * t)).roundToInt());
    return CableScopePopup::placeAlong(spots, editor_.getLocalBounds(), panelBounds);
}

// One drawn cable can stand for several raw channels: a poly bus (its voices sit on consecutive channels) and a fan or
// stereo pair drawn as its head edge. For the latter the legs come from the same rule that made the connection
// (resolvePolyLink), kept only while the graph still has them.
std::optional<synth::CableTap> CableScopeController::tapFor(AudioEngine& engine, const VisibleCable& cable) {
    if (cable.signal == CableSignal::Midi)
        return std::nullopt;
    auto& graph = engine.getGraph();
    using NodeID = juce::AudioProcessorGraph::NodeID;
    const auto moduleAt = [&](std::uint32_t uid) -> ModuleBase* {
        auto* node = graph.getNodeForId(NodeID{uid});
        return node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    };
    synth::CableTap tap;
    tap.slow = cable.signal != CableSignal::Audio;
    if (cable.kind == VisibleCable::Kind::AttenuverterChain) {
        tap.nodeUid = cable.id.attenUid; // what arrives, after the amount and the curve
        return moduleAt(tap.nodeUid) != nullptr ? std::optional(tap) : std::nullopt;
    }
    auto* source = moduleAt(cable.id.srcUid);
    if (source == nullptr)
        return std::nullopt;
    tap.nodeUid = cable.id.srcUid;
    tap.firstChannel = cable.id.srcPort;
    if (cable.kind == VisibleCable::Kind::ModRouting) {
        tap.channelCount = juce::jmax(1, cable.voiceCount);
        return tap;
    }
    const auto* dest = moduleAt(cable.id.dstUid);
    const auto link = GraphEditor::resolvePolyLink(
        source, source->mapOutputChannel(cable.id.srcPort).visibleJackIndex, dest,
        dest != nullptr ? dest->mapInputChannel(cable.id.dstPort).visibleJackIndex : cable.id.dstPort);
    if (link.sourceStride > 0 && link.sourceChannel(0) == cable.id.srcPort) {
        tap.channelStride = link.sourceStride;
        const NodeID from{cable.id.srcUid}, to{cable.id.dstUid};
        while (tap.channelCount < link.voiceCount && graph.isConnected({{from, link.sourceChannel(tap.channelCount)},
                                                                        {to, link.destChannel(tap.channelCount)}}))
            ++tap.channelCount;
    }
    return tap;
}

} // namespace synth::ui
