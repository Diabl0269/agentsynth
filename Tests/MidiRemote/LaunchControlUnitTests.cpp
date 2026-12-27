// A Launch Control XL 3 running the mixer (docs/control/midi-remote-launch-control-xl3.md): what each control does,
// channel and send paging, the user's own assignments winning and handing back, and the lights following it all. Fed
// through the real RemoteSinkRouter and RemoteEngine, as AudioEngine hands a port's messages over.

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MidiRemote/ControllerTemplates.h"
#include "MidiRemote/Surface/SurfaceController.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FilterModule.h"
#include "UI/Mixer/MixerFaderTaper.h"

#include <algorithm>
#include <gtest/gtest.h>
#include <set>
#include <vector>

using namespace synth;
using namespace synth::midi;
using Kind = LaunchControlJob::Kind;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

constexpr const char* kPort = "fake-lcxl3";
constexpr const char* kMcuPort = "fake-mcu";
constexpr const char* kFilterUuid = "filter";

class Invoker : public RemoteActionInvoker {
public:
    explicit Invoker(AudioEngine& engine)
        : engine_(engine) {}
    void invokeRemoteCommand(juce::CommandID) override {}
    double getContinuousValue(ContinuousTargetKind) override { return 0.0; }
    void setContinuousValue(ContinuousTargetKind, double) override {}
    bool getContinuousWindow(ContinuousTargetKind, double&, double&) override { return false; }
    void invokeNodeCommand(NodeID node, NodeCommandKind) override {
        auto* strip = dynamic_cast<ChannelStripModule*>(engine_.getGraph().getNodeForId(node)->getProcessor());
        engine_.setChannelStripSoloed(node, !strip->isSoloed());
    }

private:
    AudioEngine& engine_;
};

class RecordingSink : public RemoteFeedbackSink {
public:
    void sendFeedback(const ControllerProfile::Input& output, const juce::MidiMessage& m) override {
        if (output.identifier == "lcxl3-out")
            sent.push_back(m);
    }
    // The last colour sent to a control, 7 bits a channel; -1 when none was.
    int lastLight(int ccNumber) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
            const auto* d = it->getRawData();
            if (it->isSysEx() && it->getRawDataSize() == 13 && d[6] == 0x01 && d[7] == 0x53 && d[8] == ccNumber)
                return d[9] << 16 | d[10] << 8 | d[11];
        }
        return -1;
    }
    int lastPosition(int ccNumber) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it)
            if (it->isController() && it->getChannel() == 16 && it->getControllerNumber() == ccNumber)
                return it->getControllerValue();
        return -1;
    }
    std::vector<juce::MidiMessage> sent;
};

struct Rig {
    double nowMs = 1000.0;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    AppUndoManager undo;
    RemoteEngine remote;
    Invoker invoker{engine};
    RecordingSink sink;
    RemoteSinkRouter router{remote};
    SurfaceController surfaces{remote, router, engine.getGraph(), invoker, /*bindsHardware=*/true};
    ControllerProfile profile;
    std::vector<MixerColumn> columns;
    std::set<int> armed;
    std::vector<int> armPresses;
    NodeID selected;

