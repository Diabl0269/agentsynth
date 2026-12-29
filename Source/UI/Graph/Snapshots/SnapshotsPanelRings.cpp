// SnapshotsPanelRings.cpp -- the marks on the snapshot panel's own knobs: modulation rings, modulation dots with their
// Tab stops, the landing dots of their cables, MIDI badges and automated markers, all drawn as on a card's knobs.
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotsCard.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/ModRingPaint.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

bool SnapshotsPanel::isKnobShown(int axis) const { return (axis == 2 ? *depthFade_ : *knobFade_).isShown(); }

ModDotButton* SnapshotsPanel::modDotButton(int axis) const {
    auto* dot = dots_[(size_t)axis].get();
    return dot != nullptr && dot->isVisible() ? dot : nullptr;
}

void SnapshotsPanel::setDropAxis(int axis) {
    if (std::exchange(dropAxis_, axis) != axis)
        repaint();
}

/** Where a cable on the knob ends, in the panel: the card answers it, so the wire and its dot cannot disagree. */
juce::Point<float> SnapshotsPanel::landingPoint(int axis) const {
    const auto& card = owner_.card();
    const auto onCard = card.getModTargetKnobAnchor(owner_.snapshots().channelFor(axis)).value_or(juce::Point<float>());
    return onCard + (card.getPosition() - getPosition()).toFloat();
}

void SnapshotsPanel::syncModDots() {
    auto& editor = owner_.editor();
    const auto node = owner_.card().getNodeId();
    juce::String signature;
    for (int axis = 0; axis < kAxes; ++axis) {
        auto& dot = dots_[(size_t)axis];
        const int channel = owner_.snapshots().channelFor(axis);
        const int count =
            alive_ && owner_.isOpen() && isKnobShown(axis) ? editor.getModDot().knobSourceCount(node, channel) : 0;
        signature << count << ' ';
        if (count == 0) {
            if (dot != nullptr && dot->isVisible())
                dot->setVisible(false);
            continue;
        }
        if (dot == nullptr) {
            dot = std::make_unique<ModDotButton>(channel, *knobs_[(size_t)axis]);
            dot->onStep = [this, axis, channel](float delta) {
                owner_.editor().getModDot().step(owner_.card().getNodeId(), channel, *knobs_[(size_t)axis], delta);
            };
            dot->onActivate = [this, axis, channel] {
                if (auto& click = owner_.editor().getModDot().onModDotClicked)
                    click(owner_.card().getNodeId(), channel, *dots_[(size_t)axis]);
            };
            addChildComponent(*dot);
        }
        const auto name = params_[(size_t)axis]->getName(100);
        dot->setTitle(name + " modulation, " + juce::String(count) + (count == 1 ? " source" : " sources"));
        auto tip = "Modulation sources for " + name;
        if (editor.getDoubleClickPortDisconnectEnabled())
            tip += ". Double-click to remove";
        dot->setTooltip(tip);
        const auto at = landingPoint(axis);
        const auto centre = at.roundToInt();
        dot->setBounds(juce::Rectangle<int>(ModDotButton::kSize, ModDotButton::kSize).withCentre(centre));
        dot->setDotOffset(at - centre.toFloat());
        dot->setVisible(true);
    }
    if (std::exchange(dotSignature_, signature) != signature)
        repaint();
}

bool SnapshotsPanel::tickRings() {
    if (!alive_)
        return false;
    auto& editor = owner_.editor();
    const auto node = owner_.card().getNodeId();
    const auto& infos = editor.getCachedModDisplayInfo();
    const auto& hovered = editor.getHoveredModTarget();
    const auto& theme = synth::theme::themeOf(*this);
    rings_.sync(infos, node);
    bool repainted = false;
    for (const auto& step :
         rings_.steps(infos, node, hovered.has_value() && hovered->nodeId == node ? hovered->channel : -1)) {
        if (!step.repaint)
            continue;
        for (int axis = 0; axis < kAxes; ++axis) {
            if (owner_.snapshots().channelFor(axis) != step.channel || !isKnobShown(axis))
                continue;
            const auto& knob = *knobs_[(size_t)axis];
            const auto bounds = knob.getBounds().toFloat();
            repaint(::detail::ringDrawnBounds(::detail::modRingCentreFor(knob, bounds),
                                              ::detail::modRingRadiusFor(bounds), theme.metrics));
            repainted = true;
        }
    }
    return repainted;
}

