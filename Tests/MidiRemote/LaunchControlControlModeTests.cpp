// The Launch Control XL 3's Control mode (docs/control/midi-remote-launch-control-xl3.md#control-mode): the selected
// module's settings on knob rows 1 and 2, the timeline and the transport on row 3, and the Page buttons. Fed through
// the real router, engine and SurfaceController, with the engine's own transport for the loop.

#include "LaunchControlRig.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/LFOModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Modules/Snapshots/RestingValue.h"
#include "Modules/VCAModule.h"

#include <cmath>

using namespace lcxl_rig;
using namespace synth;
using namespace synth::midi;
using Kind = LaunchControlJob::Kind;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

constexpr int kRow3 = 16;
constexpr int kPlayheadKnob = kRow3, kZoomKnob = kRow3 + 1, kHeightKnob = kRow3 + 2, kLoopStartKnob = kRow3 + 3,
              kLoopEndKnob = kRow3 + 4, kLoopKnob = kRow3 + 5, kMarkerKnob = kRow3 + 6, kTempoKnob = kRow3 + 7;

struct GestureCount final : juce::AudioProcessorParameter::Listener {
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int, bool starting) override { (starting ? begun : ended)++; }
    int begun = 0, ended = 0;
};

struct ControlRig : Rig {
    NodeID oscillator, lfo, filter;
    NodeID chosen;
    NodeID revealed;
    bool cardHidesFirstSetting = false;
    SurfaceScale zoom{24.0, 1.5, 512.0};
    SurfaceScale height{1.0, 0.5, 3.0};
    std::vector<SurfaceMarker> markerList;
    double arrangement = 32.0;

    ControlRig()
        : Rig(2) {
        oscillator = add(std::make_unique<OscillatorModule>(), "osc");
        lfo = add(std::make_unique<LFOModule>(), "lfo");
        for (auto* node : engine.getGraph().getNodes())
            if (dynamic_cast<FilterModule*>(node->getProcessor()) != nullptr)
                filter = node->nodeID;
        // Channel 1's signal path: oscillator, filter, channel. The LFO is in none.
        columns[0].sourceNodeId = oscillator;
        MixerInsertEntry insert;
        insert.nodeId = filter;
        columns[0].inserts.push_back(insert);

        auto& hooks = surfaces.hooks;
        hooks.selectNode = [this](NodeID node) { chosen = node; };
        hooks.selectedModule = [this] { return chosen; };
        hooks.revealModule = [this](NodeID node) { revealed = node; };
        hooks.describeModule = [this](NodeID id) -> std::optional<SurfaceModule> {
            auto* node = engine.getGraph().getNodeForId(id);
            if (node == nullptr)
                return std::nullopt;
            SurfaceModule module{node->getProcessor()->getName(), juce::Colour(0xff4FC1FF), {}};
            for (auto* p : node->getProcessor()->getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p))
                    module.params.push_back({withId->paramID, -1});
            if (cardHidesFirstSetting && !module.params.empty())
                module.params.erase(module.params.begin());
            return module;
        };
        hooks.timelineZoom = [this] { return zoom; };
        hooks.trackHeight = [this] { return height; };
        hooks.zoomTimelineHorizontal = [this](double f) {
            zoom.value = juce::jlimit(zoom.min, zoom.max, zoom.value * f);
        };
        hooks.zoomTimelineVertical = [this](double f) {
            height.value = juce::jlimit(height.min, height.max, height.value * f);
        };
        hooks.arrangementLengthBeats = [this] { return arrangement; };
        hooks.positionText = [](double beat) {
            return juce::String(static_cast<int>(beat / 4) + 1) + "." + juce::String(static_cast<int>(beat) % 4 + 1);
        };
        hooks.markers = [this] { return markerList; };
        hooks.transportState = [this] { return engine.getTransport().getDocumentState(); };
        hooks.setLoop = [this](double s, double e, bool on) { engine.getTransport().setLoop(s, e, on); };
        engine.getTransport().setLoop(4.0, 8.0, false);
    }

    NodeID add(std::unique_ptr<juce::AudioProcessor> processor, const char* uuid) {
        auto node = engine.getGraph().addNode(std::move(processor));
        node->properties.set("uuid", uuid);
        return node->nodeID;
    }
    void start(NodeID module) {
        chosen = module;
        bind();
        send(7, 30, 2);
    }
    void select(NodeID module) {
        chosen = module;
        remote.drain();
    }
    std::vector<juce::AudioProcessorParameter*> paramsOf(NodeID id) {
        std::vector<juce::AudioProcessorParameter*> result;
        for (auto* p : engine.getGraph().getNodeForId(id)->getProcessor()->getParameters())
            result.push_back(p);
        return result;
    }
    juce::String nameOf(NodeID id, int nth) { return paramsOf(id)[(size_t)nth]->getName(lcxl::kScreenTextLength); }
    double loopStart() { return engine.getTransport().getDocumentState().loopStartBeat; }
    double loopEnd() { return engine.getTransport().getDocumentState().loopEndBeat; }
    bool loopOn() { return engine.getTransport().getDocumentState().loopEnabled; }
    void shift(bool held) { send(7, 63, held ? 127 : 0); }
};