    explicit Rig(int strips) {
        EXPECT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", profile));
        profile.id = "xl";
        profile.input = {kPort, "LCXL3 1 DAW Out"};
        for (int i = 0; i < strips; ++i) {
            auto node = engine.getGraph().addNode(std::make_unique<ChannelStripModule>());
            node->properties.set("uuid", "strip-" + juce::String(i));
            MixerColumn column;
            column.nodeId = node->nodeID;
            column.name = "Ch " + juce::String(i + 1);
            column.colour = juce::Colour(0xff000000u + static_cast<juce::uint32>(0x100000 + i * 0x0a0a0a));
            columns.push_back(column);
        }
        auto filter = engine.getGraph().addNode(std::make_unique<FilterModule>());
        filter->properties.set("uuid", kFilterUuid);

        const auto clock = [this] { return nowMs; };
        remote.setClock(clock);
        remote.setSources({kPort, kMcuPort});
        remote.setFeedbackSink(&sink);
        surfaces.setClock(clock);
        surfaces.setUndoManager(&undo);
        surfaces.setFeedbackSink(&sink);
        surfaces.setColumnsProvider([this] { return columns; });
        surfaces.hooks.selectNode = [this](NodeID node) { selected = node; };
        surfaces.hooks.isNodeSelected = [this](NodeID node) { return node == selected; };
        surfaces.hooks.toggleTrackArm = [this](TrackId track) {
            const int id = static_cast<int>(track.value);
            armPresses.push_back(id);
            if (armed.erase(id) == 0)
                armed.insert(id);
        };
        surfaces.hooks.isTrackArmed = [this](TrackId track) { return armed.count(static_cast<int>(track.value)) > 0; };
        engine.setRemoteMessageSink(&router);
    }
    ~Rig() {
        engine.setRemoteMessageSink(nullptr);
        surfaces.detachAll();
        remote.endAllGestures();
    }

    // Binding is separate from construction so a test can add sends and tracks first.
    void bind(std::vector<ControllerProfile> others = {}) {
        others.push_back(profile);
        remote.setProfiles(others);
        remote.reconcile(engine.getGraph());
        surfaces.setProfiles(others);
        surfaces.refreshLayout();
        remote.setHandshakeFeedbackOutputs({{"xl", output()}});
        surfaces.setHandshakeOutputs({{"xl", output()}});
        remote.drain();
    }
    static ControllerProfile::Input output() { return {"lcxl3-out", "LCXL3 1 DAW In"}; }

    bool send(int channel, int number, int value) {
        const auto m = juce::MidiMessage::controllerEvent(channel, number, value);
        const bool consumed = router.handleMessage(kPort, m);
        remote.drain();
        return consumed;
    }
    void press(int number) {
        send(1, number, 127);
        send(1, number, 0);
    }
    void knob(int index, int value) { send(16, 13 + index, value); }
    void fader(int index, int value) { send(16, 5 + index, value); }
    void rest() {
        nowMs += 1000.0;
        remote.drain();
    }
    void assign(int controlIndex, const juce::String& paramId, int page = 1) {
        const auto spec = lcxl::specOf(controlIndex);
        const auto it = std::find_if(profile.controls.begin(), profile.controls.end(),
                                     [&](const Control& c) { return c.message == spec; });
        Assignment a;
        a.id = "own";
        a.control = {profile.id, it->id};
        a.spec = spec;
        a.target.kind = Target::Kind::parameter;
        a.target.parameter.nodeUuid = kFilterUuid;
        a.target.parameter.paramId = paramId;
        a.takeover = Takeover::jump;
        a.page = page;
        remote.setAssignments({a});
        remote.reconcile(engine.getGraph());
        remote.drain();
    }
    void clearAssignments() {
        remote.setAssignments({});
        remote.reconcile(engine.getGraph());
        remote.drain();
    }

    ChannelStripModule& strip(int i) {
        return *dynamic_cast<ChannelStripModule*>(
            engine.getGraph().getNodeForId(columns[(size_t)i].nodeId)->getProcessor());
    }
    float param(int i, const juce::String& id) { return findParameterByID(&strip(i), id)->getValue(); }
    float filterParam(const juce::String& id) {
        for (auto* node : engine.getGraph().getNodes())
            if (auto* f = dynamic_cast<FilterModule*>(node->getProcessor()))
                return findParameterByID(f, id)->getValue();
        return -1.0f;
    }
    float faderAt(int i) {
        auto* gain = findParameterByID(&strip(i), "gain");
        return synth::ui::faderDbToFraction(gain->convertFrom0to1(gain->getValue()));
    }
    const LaunchControlJobs& jobs() { return *surfaces.jobsFor("xl"); }
    const LaunchControlJob& job(int index) { return jobs().controls[(size_t)index]; }
    int bank() { return surfaces.launchControlForTest("xl")->bankOffset(); }