void SnapshotsPanel::paintRings(juce::Graphics& g) {
    auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lf == nullptr)
        return;
    auto& editor = owner_.editor();
    const auto node = owner_.card().getNodeId();
    if (dropAxis_ >= 0) {
        const auto& knob = *knobs_[(size_t)dropAxis_];
        const auto bounds = knob.getBounds().toFloat();
        const float r = ::detail::modRingRadiusFor(bounds);
        g.setColour(lf->getTheme().colors.accent);
        g.drawEllipse(juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(::detail::modRingCentreFor(knob, bounds)),
                      2.0f);
    }
    if (rings_.drawsNothing())
        return;
    const auto& hovered = editor.getHoveredModTarget();
    for (const auto& ring : rings_.rings(editor.getCachedModDisplayInfo(), node))
        for (int axis = 0; axis < kAxes; ++axis) {
            if (owner_.snapshots().channelFor(axis) != ring.info.destChannelIndex || !isKnobShown(axis))
                continue;
            const auto& knob = *knobs_[(size_t)axis];
            const ::detail::AlphaLayer layer(g, ring.alpha * knob.getAlpha());
            const bool isHovered =
                hovered.has_value() && hovered->nodeId == node && hovered->channel == ring.info.destChannelIndex;
            ::detail::paintKnobRing(g, *lf, knob, knob.getBounds().toFloat(), ring.info,
                                    restingValueOf(*params_[(size_t)axis]), isHovered);
        }
}

juce::Colour SnapshotsPanel::cableEndColour(GraphEditor& editor, const graph_editor_types::VisibleCable& cable) {
    const auto focused = editor.getPortPanel().highlightedCable();
    const bool dimmed = focused.has_value() && *focused != cable.id;
    return editor.colourForCable(cable).withMultipliedAlpha(dimmed ? kPortPanelDimAlpha : 1.0f);
}

// The canvas draws no dot over the panel, so the panel draws the ones that belong to it.
void SnapshotsPanel::paintLandingDots(juce::Graphics& g) {
    if (!owner_.isOpen())
        return;
    auto& editor = owner_.editor();
    for (const auto& cable : editor.buildVisibleCables()) {
        if (cable.destNodeId != owner_.card().getNodeId().uid || !cable.landsOnKnob)
            continue;
        for (int axis = 0; axis < kAxes; ++axis) {
            if (owner_.snapshots().channelFor(axis) != cable.destChannel || !isKnobShown(axis))
                continue;
            const float d = ModuleComponent::kKnobLandingDotDiameter;
            g.setColour(cableEndColour(editor, cable));
            g.fillEllipse(juce::Rectangle<float>(d, d).withCentre(landingPoint(axis)));
        }
    }
}

void SnapshotsPanel::refreshMarks() {
    auto& editor = owner_.editor();
    const auto node = owner_.card().getNodeId();
    if (editor.onQueryMidiMappingsForNode) {
        const auto mappings = editor.onQueryMidiMappingsForNode(node);
        if (registry_.refreshBadges([&mappings](const juce::String& paramId) {
                const auto found = mappings.find(paramId);
                return found != mappings.end() ? found->second : juce::String();
            }))
            repaint();
    }
    if (const auto armed = owner_.armedParamId(); armed.isNotEmpty())
        registry_.repaintArmed(*this, armed);
    if (!editor.onQueryAutomatedParamsForNode ||
        !registry_.refreshAutomated(editor.onQueryAutomatedParamsForNode(node), AutomatedMarkerFade::nowMs(),
                                    prefersReducedMotion()))
        return;
    if (markerTicker_ == nullptr)
        markerTicker_ = std::make_unique<AutomatedMarkerTicker>(*this);
    const auto repaintMarkers = [this] { registry_.repaintAutomated(*this); };
    repaintMarkers();
    markerTicker_->run(repaintMarkers); // it dies with the panel, and its frames with it
}

} // namespace synth::ui
