// A Launch Control XL 3 running the mixer (docs/control/midi-remote-launch-control-xl3.md): what each control does,
// channel and send paging, the user's own assignments winning and handing back, and the lights following it all. Fed
// through the real RemoteSinkRouter and RemoteEngine, as AudioEngine hands a port's messages over.

#include "LaunchControlRig.h"

using namespace lcxl_rig;

using namespace synth;
using namespace synth::midi;
using Kind = LaunchControlJob::Kind;
using NodeID = juce::AudioProcessorGraph::NodeID;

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
    EXPECT_FALSE(rig.job(0).available) << "with no module selected the settings knobs are dark";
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