    void addSends(int count) {
        for (int s = 0; s < count; ++s) {
            MixerSendEntry entry;
            entry.slot = s;
            entry.targetNodeId = columns.back().nodeId;
            entry.targetName = "Bus " + juce::String(s + 1);
            columns.front().sends.push_back(entry);
        }
    }
};

TrackId trackId(int n) {
    TrackId id;
    id.value = static_cast<decltype(id.value)>(n);
    return id;
}

} // namespace

TEST(MidiRemoteLaunchControlUnit, FaderKnobSoloAndMuteRunTheirChannel) {
    Rig rig(3);
    rig.remote.setDefaultTakeover(Takeover::jump);
    rig.bind();
    rig.fader(1, 127);
    EXPECT_NEAR(rig.faderAt(1), 1.0f, 0.01f);
    rig.knob(16 + 2, 0);
    EXPECT_FLOAT_EQ(rig.param(2, "pan"), 0.0f);
    rig.press(37);
    EXPECT_TRUE(rig.strip(0).isSoloed());
    EXPECT_TRUE(rig.job(lcxl::kTopButton).lit);
    EXPECT_EQ(rig.sink.lastLight(37), 0x7f691e) << "solo's own yellow, not the channel's colour";
    rig.press(46);
    EXPECT_TRUE(rig.strip(1).isMuted());
    EXPECT_FALSE(rig.job(lcxl::kFader + 5).available) << "no channel there";
    rig.fader(5, 90); // and moving it does nothing
}

TEST(MidiRemoteLaunchControlUnit, OneMoveIsOneGestureThatEndsWhenTheControlRests) {
    Rig rig(2);
    rig.bind();
    auto* unit = rig.surfaces.launchControlForTest("xl");
    rig.knob(16, 30);
    rig.knob(16, 31);
    EXPECT_EQ(unit->activeGestureCount(), 1);
    rig.rest();
    EXPECT_EQ(unit->activeGestureCount(), 0);
}

TEST(MidiRemoteLaunchControlUnit, KnobRowsAreTheSendsAndPageShowsTheNextPair) {
    Rig rig(2);
    rig.addSends(3);
    rig.bind();
    EXPECT_EQ(rig.job(0).kind, Kind::send);
    EXPECT_EQ(rig.job(0).setting, "Bus 1");
    EXPECT_FALSE(rig.job(1).available) << "channel 2 sends nowhere";
    rig.knob(8, 127);
    EXPECT_FLOAT_EQ(rig.param(0, ChannelStripModule::getSendLevelParameterId(1)), 1.0f);

    EXPECT_FALSE(rig.job(lcxl::kPageUp).available);
    EXPECT_TRUE(rig.job(lcxl::kPageDown).available);
    rig.press(107);
    EXPECT_EQ(rig.job(0).setting, "Bus 3");
    EXPECT_FALSE(rig.job(8).available);
    EXPECT_TRUE(rig.job(lcxl::kPageUp).available);
    EXPECT_FALSE(rig.job(lcxl::kPageDown).available);
    EXPECT_EQ(rig.sink.lastLight(107), 0) << "nowhere left to go";
    rig.press(107);
    EXPECT_EQ(rig.job(0).setting, "Bus 3");
    rig.press(106);
    EXPECT_EQ(rig.job(0).setting, "Bus 1");
}

TEST(MidiRemoteLaunchControlUnit, TrackMovesOneChannelAndShiftTrackEight) {
    Rig rig(12);
    rig.bind();
    EXPECT_FALSE(rig.job(lcxl::kTrackLeft).available);
    rig.press(102);
    EXPECT_EQ(rig.bank(), 1);
    EXPECT_EQ(rig.job(lcxl::kFader).label, "Ch 2");
    rig.send(7, 63, 127);
    rig.press(102);
    EXPECT_EQ(rig.bank(), 4) << "the last eight channels fill the device";
    EXPECT_FALSE(rig.job(lcxl::kTrackRight).available);
    rig.press(103);
    EXPECT_EQ(rig.bank(), 0);
    rig.send(7, 63, 0);
    EXPECT_EQ(rig.sink.lastLight(103), 0);
}