constexpr int kPageUpCc = 106, kPageDownCc = 107;

} // namespace

TEST(MidiRemoteLaunchControlControlMode, TheKnobRowsRunTheSelectedModuleInCardOrderSixteenAPage) {
    ControlRig rig;
    const auto count = static_cast<int>(rig.paramsOf(rig.oscillator).size());
    ASSERT_GT(count, 16);
    rig.start(rig.oscillator);
    EXPECT_EQ(rig.job(0).kind, Kind::setting);
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.oscillator, 0));
    EXPECT_EQ(rig.job(15).setting, rig.nameOf(rig.oscillator, 15));
    EXPECT_EQ(rig.sink.lastLight(13), 0x27607f) << "the module's colour";
    EXPECT_EQ(rig.sink.lastText(13, 1), rig.job(0).setting);
    EXPECT_FALSE(rig.job(lcxl::kPageUp).available);
    ASSERT_TRUE(rig.job(lcxl::kPageDown).available);
    EXPECT_EQ(rig.job(lcxl::kPageDown).label, "Settings down");

    rig.press(kPageDownCc);
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.oscillator, 16));
    EXPECT_EQ(rig.sink.lastText(13, 1), rig.job(0).setting);
    EXPECT_TRUE(rig.job(lcxl::kPageUp).available);
    const int pages = (count + 15) / 16;
    for (int page = 2; page < pages; ++page)
        rig.press(kPageDownCc);
    if (count % 16 != 0) {
        EXPECT_FALSE(rig.job(count % 16).available) << "past the last setting";
    }
    EXPECT_FALSE(rig.job(lcxl::kPageDown).available);
    for (int page = 1; page < pages; ++page)
        rig.press(kPageUpCc);
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.oscillator, 0));
}

TEST(MidiRemoteLaunchControlControlMode, ATurnMovesTheSettingAsOneGesture) {
    ControlRig rig;
    rig.start(rig.filter);
    auto* param = rig.paramsOf(rig.filter)[1];
    GestureCount gestures;
    param->addListener(&gestures);
    const float before = param->getValue();
    rig.knob(1, 20);
    rig.knob(1, 110);
    EXPECT_NE(param->getValue(), before);
    EXPECT_EQ(rig.job(1).valueText, param->getCurrentValueAsText());
    EXPECT_EQ(gestures.begun, 1);
    rig.rest();
    EXPECT_EQ(gestures.ended, 1);
    param->removeListener(&gestures);
}

