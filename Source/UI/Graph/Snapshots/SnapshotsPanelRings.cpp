// SnapshotsPanelRings.cpp -- the marks on the snapshot panel's own knobs: modulation rings, modulation dots with their
// Tab stops, the landing dots of their cables, MIDI badges and automated markers, all drawn as on a card's knobs.
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"
#include "SnapshotsCard.h"
#include "SnapshotsPanel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModuleComponent/ModRingPaint.h"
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
    return owner_.landingOnCanvas(axis) - getPosition().toFloat();
}

void SnapshotsPanel::syncModDots() {
    juce::String signature;
    for (int axis = 0; axis < kAxes; ++axis) {
        auto& dot = dots_[(size_t)axis];
        const int count = alive_ && owner_.isOpen() && isKnobShown(axis) ? owner_.sourcesOn(axis) : 0;
        signature << count << ' ';
        if (count == 0) {
            if (dot != nullptr && dot->isVisible())
                dot->setVisible(false);
            continue;
        }
        if (dot == nullptr) {
            dot = std::make_unique<ModDotButton>(owner_.snapshots().channelFor(axis), *knobs_[(size_t)axis]);
            dot->onStep = [this, axis](float delta) { owner_.stepSources(axis, *knobs_[(size_t)axis], delta); };
            dot->onActivate = [this, axis] { owner_.openSources(axis, *dots_[(size_t)axis]); };
            addChildComponent(*dot);
        }
        const auto name = params_[(size_t)axis]->getName(100);
        dot->setTitle(name + " modulation, " + juce::String(count) + (count == 1 ? " source" : " sources"));
        auto tip = "Modulation sources for " + name;
        if (owner_.editor().getDoubleClickPortDisconnectEnabled())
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
    const auto node = owner_.nodeId();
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
    const auto node = owner_.nodeId();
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

// The canvas draws no dot over the panel, so the panel draws the ones that belong to it.
void SnapshotsPanel::paintLandingDots(juce::Graphics& g) {
    if (!owner_.isOpen())
        return;
    auto& editor = owner_.editor();
    const auto paintEnd = [&](const graph_editor_types::VisibleCable& cable) {
        if (cable.destNodeId != owner_.nodeId().uid || !cable.landsOnKnob)
            return;
        for (int axis = 0; axis < kAxes; ++axis) {
            if (owner_.snapshots().channelFor(axis) != cable.destChannel || !isKnobShown(axis))
                continue;
            const float d = SnapshotsCard::landingDotDiameter();
            g.setColour(SnapshotsCard::cableEndColour(editor, cable));
            g.fillEllipse(juce::Rectangle<float>(d, d).withCentre(landingPoint(axis)));
        }
    };
    for (const auto& cable : editor.buildVisibleCables())
        paintEnd(cable);
    for (const auto& cable : owner_.undrawnCables())
        paintEnd(cable);
}

void SnapshotsPanel::refreshMarks() {
    auto& editor = owner_.editor();
    const auto node = owner_.nodeId();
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