TEST(MidiRemoteLaunchControlUnit, AFaderScalesFromWhereItStandsAfterTheChannelsMove) {
    Rig rig(9);
    rig.bind();
    rig.fader(0, 64);
    const float before = rig.faderAt(1);
    rig.press(102);
    rig.fader(0, 66);
    EXPECT_NE(rig.faderAt(1), before);
    EXPECT_NEAR(rig.faderAt(1), before, 0.05f) << "no jump to the fader's own place";
}

TEST(MidiRemoteLaunchControlUnit, ArmIsTheOneTrackFeedingTheChannelAndRestsForNoneOrTwo) {
    Rig rig(3);
    rig.columns[0].feedingTracks = {trackId(7)};
    rig.columns[2].feedingTracks = {trackId(8), trackId(9)};
    rig.bind();
    rig.press(65);
    EXPECT_EQ(rig.job(lcxl::kTopButton).kind, Kind::arm);
    EXPECT_FALSE(rig.job(lcxl::kTopButton + 1).available);
    EXPECT_FALSE(rig.job(lcxl::kTopButton + 2).available);
    rig.press(37);
    rig.press(38);
    rig.press(39);
    EXPECT_EQ(rig.armPresses, std::vector<int>{7});
    EXPECT_TRUE(rig.job(lcxl::kTopButton).lit);

    const int lit = rig.sink.lastLight(37);
    rig.armed.clear(); // disarmed in the timeline
    rig.remote.drain();
    EXPECT_NE(rig.sink.lastLight(37), lit);
}

TEST(MidiRemoteLaunchControlUnit, SelectHandsTheChannelToTheApp) {
    Rig rig(2);
    rig.bind();
    rig.press(66);
    rig.press(46);
    EXPECT_EQ(rig.selected, rig.columns[1].nodeId);
    EXPECT_FALSE(rig.strip(1).isMuted());
    EXPECT_TRUE(rig.job(lcxl::kBottomButton + 1).lit);
}

TEST(MidiRemoteLaunchControlUnit, AnOwnAssignmentWinsInBothModesAndClearingItBringsTheJobBack) {
    Rig rig(2);
    rig.remote.setDefaultTakeover(Takeover::jump);
    rig.bind();
    const float volume = rig.faderAt(0);
    const int pan = lcxl::kKnob + 16;
    rig.assign(lcxl::kFader, "cutoff");
    EXPECT_TRUE(rig.job(lcxl::kFader).own);
    for (const int mode : {2, 1}) {
        rig.send(7, 30, mode);
        rig.fader(0, mode == 2 ? 0 : 127);
        EXPECT_FLOAT_EQ(rig.filterParam("cutoff"), mode == 2 ? 0.0f : 1.0f);
        EXPECT_FLOAT_EQ(rig.faderAt(0), volume);
    }
    rig.clearAssignments();
    EXPECT_FALSE(rig.job(lcxl::kFader).own);
    rig.fader(0, 0);
    EXPECT_NEAR(rig.faderAt(0), 0.0f, 0.01f);

    // A knob: its light and its position are sent again when it changes hands, both ways.
    const int light = rig.sink.lastLight(29);
    rig.sink.sent.clear();
    rig.assign(pan, "cutoff");
    EXPECT_NE(rig.sink.lastLight(29), light);
    EXPECT_NE(rig.sink.lastPosition(29), 64);
    rig.sink.sent.clear();
    rig.clearAssignments();
    EXPECT_EQ(rig.sink.lastLight(29), light);
    EXPECT_EQ(rig.sink.lastPosition(29), 64);
}

TEST(MidiRemoteLaunchControlUnit, AnOwnAssignmentStillReadsAsOwnWhileTheDeviceIsUnplugged) {
    Rig rig(1);
    rig.bind();
    rig.remote.setSources({});
    rig.assign(lcxl::kFader, "cutoff");
    EXPECT_TRUE(rig.job(lcxl::kFader).own);
    EXPECT_FALSE(rig.job(lcxl::kFader + 8).own);
    rig.assign(lcxl::kFader, "cutoff", 2);
    EXPECT_FALSE(rig.job(lcxl::kFader).own) << "another page's";
}

