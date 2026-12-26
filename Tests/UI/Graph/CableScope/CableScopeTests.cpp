// The live scope beside the cable being looked at (docs/layout/cables.md#cable-scope), driven by the canvas' own mouse
// handlers and tick with the delay on a clock the test turns.

#include "../PortPanel/PortPanelTestFixture.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/CableProbe.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MathModule.h"
#include "UI/Graph/CableScope/CableScopeController.h"
#include "UI/Graph/CableScope/CableScopePopup.h"
#include "UI/Graph/GraphEditor/GraphEditorCableCurveChips.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"

namespace {

using synth::ui::CableScopeController;
using synth::ui::CableScopePopup;

struct ScopeRig : PortFixture {
    double clock = 1000.0;

    explicit ScopeRig(int wired = 2)
        : PortFixture(wired) {
        scope().nowMs = [this] { return clock; };
        editor->finishCardGlideForTest();
        tick();
    }
    CableScopeController& scope() { return graph_editor_paint::CanvasMemo::of(*editor)->cableScope(); }
    void tick(double afterMs = 0.0) {
        clock += afterMs;
        editor->timerCallback();
    }
    void rest() { // long enough on one cable
        tick();
        tick();
        tick(CableScopeController::kShowDelayMs);
    }
    bool shown() { return scope().popup() != nullptr && scope().popup()->isShown(); }

    GraphEditor::VisibleCable cable(int index = 0) { return editor->buildVisibleCables().at((size_t)index); }
    juce::Point<int> onEditor(juce::Point<float> canvas) {
        return editor->getLocalPoint(editor->getChildComponent(0), canvas).roundToInt();
    }
    juce::Point<int> middleOf(const GraphEditor::VisibleCable& c) {
        const auto wire = GraphEditor::buildCablePath(c.p1, c.p2);
        return onEditor(wire.getPointAlongPath(wire.getLength() * 0.5f));
    }
    void moveTo(juce::Point<int> p) { editor->mouseMove(portEvent(*editor, p, p)); }
    juce::Point<int> emptySpot() { return {1150, 1350}; }
};

} // namespace

TEST(CableScope, RestingOnACableShowsItAndLeavingHidesIt) {
    ScopeRig rig;
    const auto at = rig.middleOf(rig.cable());
    rig.moveTo(at);
    ASSERT_TRUE(rig.editor->hasHoveredCable());
    rig.tick();
    rig.tick(CableScopeController::kShowDelayMs - 50.0);
    EXPECT_FALSE(rig.shown()) << "a pass over the cable shows nothing";
    rig.tick(50.0);
    ASSERT_TRUE(rig.shown());
    auto& popup = *rig.scope().popup();
    EXPECT_TRUE(popup.isVisible());
    EXPECT_TRUE(rig.editor->getLocalBounds().contains(popup.getBounds()));
    EXPECT_FALSE(popup.getBounds().contains(at));
    EXPECT_TRUE(popup.getTitle().contains(rig.titleOf(rig.oscId))) << popup.getTitle();

    rig.moveTo(rig.emptySpot());
    rig.tick();
    EXPECT_FALSE(rig.shown());
}

TEST(CableScope, LeavingTheCanvasHidesIt) {
    ScopeRig rig;
    const auto at = rig.middleOf(rig.cable());
    rig.moveTo(at);
    rig.rest();
    ASSERT_TRUE(rig.shown());
    rig.editor->mouseExit(portEvent(*rig.editor, at, at));
    rig.tick();
    EXPECT_FALSE(rig.shown());
}

TEST(CableScope, ItNeverTakesTheMouseAndRunsNoTimerWhileHidden) {
    ScopeRig rig;
    rig.moveTo(rig.middleOf(rig.cable()));
    rig.rest();
    ASSERT_TRUE(rig.shown());
    auto& popup = *rig.scope().popup();
    auto* under = rig.editor->getComponentAt(popup.getBounds().getCentre());
    EXPECT_NE(under, &popup);
    EXPECT_NE(under, &popup.scope());
    EXPECT_TRUE(popup.scope().isTimerRunning());
    const auto oscSerial = rig.module(rig.oscId)->getInstanceSerial();
    EXPECT_TRUE(rig.engine.getCableProbe().isArmedFor(oscSerial));
    rig.moveTo(rig.emptySpot());
    rig.tick();
    EXPECT_FALSE(popup.scope().isTimerRunning());
    EXPECT_FALSE(rig.engine.getCableProbe().isArmedFor(oscSerial));
}