// A blend writes the live value many times a second; the screen and the knob's light keep to the one that is set.
TEST(MidiRemoteLaunchControlControlMode, AKnobASnapshotBlendMovesShowsItsRestingValue) {
    ControlRig rig;
    const NodeID delay = rig.add(std::make_unique<DelayModule>(), "delay");
    auto* snapshots = snapshotsOf(rig.engine.getGraph().getNodeForId(delay)->getProcessor());
    ASSERT_NE(snapshots, nullptr);
    auto first = snapshots->capture("A"), second = snapshots->capture("B");
    first.position[0] = 0.0f;
    second.position[0] = 1.0f;
    snapshots->setList({first, second});
    auto* param = snapshots->params().front();
    const int knob = param->getParameterIndex();
    ASSERT_LT(knob, 16) << "on the first page";
    const float resting = restingValueOf(*param);
    rig.start(delay);
    const auto text = rig.job(knob).valueText;
    param->setValue(resting < 0.5f ? 0.9f : 0.1f); // as the blend writes: no listener hears it
    ASSERT_NE(param->getValue(), resting);
    rig.remote.drain();
    EXPECT_FLOAT_EQ(rig.job(knob).value, resting);
    EXPECT_EQ(rig.job(knob).valueText, text);
}

TEST(MidiRemoteLaunchControlControlMode, ChangingTheSelectionEndsTheGestureAndShowsTheNewModuleFromItsFirstPage) {
    ControlRig rig;
    rig.start(rig.oscillator);
    rig.press(kPageDownCc);
    auto* param = rig.paramsOf(rig.oscillator)[16];
    GestureCount gestures;
    param->addListener(&gestures);
    rig.knob(0, 90);
    EXPECT_EQ(gestures.begun, 1);
    rig.select(rig.filter);
    EXPECT_EQ(gestures.ended, 1) << "the knob means something else now";
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.filter, 0));
    rig.select(rig.oscillator);
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.oscillator, 0));
    param->removeListener(&gestures);
}

TEST(MidiRemoteLaunchControlControlMode, AControlTheCardHidesLeavesTheKnobsWithoutAGraphChange) {
    ControlRig rig;
    rig.start(rig.filter);
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.filter, 0));
    rig.cardHidesFirstSetting = true;
    rig.rest();
    EXPECT_EQ(rig.job(0).setting, rig.nameOf(rig.filter, 1));
}

TEST(MidiRemoteLaunchControlControlMode, ADeletedModuleMidTurnLeavesTheKnobsDark) {
    ControlRig rig;
    rig.start(rig.filter);
    rig.knob(1, 90);
    rig.engine.getGraph().removeNode(rig.filter);
    rig.surfaces.refreshLayout();
    rig.knob(1, 40);
    rig.rest();
    EXPECT_FALSE(rig.job(1).available);
    EXPECT_EQ(rig.surfaces.launchControlForTest("xl")->activeGestureCount(), 0);
}

TEST(MidiRemoteLaunchControlControlMode, WithNoModuleTheKnobsAreDarkAndTheScreenSaysToSelectOne) {
    ControlRig rig;
    rig.start(NodeID());
    for (int i = 0; i < 16; ++i)
        EXPECT_FALSE(rig.job(i).available);
    EXPECT_EQ(rig.sink.lastLight(13), 0);
    EXPECT_EQ(rig.sink.lastText(lcxl::kStationaryTarget, 1), "Select a module");
    EXPECT_EQ(rig.sink.lastText(13, 2), "Select a module");
    EXPECT_TRUE(rig.job(kTempoKnob).available) << "the transport row needs no module";

    // A dark knob turned by hand is told where the setting stands once a module is selected.
    rig.sink.sent.clear();
    rig.knob(0, 70);
    rig.rest();
    auto* first = rig.paramsOf(rig.filter)[0];
    first->setValue(0.75f);
    rig.select(rig.filter);
    EXPECT_EQ(rig.sink.lastPosition(13), juce::roundToInt(first->getValue() * 127.0f));
    EXPECT_EQ(rig.sink.lastText(lcxl::kStationaryTarget, 1), rig.job(0).label);
}