TEST(MidiRemoteLaunchControlUnit, AnAssignmentOnAnotherPageLeavesTheAutomaticJobAlone) {
    Rig rig(1);
    rig.bind();
    rig.assign(lcxl::kFader, "cutoff", 2);
    EXPECT_FALSE(rig.job(lcxl::kFader).own);
    rig.remote.setActivePage("xl", 2);
    rig.remote.drain();
    EXPECT_TRUE(rig.job(lcxl::kFader).own);
}

TEST(MidiRemoteLaunchControlUnit, AnOwnControlThatAlsoPassesItsMidiOnDoesNotMoveTheMixer) {
    Rig rig(1);
    rig.profile.passMapped = true;
    rig.bind();
    rig.assign(lcxl::kFader, "cutoff");
    const float volume = rig.faderAt(0);
    EXPECT_FALSE(rig.send(16, 5, 10));
    EXPECT_FALSE(rig.send(16, 5, 90));
    EXPECT_FLOAT_EQ(rig.faderAt(0), volume);
    EXPECT_TRUE(rig.send(16, 6, 10)) << "a control with nothing assigned never reaches the patch";
}

TEST(MidiRemoteLaunchControlUnit, AnArmedLearnHearsTheControlAndNeverTheModeReport) {
    Rig rig(1);
    rig.bind();
    std::vector<LearnResult> learned;
    rig.remote.onLearned = [&](const LearnResult& r) { learned.push_back(r); };
    const float pan = rig.param(0, "pan");
    rig.remote.armLearn({});
    rig.send(7, 30, 2);
    rig.rest();
    EXPECT_TRUE(learned.empty());
    EXPECT_EQ(rig.jobs().mode, LaunchControlMode::control);
    rig.send(7, 30, 1);
    rig.knob(16, 10);
    rig.knob(16, 20);
    rig.rest();
    ASSERT_EQ(learned.size(), 1u);
    EXPECT_EQ(learned[0].spec.number, 29);
    EXPECT_FLOAT_EQ(rig.param(0, "pan"), pan);
}

TEST(MidiRemoteLaunchControlUnit, ACustomModeRestsTheJobsAndComingBackSendsEverythingAgain) {
    Rig rig(1);
    rig.remote.setDefaultTakeover(Takeover::jump);
    rig.bind();
    const float volume = rig.faderAt(0);
    rig.sink.sent.clear();
    rig.send(7, 30, 6);
    EXPECT_EQ(rig.jobs().mode, LaunchControlMode::custom);
    rig.fader(0, 0);
    EXPECT_FLOAT_EQ(rig.faderAt(0), volume);
    EXPECT_TRUE(rig.sink.sent.empty()) << "the device draws its own custom modes";
    rig.send(7, 30, 1);
    EXPECT_NE(rig.sink.lastLight(37), -1);
    EXPECT_EQ(rig.sink.lastPosition(29), 64);
}

TEST(MidiRemoteLaunchControlUnit, TheAppsModeSwitchWorksWithNoReportFromTheDevice) {
    Rig rig(1);
    rig.bind();
    rig.sink.sent.clear();
    rig.surfaces.selectMode("xl", LaunchControlMode::control);
    rig.remote.drain();
    EXPECT_EQ(rig.jobs().mode, LaunchControlMode::control);
    const bool told = std::any_of(rig.sink.sent.begin(), rig.sink.sent.end(), [](const juce::MidiMessage& m) {
        return m.isController() && m.getChannel() == 7 && m.getControllerNumber() == 30 && m.getControllerValue() == 2;
    });
    EXPECT_TRUE(told);
    EXPECT_FALSE(rig.job(0).available) << "Control mode's knobs rest until they have jobs of their own";
    rig.press(37);
    EXPECT_TRUE(rig.strip(0).isSoloed()) << "faders and buttons keep running the mixer";
}