TEST(CableScope, APressHidesItUntilThePointerMovesAgain) {
    ScopeRig rig;
    const auto at = rig.middleOf(rig.cable());
    rig.moveTo(at);
    rig.rest();
    ASSERT_TRUE(rig.shown());
    rig.editor->mouseDown(portEvent(*rig.editor, at, at, juce::ModifierKeys::leftButtonModifier));
    EXPECT_FALSE(rig.shown());
    rig.rest();
    EXPECT_FALSE(rig.shown()) << "the button is still down: no move came";
    rig.editor->mouseUp(portEvent(*rig.editor, at, at, juce::ModifierKeys::leftButtonModifier));
    rig.moveTo(at);
    rig.rest();
    EXPECT_TRUE(rig.shown());
}

TEST(CableScope, ZoomingHidesItUntilThePointerMovesAgain) {
    ScopeRig rig;
    const auto at = rig.middleOf(rig.cable());
    rig.moveTo(at);
    rig.rest();
    ASSERT_TRUE(rig.shown());
    juce::MouseWheelDetails wheel{};
    wheel.deltaY = 0.5f;
    rig.editor->mouseWheelMove(portEvent(*rig.editor, at, at, juce::ModifierKeys::commandModifier), wheel);
    rig.tick();
    EXPECT_FALSE(rig.shown());
    rig.rest();
    EXPECT_FALSE(rig.shown());
}

TEST(CableScope, RemovingTheCableHidesIt) {
    ScopeRig rig;
    const auto cable = rig.cable();
    rig.moveTo(rig.middleOf(cable));
    rig.rest();
    ASSERT_TRUE(rig.shown());
    rig.editor->disconnectCable(cable);
    rig.tick();
    EXPECT_FALSE(rig.shown());
}

TEST(CableScope, DeletingTheSourceModuleWhileItIsShownIsSafe) {
    ScopeRig rig;
    rig.moveTo(rig.middleOf(rig.cable()));
    rig.rest();
    ASSERT_TRUE(rig.shown());
    rig.engine.getGraph().removeNode(rig.oscId);
    rig.refresh();
    EXPECT_FALSE(rig.shown());
}

TEST(CableScope, AnotherCableWaitsItsOwnDelay) {
    ScopeRig rig;
    const auto second = rig.cable(1);
    rig.moveTo(rig.middleOf(rig.cable(0)));
    rig.rest();
    ASSERT_TRUE(rig.shown());
    const auto wire = GraphEditor::buildCablePath(second.p1, second.p2);
    rig.moveTo(rig.onEditor(wire.getPointAlongPath(wire.getLength() * 0.85f)));
    rig.tick();
    EXPECT_FALSE(rig.shown());
    rig.rest();
    EXPECT_TRUE(rig.shown());
    EXPECT_TRUE(rig.scope().currentCable() == second.id);
}

TEST(CableScope, TheCanvasHintGivesWayOnACableOnly) {
    ScopeRig rig;
    rig.moveTo(rig.emptySpot());
    EXPECT_EQ(rig.editor->getTooltip(), synth::ui::cable_curve_chips::canvasHintTooltip());
    rig.moveTo(rig.middleOf(rig.cable()));
    EXPECT_TRUE(rig.editor->getTooltip().isEmpty()) << "a tooltip would lie over the scope";
    rig.moveTo(rig.emptySpot());
    EXPECT_EQ(rig.editor->getTooltip(), synth::ui::cable_curve_chips::canvasHintTooltip());
}

TEST(CableScope, ThePortPanelsHighlightedCableShowsItWithoutAPointer) {
    ScopeRig rig;
    rig.clickOscOutput();
    ASSERT_NE(rig.panel(), nullptr);
    const auto cable = rig.cable(1);
    rig.controller().setHighlightedCable(cable.id);
    rig.rest();
    ASSERT_TRUE(rig.shown());
    EXPECT_TRUE(rig.scope().currentCable() == cable.id);
    EXPECT_TRUE(rig.editor->getLocalBounds().contains(rig.scope().popup()->getBounds()));
    rig.controller().clearHighlight();
    rig.tick();
    EXPECT_FALSE(rig.shown());
}

