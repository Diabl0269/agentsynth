// AutomationRecordAppTests.cpp -- what a lane set to Touch, Latch or Write records, through the whole app: the mode is
// picked in the lane header's menu, the app's own 10 Hz timer drives the recorder, the control is moved as a user
// moves it, and the song is stopped at the transport. The mixer's controls are pinned in
// MixerRowBypassTests.cpp. Runs on Tools/ui-verify/fixtures/faced-macro-controls.agsproj.

#include "../../../StubPluginInstance.h"
#include "../../../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "AutomationRecordAppRig.h"
#include "MainComponent/MainComponent.h"
#include "Modules/AttenuverterModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "TestPaths.h"
#include "Timeline/AutomationRecorder.h"
#include "Transport/OfflineTransportDriver.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace {

using namespace automation_record_test;

// Every mode the lane menu offers, and whether a move records under it: a mode added there without a row here fails.
TEST(AutomationRecordAppTest, EveryOfferedModeRecordsExactlyWhenItShould) {
    const std::pair<Mode, bool> offered[] = {
        {Mode::Off, false}, {Mode::Read, false}, {Mode::Touch, true}, {Mode::Latch, true}, {Mode::Write, true}};
    static_assert((int)Mode::Write == 4 && std::size(offered) == 5);
    for (const auto& [mode, records] : offered) {
        SCOPED_TRACE((int)mode);
        CutoffRecordApp app;
        app.choose(app.lane, mode);
        const auto before = app.points(app.lane);
        const float hand = app.take();
        app.stop();
        if (!records) {
            EXPECT_EQ(app.points(app.lane), before);
            continue;
        }
        EXPECT_NE(app.points(app.lane), before) << "nothing was recorded";
        double highest = 0.0;
        for (const auto& [beat, value] : app.points(app.lane))
            highest = std::max(highest, value);
        EXPECT_NEAR(highest, hand, 1.0);
    }
}

TEST(AutomationRecordAppTest, LatchHoldsTheValueAfterReleaseUntilStop) {
    CutoffRecordApp app;
    app.choose(app.lane, Mode::Latch);
    const float hand = app.take();
    EXPECT_NEAR(app.plain(), hand, 1.0f) << "the old lane took the knob back while latched";
    const double stoppedAt = app.stop();
    EXPECT_NEAR(app.valueAt(app.lane, stoppedAt - 0.01), hand, 1.0);
}

TEST(AutomationRecordAppTest, TouchGivesTheKnobBackAndKeepsTheLaneAfterRelease) {
    CutoffRecordApp app;
    app.choose(app.lane, Mode::Touch);
    const auto before = app.points(app.lane);
    app.take();
    const double stoppedAt = app.stop();
    ASSERT_NE(app.points(app.lane), before) << "nothing was recorded";
    // Nothing is written between the release and the stop: the last point before the old one at beat 64 is earlier.
    const auto points = app.points(app.lane);
    ASSERT_GE(points.size(), 2u);
    EXPECT_LT(points[points.size() - 2].first, stoppedAt - 0.5) << "Touch wrote past the release";
    EXPECT_NEAR(points.back().second, 1200.0, 1.0);
}

TEST(AutomationRecordAppTest, TheFirstUndoAfterATakeRemovesAllOfIt) {
    for (const auto mode : {Mode::Touch, Mode::Latch, Mode::Write}) {
        SCOPED_TRACE((int)mode);
        CutoffRecordApp app;
        app.choose(app.lane, mode);
        const auto before = app.points(app.lane);
        app.take();
        app.stop();
        ASSERT_NE(app.points(app.lane), before);
        ASSERT_TRUE(app.mc.getUndoManager().undo());
        EXPECT_EQ(app.points(app.lane), before);
    }
}