TEST(MidiRemoteLaunchControlControlMode, ShiftPageWalksTheChannelsSignalPath) {
    ControlRig rig;
    // A module with one page of settings, so only Shift makes Page do anything.
    const NodeID amp = rig.add(std::make_unique<VCAModule>(), "amp");
    rig.columns[0].inserts[0].nodeId = amp;
    rig.start(amp);
    ASSERT_LE(rig.paramsOf(amp).size(), 16u);
    EXPECT_FALSE(rig.job(lcxl::kPageUp).available);
    EXPECT_FALSE(rig.job(lcxl::kPageDown).available);
    rig.shift(true);
    EXPECT_TRUE(rig.job(lcxl::kPageUp).available);
    EXPECT_EQ(rig.job(lcxl::kPageDown).label, "Next module");
    rig.press(kPageDownCc);
    EXPECT_EQ(rig.chosen, rig.columns[0].nodeId) << "the channel is the end of the path";
    EXPECT_FALSE(rig.job(lcxl::kPageDown).available);
    rig.press(kPageUpCc);
    rig.press(kPageUpCc);
    EXPECT_EQ(rig.chosen, rig.oscillator);
    EXPECT_FALSE(rig.job(lcxl::kPageUp).available);
    rig.shift(false);
    EXPECT_EQ(rig.job(lcxl::kPageDown).label, "Settings down");

    rig.select(rig.lfo); // in no chain
    rig.shift(true);
    EXPECT_FALSE(rig.job(lcxl::kPageUp).available);
    EXPECT_FALSE(rig.job(lcxl::kPageDown).available);
    rig.press(kPageDownCc);
    EXPECT_EQ(rig.chosen, rig.lfo);
}

TEST(MidiRemoteLaunchControlControlMode, ThePlayheadZoomAndHeightKnobsRunTheTimelineBothWays) {
    ControlRig rig;
    rig.start(rig.filter);
    rig.knob(kPlayheadKnob, 127);
    EXPECT_NEAR(rig.invoker.playhead, 32.0, 0.01);
    rig.knob(kPlayheadKnob, 0);
    EXPECT_NEAR(rig.invoker.playhead, 0.0, 0.01);

    rig.knob(kZoomKnob, 127);
    EXPECT_NEAR(rig.zoom.value, 512.0, 0.01);
    rig.knob(kZoomKnob, 0);
    EXPECT_NEAR(rig.zoom.value, 1.5, 0.001);
    rig.knob(kZoomKnob, 64);
    EXPECT_NEAR(rig.zoom.value, std::sqrt(1.5 * 512.0), 1.0) << "logarithmic: halfway is the geometric middle";

    rig.knob(kHeightKnob, 127);
    EXPECT_NEAR(rig.height.value, 3.0, 0.001);
    rig.knob(kHeightKnob, 0);
    EXPECT_NEAR(rig.height.value, 0.5, 0.001);

    // A change made in the app comes back to the knob once it rests.
    rig.rest();
    rig.sink.sent.clear();
    rig.invoker.playhead = 16.0;
    rig.zoom.value = 512.0;
    rig.height.value = 3.0;
    rig.remote.drain();
    EXPECT_EQ(rig.sink.lastPosition(29), 64);
    EXPECT_EQ(rig.sink.lastPosition(30), 127);
    EXPECT_EQ(rig.sink.lastPosition(31), 127);
}

TEST(MidiRemoteLaunchControlControlMode, TheLoopKnobsMoveOneEdgeAtATimeAndSwitchTheLoop) {
    ControlRig rig;
    rig.start(rig.filter);
    rig.knob(kLoopStartKnob, 0);
    EXPECT_DOUBLE_EQ(rig.loopStart(), 0.0);
    EXPECT_DOUBLE_EQ(rig.loopEnd(), 8.0);
    rig.knob(kLoopStartKnob, 127);
    EXPECT_DOUBLE_EQ(rig.loopStart(), 7.0) << "the start stays before the end";
    rig.knob(kLoopEndKnob, 127);
    EXPECT_DOUBLE_EQ(rig.loopEnd(), 32.0);
    rig.knob(kLoopEndKnob, 0);
    EXPECT_DOUBLE_EQ(rig.loopEnd(), 8.0) << "the end stays after the start";

    rig.knob(kLoopKnob, 127);
    EXPECT_TRUE(rig.loopOn());
    EXPECT_EQ(rig.job(kLoopKnob).valueText, "On");
    rig.knob(kLoopKnob, 63);
    EXPECT_FALSE(rig.loopOn());

    // Two edges inside one tick: the second builds on the first.
    rig.engine.getTransport().setLoop(4.0, 8.0, true);
    rig.router.handleMessage(kPort, juce::MidiMessage::controllerEvent(16, 13 + kLoopStartKnob, 0));
    rig.router.handleMessage(kPort, juce::MidiMessage::controllerEvent(16, 13 + kLoopEndKnob, 127));
    rig.remote.drain();
    EXPECT_DOUBLE_EQ(rig.loopStart(), 0.0);
    EXPECT_DOUBLE_EQ(rig.loopEnd(), 32.0);
    EXPECT_TRUE(rig.loopOn());

    // An edge past the knob's reach stays where it is when the other one moves.
    rig.engine.getTransport().setLoop(4.0, 64.0, false);
    rig.knob(kLoopStartKnob, 0);
    EXPECT_DOUBLE_EQ(rig.loopEnd(), 64.0);
}