TEST(MidiRemoteLaunchControlUnit, NothingIsSentWithoutAnOpenHandshake) {
    Rig rig(2);
    rig.bind();
    rig.surfaces.setHandshakeOutputs({});
    rig.sink.sent.clear();
    rig.press(37);
    rig.knob(16, 5);
    rig.rest();
    EXPECT_TRUE(rig.sink.sent.empty());
    EXPECT_TRUE(rig.strip(0).isSoloed()) << "the controls still work";
}

TEST(MidiRemoteLaunchControlUnit, ATransientFocusBankMappingYieldsToTheAutomaticJobOutsideCustomModes) {
    Rig rig(1);
    rig.remote.setDefaultTakeover(Takeover::jump);
    rig.bind();
    Assignment follow;
    follow.id = "focus";
    const auto spec = lcxl::specOf(16);
    follow.control = {"xl",
                      std::find_if(rig.profile.controls.begin(), rig.profile.controls.end(), [&](const Control& c) {
                          return c.message == spec;
                      })->id};
    follow.spec = spec;
    follow.target.kind = Target::Kind::parameter;
    follow.target.parameter.nodeUuid = kFilterUuid;
    follow.target.parameter.paramId = "cutoff";
    follow.takeover = Takeover::jump;
    rig.remote.setTransientAssignments({follow});
    rig.remote.reconcile(rig.engine.getGraph());
    rig.remote.drain();
    EXPECT_FALSE(rig.job(16).own);
    const float cutoff = rig.filterParam("cutoff");
    rig.knob(16, 0);
    EXPECT_FLOAT_EQ(rig.param(0, "pan"), 0.0f);
    EXPECT_FLOAT_EQ(rig.filterParam("cutoff"), cutoff);
    rig.send(7, 30, 6);
    rig.knob(16, 0);
    EXPECT_FLOAT_EQ(rig.filterParam("cutoff"), 0.0f) << "a Custom mode leaves the knobs to the focus bank";
}

TEST(MidiRemoteLaunchControlUnit, AMackieControlBesideItKeepsChannelsOfItsOwn) {
    Rig rig(20);
    ControllerProfile mackie;
    mackie.id = "mcu";
    mackie.input = {kMcuPort, "Fake MCU"};
    mackie.protocol = ControllerProtocol::mcu;
    rig.bind({mackie});
    EXPECT_EQ(rig.surfaces.boundUnitCount(), 2);
    rig.press(102);
    EXPECT_EQ(rig.bank(), 1);
    EXPECT_EQ(rig.surfaces.bankOffset(), 0);
    rig.router.handleMessage(kMcuPort, juce::MidiMessage::noteOn(1, mcu::kMuteFirstNote, (juce::uint8)127));
    rig.remote.drain();
    EXPECT_TRUE(rig.strip(0).isMuted());
    EXPECT_FALSE(rig.strip(1).isMuted());
}

TEST(MidiRemoteLaunchControlUnit, AValueMoveIsNotALayoutChange) {
    Rig rig(1);
    rig.bind();
    rig.rest();
    const int layout = rig.jobs().layoutRevision;
    const int revision = rig.jobs().revision;
    rig.remote.drain();
    EXPECT_EQ(rig.jobs().revision, revision) << "an idle tick changes nothing";
    rig.knob(16, 5);
    EXPECT_EQ(rig.jobs().layoutRevision, layout);
    EXPECT_GT(rig.jobs().revision, revision);
}

TEST(MidiRemoteLaunchControlUnit, RemovingAChannelMidMoveIsSafeAndRemovingTheProfileUnbinds) {
    Rig rig(2);
    rig.bind();
    rig.knob(17, 5);
    rig.engine.getGraph().removeNode(rig.columns[1].nodeId);
    rig.columns.pop_back();
    rig.surfaces.refreshLayout();
    rig.rest();
    EXPECT_FALSE(rig.job(17).available);
    rig.surfaces.setProfiles({});
    EXPECT_EQ(rig.surfaces.jobsFor("xl"), nullptr);
    EXPECT_FALSE(rig.router.owns(kPort));
}
