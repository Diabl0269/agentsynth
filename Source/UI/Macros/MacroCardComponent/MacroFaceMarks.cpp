// MacroFaceMarks.cpp -- what a face draws over its controls, per member node, as the member's module card does:
// modulation rings (UI/Graph/ModuleComponent/ModRingPaint.h), MIDI badges, the armed outline and automated markers
// (UI/MidiRemote/MidiLearnableRegistry.h). The card has no picture cache, so its rings are drawn in its paint and a
// ring step repaints only the ring's own box. docs/layout/macro-cards.md#a-folded-macro-with-a-face.
#include "MacroCardComponent.h"
#include "MacroFaceBodyHost.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModRingPaint.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotRingMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

namespace {

ModuleBase* moduleAt(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    auto* node = ui::SnapshotPanels::graphOf(editor).getNodeForId(id);
    return node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
}

// A control on an unselected tab draws no ring.
bool isShownOn(const juce::Component& c, const juce::Component& card) {
    for (const auto* p = &c; p != &card; p = p->getParentComponent())
        if (p == nullptr || !p->isVisible())
            return false;
    return true;
}

} // namespace

const MacroFaceBodyHost::Control* MacroFaceBodyHost::ringedControl(NodeID node, int channel) const {
    auto* module = moduleAt(editor_, node);
    if (module == nullptr)
        return nullptr;
    for (const auto& control : controls_) // a knob that only the snapshots move
        if (control.node == node && control.param != nullptr && ui::ringChannelOf(*control.param, false) == channel &&
            dynamic_cast<juce::Slider*>(control.widget) != nullptr && isShownOn(*control.widget, card_))
            return &control;
    for (const auto& target : module->getModulationTargets()) {
        if (target.channelIndex != channel)
            continue;
        const auto* param = module->parameterForModTarget(target);
        for (const auto& control : controls_)
            if (control.node == node && control.param != nullptr && control.param == param &&
                dynamic_cast<juce::Slider*>(control.widget) != nullptr && isShownOn(*control.widget, card_))
                return &control;
    }
    return nullptr;
}

const std::vector<ModulationDisplayInfo>& MacroFaceBodyHost::ringInfos() {
    ringInfos_.clear();
    for (const auto& info : editor_.getCachedModDisplayInfo())
        if (members_.count(info.destNodeID.uid) != 0)
            ringInfos_.push_back(info);
    if (const ui::SnapshotRingMotion motion(editor_); motion.movesAny())
        motion.addTo(ringInfos_, snapshotControls());
    return ringInfos_;
}

bool MacroFaceBodyHost::tickRings() {
    const auto& infos = ringInfos();
    const auto& hovered = editor_.getHoveredModTarget();
    auto* lf = dynamic_cast<theme::AppLookAndFeel*>(&card_.getLookAndFeel());
    bool repainted = false;
    for (auto& [uid, m] : members_) {
        m.fades->sync(infos, m.node);
        const int hoveredChannel = hovered.has_value() && hovered->nodeId == m.node ? hovered->channel : -1;
        for (const auto& step : m.fades->steps(infos, m.node, hoveredChannel)) {
            if (!step.repaint)
                continue;
            const auto* control = ringedControl(m.node, step.channel);
            if (control == nullptr)
                continue;
            const auto bounds = control->widget->getBounds();
            if (auto* fader = dynamic_cast<ui::CardFader*>(control->widget))
                card_.repaint(::detail::barDrawnBounds(*fader));
            else if (lf != nullptr)
                card_.repaint(::detail::ringDrawnBounds(
                    ::detail::modRingCentreFor(*static_cast<juce::Slider*>(control->widget), bounds.toFloat()),
                    ::detail::modRingRadiusFor(bounds.toFloat()), lf->getTheme().metrics));
            else
                card_.repaint(bounds.expanded(8));
            repainted = true;
        }
    }
    return repainted;
}

void MacroFaceBodyHost::paintRings(juce::Graphics& g) {
    auto* lf = dynamic_cast<theme::AppLookAndFeel*>(&card_.getLookAndFeel());
    if (lf == nullptr)
        return;
    const auto& infos = ringInfos();
    const auto& hovered = editor_.getHoveredModTarget();
    for (auto& [uid, m] : members_) {
        if (m.fades->drawsNothing())
            continue;
        for (const auto& ring : m.fades->rings(infos, m.node)) {
            const auto& info = ring.info;
            const auto* control = ringedControl(m.node, info.destChannelIndex);
            if (control == nullptr || !g.clipRegionIntersects(control->widget->getBounds().expanded(8)))
                continue;
            const ::detail::AlphaLayer layer(g, ring.alpha);
            auto& slider = *static_cast<juce::Slider*>(control->widget);
            // Where the knob stands: the blend moves a driven parameter's own value.
            const float base = ui::shownWhileDriven({control->widget, control->param, {}, false, m.node})
                                   .value_or(restingValueOf(*control->param));
            const bool isHovered =
                hovered.has_value() && hovered->nodeId == m.node && hovered->channel == info.destChannelIndex;
            if (auto* fader = dynamic_cast<ui::CardFader*>(control->widget))
                ::detail::paintFaderModulation(g, *fader, control->param, base,
                                               juce::jlimit(0.0f, 1.0f, base + info.modSignalValue),
                                               lf->getTheme().colors, info.modSignalValue >= 0.0f, isHovered);
            else
                ::detail::paintKnobRing(g, *lf, slider, slider.getBounds().toFloat(), info, base, isHovered);
        }
    }
}

void MacroFaceBodyHost::controlsNamed() {
    for (const auto& control : controls_)
        if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(control.widget))
            for (auto& [uid, m] : members_)
                m.registry.setBaseTooltip(*control.widget, client->getTooltip());
}

void MacroFaceBodyHost::refreshMarks() {
    const double now = ui::AutomatedMarkerFade::nowMs();
    bool automatedChanged = false;
    for (auto& [uid, m] : members_) {
        if (editor_.onQueryMidiMappingsForNode) {
            const auto mappings = editor_.onQueryMidiMappingsForNode(m.node);
            if (m.registry.refreshBadges([&mappings](const juce::String& paramId) {
                    const auto found = mappings.find(paramId);
                    return found != mappings.end() ? found->second : juce::String();
                }))
                card_.repaint();
        }
        if (editor_.onQueryAutomatedParamsForNode)
            automatedChanged = m.registry.refreshAutomated(editor_.onQueryAutomatedParamsForNode(m.node), now,
                                                           ui::prefersReducedMotion()) ||
                               automatedChanged;
    }
    if (!automatedChanged)
        return;
    if (ticker_ == nullptr)
        ticker_ = std::make_unique<ui::AutomatedMarkerTicker>(card_);
    const auto repaintMarkers = [this] {
        for (auto& [uid, m] : members_)
            m.registry.repaintAutomated(card_);
    };
    repaintMarkers();
    ticker_->run(repaintMarkers); // the ticker dies with this host, and its frames with it
}

void MacroFaceBodyHost::paintMarks(juce::Graphics& g, NodeID armedNode, const juce::String& armedParamId,
                                   double armedSinceMs) {
    for (auto& [uid, m] : members_) {
        m.registry.paintMidi(g, card_, m.node == armedNode ? armedParamId : juce::String(), armedSinceMs);
        m.registry.paintAutomated(g, card_);
    }
}

void MacroFaceBodyHost::repaintArmed(NodeID armedNode, const juce::String& armedParamId) {
    for (auto& [uid, m] : members_)
        if (m.node == armedNode)
            m.registry.repaintArmed(card_, armedParamId);
}

} // namespace synth