TEST(CableScope, TheTapIsTheCablesOwnChannels) {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    GraphEditor editor(engine);
    editor.setSize(2000, 1200);
    auto& graph = engine.getGraph();
    const auto osc = graph.addNode(std::make_unique<OscillatorModule>())->nodeID;
    const auto math = graph.addNode(std::make_unique<MathModule>())->nodeID;
    const auto delay = graph.addNode(std::make_unique<DelayModule>())->nodeID;
    const auto vca = graph.addNode(std::make_unique<VCAModule>())->nodeID;
    const auto lfo = graph.addNode(std::make_unique<LFOModule>())->nodeID;
    for (const auto id : {osc, delay}) // one jack for both legs, as the cards ship
        findParameterByID(graph.getNodeForId(id)->getProcessor(), "dualIO")->setValueNotifyingHost(0.0f);
    editor.updateComponents();
    editor.connectPorts(math, 3, vca, 0, false, false);
    editor.connectPorts(osc, 0, delay, 0, false, false);
    editor.updateComponents();
    editor.timerCallback();
    const auto tapFrom = [&](juce::AudioProcessorGraph::NodeID id) {
        for (const auto& c : editor.buildVisibleCables())
            if (c.id.srcUid == id.uid)
                return CableScopeController::tapFor(engine, c);
        return std::optional<synth::CableTap>();
    };
    const auto fromMath = tapFrom(math);
    ASSERT_TRUE(fromMath.has_value());
    EXPECT_EQ(fromMath->firstChannel, 3) << "Max, not the Sum the module's own scope shows";
    EXPECT_EQ(fromMath->channelCount, 1);

    const auto stereo = tapFrom(osc);
    ASSERT_TRUE(stereo.has_value());
    EXPECT_EQ(stereo->firstChannel, 0);
    EXPECT_EQ(stereo->channelCount, 2) << "a joined cable carries both legs, so a hard-right sound still draws";
    EXPECT_EQ(stereo->channelStride, OscillatorModule::kRightBase);

    GraphEditor::VisibleCable midi;
    midi.signal = synth::ui::CableSignal::Midi;
    midi.id = {osc.uid, juce::AudioProcessorGraph::midiChannelIndex, vca.uid, 0, 0};
    EXPECT_FALSE(CableScopeController::tapFor(engine, midi).has_value());

    GraphEditor::VisibleCable chain;
    chain.kind = GraphEditor::VisibleCable::Kind::AttenuverterChain;
    chain.signal = synth::ui::CableSignal::ModCV;
    const auto atten = graph.addNode(synth::AIStateMapper::createModule("Attenuverter"))->nodeID;
    chain.id = {lfo.uid, 0, vca.uid, 1, atten.uid};
    const auto fromChain = CableScopeController::tapFor(engine, chain);
    ASSERT_TRUE(fromChain.has_value());
    EXPECT_EQ(fromChain->nodeUid, atten.uid) << "what arrives, after the amount";
    EXPECT_TRUE(fromChain->slow);
}

TEST(CableScope, TheBoxStaysInViewAndOffThePoint) {
    const juce::Rectangle<int> view(0, 0, 900, 600);
    for (const juce::Point<int> at : {juce::Point<int>(450, 300), {2, 2}, {898, 2}, {2, 598}, {898, 598}}) {
        const auto box = CableScopePopup::placeAt(at, view);
        EXPECT_TRUE(view.contains(box)) << at.toString();
        EXPECT_FALSE(box.contains(at)) << at.toString();
    }
    const juce::Rectangle<int> panel(350, 100, 200, 190);
    EXPECT_FALSE(CableScopePopup::placeAt({450, 300}, view, {panel}).intersects(panel));
}

TEST(CableScope, WithoutAPointerTheBoxStandsWhereTheWireShows) {
    const juce::Rectangle<int> view(0, 0, 900, 600), panel(350, 250, 200, 100);
    // The middle is behind the panel, the next spot is not: the box goes beside that one.
    const auto beside = CableScopePopup::placeAlong({{450, 300}, {700, 300}, {200, 300}}, view, panel);
    EXPECT_EQ(beside, CableScopePopup::placeAt({700, 300}, view));

    const auto past = CableScopePopup::placeAlong({{450, 300}, {500, 300}, {400, 300}}, view, panel);
    EXPECT_TRUE(view.contains(past));
    EXPECT_FALSE(past.intersects(panel)) << "a wire wholly behind the panel puts the box past its edge";
}