TEST(MidiRemoteLaunchControlControlMode, TheTempoKnobCoversItsWindowOneBpmAStep) {
    ControlRig rig;
    rig.start(rig.filter);
    rig.knob(kTempoKnob, 127);
    EXPECT_DOUBLE_EQ(rig.invoker.bpm, 187.0);
    rig.knob(kTempoKnob, 0);
    EXPECT_DOUBLE_EQ(rig.invoker.bpm, 60.0);
    rig.knob(kTempoKnob, 30);
    EXPECT_NEAR(rig.invoker.bpm, 90.0, 1.0e-9);
    EXPECT_EQ(rig.job(kTempoKnob).valueText, "90 BPM");
    EXPECT_EQ(rig.sink.lastText(36, 2), "90 BPM");
}

TEST(MidiRemoteLaunchControlControlMode, TheMarkerKnobNeedsMarkersAndGoesToEachInTurn) {
    ControlRig rig;
    rig.start(rig.filter);
    EXPECT_FALSE(rig.job(kMarkerKnob).available);
    EXPECT_EQ(rig.sink.lastText(35, 2), "No markers");
    rig.knob(kMarkerKnob, 127);
    EXPECT_EQ(rig.invoker.writes, 0);
    rig.rest();

    const int layout = rig.jobs().layoutRevision;
    rig.markerList = {{4.0, "Verse"}, {12.0, "Drop"}, {24.0, "Outro"}};
    rig.remote.drain();
    EXPECT_GT(rig.jobs().layoutRevision, layout);
    ASSERT_TRUE(rig.job(kMarkerKnob).available);
    rig.knob(kMarkerKnob, 127);
    EXPECT_DOUBLE_EQ(rig.invoker.playhead, 24.0);
    EXPECT_EQ(rig.job(kMarkerKnob).valueText, "Outro");
    const int writes = rig.invoker.writes;
    rig.knob(kMarkerKnob, 120);
    EXPECT_EQ(rig.invoker.writes, writes) << "still the same marker";
    rig.knob(kMarkerKnob, 0);
    EXPECT_DOUBLE_EQ(rig.invoker.playhead, 4.0);
}

TEST(MidiRemoteLaunchControlControlMode, YourOwnAssignmentKeepsATransportKnob) {
    ControlRig rig;
    rig.remote.setDefaultTakeover(Takeover::jump);
    rig.start(rig.filter);
    rig.assign(kTempoKnob, "cutoff");
    EXPECT_TRUE(rig.job(kTempoKnob).own);
    rig.knob(kTempoKnob, 0);
    EXPECT_FLOAT_EQ(rig.filterParam("cutoff"), 0.0f);
    EXPECT_DOUBLE_EQ(rig.invoker.bpm, 120.0);
}

TEST(MidiRemoteLaunchControlControlMode, TheMixerKeepsItsPageOfSendsThroughControlMode) {
    ControlRig rig;
    rig.addSends(3);
    rig.chosen = rig.oscillator;
    rig.bind();
    rig.press(kPageDownCc);
    ASSERT_EQ(rig.job(0).setting, "Bus 3");
    rig.send(7, 30, 2);
    rig.press(kPageDownCc);
    rig.send(7, 30, 1);
    EXPECT_EQ(rig.job(0).setting, "Bus 3");
}