// A Write lane saved in a project opens as Touch: playing and stopping a project just opened destroys nothing.
TEST(AutomationRecordAppTest, ASavedWriteLaneOpensAsTouchAndPlayingItChangesNothing) {
    const auto dir = juce::File::createTempFile("agsproj-write-lane").withFileExtension("agsproj");
    const juce::ScopeGuard remove{[&] { dir.deleteRecursively(); }};
    {
        CutoffRecordApp app;
        app.choose(app.lane, Mode::Write);
        ASSERT_TRUE(app.mc.saveProjectForTest(dir));
    }
    RecordApp app(dir);
    ASSERT_EQ(app.doc().getTracks().empty(), false);
    synth::LaneId lane;
    for (const auto& track : app.doc().getTracks())
        for (const auto& l : track.lanes)
            lane = l.id;
    EXPECT_EQ(app.mode(lane), (int)Mode::Touch);
    EXPECT_FALSE(app.mc.isProjectDirty());
    const auto before = app.points(lane);
    app.play();
    app.run(48);
    app.stop();
    EXPECT_EQ(app.points(lane), before);
    EXPECT_FALSE(app.mc.isProjectDirty());
}

TEST(AutomationRecordAppTest, APresetLoadAndUndoRedoWhileArmedRecordNothing) {
    CutoffRecordApp app;
    app.choose(app.lane, Mode::Latch);
    app.play();
    const auto before = app.points(app.lane);
    app.mc.simulateLoadFactoryPresetForTest(0);
    app.run(8);
    app.mc.getUndoManager().undo();
    app.run(8);
    app.mc.getUndoManager().redo();
    app.run(8);
    app.mc.getUndoManager().undo();
    app.run(8);
    app.stop();
    if (app.doc().getLane(app.lane) != nullptr)
        EXPECT_EQ(app.points(app.lane), before);
}

// A take open when the song is replaced belongs to the old song and must not land in the new one.
TEST(AutomationRecordAppTest, OpeningAnotherProjectDropsTheTakeInFlight) {
    CutoffRecordApp app;
    app.choose(app.lane, Mode::Latch);
    app.take();
    ASSERT_TRUE(app.mc.openProjectForTest(RecordApp::fixture()));
    const auto revision = app.doc().getRevision();
    app.stop();
    EXPECT_EQ(app.doc().getRevision(), revision);
}

// ---------------------------------------------------------------- controls other than a card knob --

// A modulator amount's lane is on the attenuverter's "amount", which no slider attachment drives: each control that
// writes it holds the parameter gesture itself.
struct AmountRecordApp : RecordApp {
    // The fixture's own routing: an LFO through an attenuverter into Cutoff, whose card knob carries the mod ring and
    // dot.
    static constexpr int kCutoffChannel = 1;
    AmountRecordApp() {
        for (auto* node : graph().getNodes())
            if (dynamic_cast<AttenuverterModule*>(node->getProcessor()) != nullptr)
                atten = node->nodeID;
        mc.getGraphEditor().timerCallback(); // the card learns of the routing on the canvas's own tick
        lane = automate(atten, "amount", 0.25);
    }
    double amount() { return plainValue(param(atten, "amount")); }
    NodeID atten;
};

TEST(AutomationRecordAppTest, ADragOfAModulationAmountOnTheCanvasRecords) {
    AmountRecordApp app;
    ASSERT_TRUE(app.lane.isValid());
    latchRecords(
        app,
        [&] {
            auto& editor = app.mc.getGraphEditor();
            editor.beginModAmountGesture(app.atten); // what the press on the cable's knob calls
            editor.adjustModAmount(app.atten, 0.3f);
            app.run(8);
            EXPECT_NEAR(app.amount(), 0.55, 0.01) << "playback fought the held amount";
            editor.adjustModAmount(app.atten, 0.2f);
            editor.commitModAmountGesture();
        },
        [&] { return 0.75; });
}

// The two drags on the card knob itself: Alt-drag (the ring's gesture) and the mod dot. Each is one take, and one undo
// removes it.
void latchAndUndoOnTheCard(AmountRecordApp& app, const std::function<void(juce::Component&)>& drag) {
    ASSERT_TRUE(app.lane.isValid());
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    app.choose(app.lane, Mode::Touch);
    app.run(8);
    const auto before = app.points(app.lane);
    app.play();
    drag(*knob);
    app.run(16);
    app.stop();
    ASSERT_NE(app.points(app.lane), before) << "nothing was recorded";
    EXPECT_GT(app.amount(), 0.3) << "the drag did not move the amount";
    ASSERT_TRUE(app.mc.getUndoManager().undo());
    EXPECT_EQ(app.points(app.lane), before);
}

