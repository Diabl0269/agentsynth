// The "xN" pill of a poly bus and a curve chip explain themselves on hover: GraphEditor::mouseMove sets the editor's
// tooltip from cable_curve_chips::tooltipAt, which hit-tests the drawn pill rectangle. Anywhere else on the wire or
// canvas the editor keeps its own canvas hint.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorCableCurveChips.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include <gtest/gtest.h>

namespace {
using NodeID = juce::AudioProcessorGraph::NodeID;

struct BadgeRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};

    BadgeRig() {
        engine.getGraph().setPlayConfigDetails(2, 2, 44100.0, 512);
        undo.setGraphEditor(&editor);
        editor.setSize(3000, 1600);
        editor.getPolyChain().confirmForTest = [](const synth::ui::PolyChainPrompt&,
                                                  std::function<void(synth::ui::PolyChainChoice)> reply) {
            reply(synth::ui::PolyChainChoice::thisTrackOnly);
        };
    }

    NodeID add(const juce::String& type, int x, int y) {
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule(type));
        const auto uuid = juce::Uuid().toDashedString();
        node->properties.set("uuid", uuid);
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->setNodeUuid(uuid);
        node->properties.set("x", x);
        node->properties.set("y", y);
        return node->nodeID;
    }
};
} // namespace

TEST(PolyBadgeTooltip, HoveringThePillExplainsItAndTheRestOfTheCanvasKeepsItsHint) {
    BadgeRig rig;
    const auto source = rig.add("Midi Input", 1200, 900);
    const auto osc = rig.add("Oscillator", 1200, 100);
    rig.engine.getGraph().addConnection(
        {{source, juce::AudioProcessorGraph::midiChannelIndex}, {osc, juce::AudioProcessorGraph::midiChannelIndex}});
    rig.editor.updateComponents();
    rig.editor.getPolyChain().turnPolyOn(osc);
    rig.editor.updateComponents();
    rig.editor.finishCardGlideForTest();
    rig.editor.timerCallback();

    std::optional<GraphEditor::VisibleCable> bus;
    for (const auto& cable : rig.editor.buildVisibleCables())
        if (cable.isPolyBus && cable.voiceCount > 1)
            bus = cable;
    ASSERT_TRUE(bus.has_value()) << "the Poly MIDI -> Oscillator bus is drawn as one wire with a pill";

    std::vector<juce::Rectangle<int>> cards;
    for (auto* comp : rig.editor.getModuleComponents())
        cards.push_back(comp->getBounds());
    const auto badge = synth::ui::cable_curve_chips::polyBadgeFor(*bus);
    const auto pill = synth::ui::cable_curve_chips::polyBadgeRect(*bus, badge.width, cards);

    const auto tip = synth::ui::cable_curve_chips::tooltipAt(rig.editor, pill.getCentre());
    EXPECT_TRUE(tip.startsWith("Poly bus: " + juce::String(bus->voiceCount) + " voices travel on this one cable"))
        << tip;
    EXPECT_NE(tip, badge.text) << "the tooltip explains the pill, it never just echoes its label";

    const auto hint = synth::ui::cable_curve_chips::canvasHintTooltip();
    EXPECT_EQ(synth::ui::cable_curve_chips::tooltipAt(rig.editor, pill.getTopRight() + juce::Point<float>(30.0f, 0.0f)),
              hint)
        << "just past the pill is the plain canvas";
    EXPECT_EQ(synth::ui::cable_curve_chips::tooltipAt(rig.editor, {2900.0f, 1500.0f}), hint);
}