TEST(AutomationRecordAppTest, AnAltDragOfTheKnobsModulationAmountRecords) {
    AmountRecordApp app;
    latchAndUndoOnTheCard(app, [&](juce::Component& knob) {
        const juce::ModifierKeys alt(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
        const auto from = knob.getLocalBounds().getCentre().toFloat();
        const auto to = from.translated(0.0f, -30.0f);
        knob.mouseDown(makeClickEvent(knob, from, alt));
        knob.mouseDrag(makeDragEvent(knob, to, from, alt));
        knob.mouseUp(makeDragEvent(knob, to, from, alt));
    });
}

TEST(AutomationRecordAppTest, AModDotDragRecords) {
    AmountRecordApp app;
    latchAndUndoOnTheCard(app, [&](juce::Component& knob) {
        auto& dot = app.mc.getGraphEditor().getModDot();
        const int channel = AmountRecordApp::kCutoffChannel;
        const auto from = knob.getLocalBounds().getCentre().toFloat();
        const auto to = from.translated(0.0f, -60.0f);
        dot.routeGesture(app.filter, channel, knob, nullptr, makeClickEvent(knob, from, kLeft), 0);
        dot.routeGesture(app.filter, channel, knob, nullptr, makeDragEvent(knob, to, from, kLeft), 1);
        dot.routeGesture(app.filter, channel, knob, nullptr, makeDragEvent(knob, to, from, kLeft), 2);
    });
}

TEST(AutomationRecordAppTest, ADragOfAModulatorRowsAmountRecords) {
    AmountRecordApp app;
    ASSERT_TRUE(app.lane.isValid());
    const auto uuid = app.graph().getNodeForId(app.atten)->properties["uuid"].toString();
    using Phase = synth::ui::ParameterEditPhase;
    latchRecords(
        app,
        [&] {
            auto& host = app.mc.trackHeaderHostForTest();
            host.setNodeParameter(uuid, "amount", 0.4f, Phase::Begin);
            app.run(8);
            host.setNodeParameter(uuid, "amount", 0.6f, Phase::Change);
            host.setNodeParameter(uuid, "amount", 0.7f, Phase::End);
        },
        [&] { return 0.7; });
}

// The parameter is the plugin's own, and the gesture comes from the plugin's editor.
TEST(AutomationRecordAppTest, AHostedPluginsOwnGestureRecords) {
    synth::test::StubBackend backend([] {
        return std::make_unique<synth::test::StubPluginInstance>(
            2, 2, "Stub Plugin", 1, "VST3", std::vector<synth::test::StubParamSpec>{{"gain", "Gain", 0.4f}});
    });
    RecordApp app;
    auto module = std::make_unique<synth::HostedPluginModule>();
    auto* hosted = module.get();
    const auto node = app.graph().addNode(std::move(module))->nodeID;
    juce::PluginDescription description;
    description.name = "Stub Plugin";
    description.pluginFormatName = "VST3";
    description.fileOrIdentifier = "/nonexistent/test/path/StubPlugin.vst3";
    hosted->loadPlugin(description, backend);
    ASSERT_TRUE(synth::test::waitUntil([&] { return hosted->hasInstance(); }));
    app.mc.getGraphEditor().updateComponents();
    app.mc.automateParameter(node, "gain");
    for (const auto& track : app.doc().getTracks())
        for (const auto& l : track.lanes)
            app.lane = l.id;
    ASSERT_TRUE(app.lane.isValid());
    app.doc().addBreakpoint(app.lane, 0.0, 0.2);
    app.doc().addBreakpoint(app.lane, 64.0, 0.2);
    auto* gain = hosted->findInstanceParameter("gain");
    latchRecords(
        app,
        [&] {
            gain->beginChangeGesture();
            gain->setValueNotifyingHost(0.9f);
            gain->endChangeGesture();
        },
        [] { return 0.9; });
}

TEST(AutomationRecordAppTest, AnAiApplyWhileArmedRecordsNothing) {
    CutoffRecordApp app;
    app.choose(app.lane, Mode::Latch);
    app.play();
    const auto before = app.points(app.lane);
    const auto patch = R"({"mode":"merge","nodes":[{"id":)" + juce::String((int)app.filter.uid) +
                       R"(,"type":"Filter","params":{"cutoff":5000}}]})";
    ASSERT_TRUE(app.mc.getAiService().applyPatch(patch, true)) << app.mc.getAiService().getLastPatchError();
    app.run(16);
    app.stop();
    EXPECT_EQ(app.points(app.lane), before);
}

} // namespace
