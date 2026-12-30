// "Scan song" in the whole app (docs/architecture/channel-listening.md#scanning-the-whole-song). The render owns the
// engine while every control of the app still works, so most of these press one of them in the middle of a scan and
// check that the live engine is itself again and that the press did what it does without a scan. The app runs on the
// silent audio device, so a device left detached shows.

#include "../../TestWait.h"
#include "../../UI/ModuleViews/AllEqs/AllEqsAppRig.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AutomationLaunch.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "ProjectBundle.h"
#include "ShortcutManager/AppCommands.h"
#include "TestPaths.h"
#include "Timeline/AutomationRecorder.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Mixer/MixerInsertList/MixerChainAdd.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"
#include "UI/ModuleViews/EQScan/EqClashScan.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"

#include <cstdlib>
#include <gtest/gtest.h>
#include <juce_events/juce_events.h>

namespace {
using State = synth::ui::EqClashScan::State;
using Panel = synth::ui::TimelinePanelComponent;

/** For the app's launch: the engine then runs on a silent device's own thread, which a test may detach and attach. */
struct SilentDeviceLaunch {
    SilentDeviceLaunch() { setenv(synth::kNoAudioDeviceEnvVar, "1", 1); }
    ~SilentDeviceLaunch() { unsetenv(synth::kNoAudioDeviceEnvVar); }
};

/** Two oscillator tracks, each with an EQ on its channel, holding the same low note over bars 5 to 8 of a longer song.
 *  Outside those bars the second one is far above the first. */
struct SongRig
    : private SilentDeviceLaunch
    , synth::test::AllEqsAppRig {
    static constexpr double kSongBeats = 64.0;
    synth::TrackId bass, lead;
    juce::String bassStrip, leadStrip, bassEq, leadEq;

    SongRig() {
        app->newPatchForTest(); // without the base's two tracks
        auto& engine = app->getAudioEngine();
        engine.resumeDeviceCallback();
        EXPECT_TRUE(engine.isReceivingDeviceCallbacks());
        bass = addTrack(bassStrip, bassEq);
        lead = addTrack(leadStrip, leadEq);
        addNote(bass, 0.0, kSongBeats, 45);
        addNote(lead, 0.0, 16.0, 100);
        addNote(lead, 16.0, 16.0, 45);
        addNote(lead, 32.0, kSongBeats - 32.0, 100);
        app->getUndoManager().clearUndoHistory();
        settleTransport();
        engine.getTransport().setLoop(4.0, 12.0, true);
        engine.getTransport().locateBeat(6.0);
        settleTransport();
        waitForBeat(6.0);
    }

    synth::ui::EqClashScan& scan() { return *app->getGraphEditor().getCardKeyboard().getEqClashScan(); }
    synth::TransportService& transport() { return app->getAudioEngine().getTransport(); }
    synth::TimelineDoc& doc() { return app->getTimelineDoc(); }

    /** Tempo and loop edits become undo steps on the app's own clock, not the test's. */
    void settleTransport() {
        app->pollTransportEditsForTest(++pollMs * 1000);
        app->pollTransportEditsForTest(++pollMs * 1000);
    }
    void waitForBeat(double beat) {
        synth::test::waitUntil([&] { return std::abs(transport().getPositionSnapshot().ppq - beat) < 0.01; }, 60000);
        ASSERT_NEAR(transport().getPositionSnapshot().ppq, beat, 0.01);
    }
    void startAndRenderSome() {
        ASSERT_EQ(scan().problem(), juce::String());
        scan().start();
        ASSERT_EQ(scan().state(), State::Scanning);
        ASSERT_FALSE(app->getAudioEngine().isReceivingDeviceCallbacks());
        synth::test::waitUntil([&] { return scan().progress() > 0.02; }, 60000);
        ASSERT_EQ(scan().state(), State::Scanning) << "nothing the app does by itself may end a scan";
        ASSERT_GT(scan().progress(), 0.02);
    }
    void scanToTheEnd() {
        startAndRenderSome();
        synth::test::waitUntil([&] { return scan().state() != State::Scanning; }, 120000);
        ASSERT_EQ(scan().state(), State::Done);
    }
    /** Everything a render borrows is back. */
    void expectLive() {
        EXPECT_NE(scan().state(), State::Scanning);
        EXPECT_TRUE(app->getAudioEngine().isReceivingDeviceCallbacks()) << "no sound any more";
        EXPECT_FALSE(transport().isDisplayHeld()) << "the readouts stand still";
        EXPECT_EQ(scan().problem(), juce::String()) << "still taken for a running render";
    }
    /** ... and nothing of the user's moved either. */
    void expectAsBefore() {
        expectLive();
        const auto now = transport().getPositionSnapshot();
        EXPECT_FALSE(now.playing);
        EXPECT_NEAR(now.ppq, 6.0, 0.01);
        EXPECT_TRUE(now.looping);
        EXPECT_DOUBLE_EQ(now.loopStartPpq, 4.0);
        EXPECT_DOUBLE_EQ(now.loopEndPpq, 12.0);
        EXPECT_TRUE(transport().getDocumentState().loopEnabled);
    }
    void run(juce::CommandID command) { app->perform(juce::ApplicationCommandTarget::InvocationInfo(command)); }

    juce::uint32 pollMs = 1000;

    synth::TrackId addTrack(juce::String& strip, juce::String& eqUuid) {
        app->simulateAddInstrumentTrackClick(Panel::kAddInstrumentOscillatorMenuId);
        const auto track = doc().getTracks().back();
        auto& graph = app->getAudioEngine().getGraph();
        auto& macros = app->getGraphEditor().getMacros();
        const auto mixer = synth::buildMixerSnapshot(graph, doc(), macros);
        for (const auto& column : mixer.columns) {
            if (column.feedingTracks != std::vector<synth::TrackId>{track.id})
                continue;
            strip = column.uuid;
            const auto chain = synth::ui::chainOf(column);
            const auto target = synth::ui::addAtEnd(&graph, chain);
            EXPECT_TRUE(target.has_value());
            const auto added = synth::ui::addToChain(app->getGraphEditor(), app->getUndoManager(), macros, chain,
                                                     "Parametric EQ", *target);
            EXPECT_NE(graph.getNodeForId(added), nullptr);
            eqUuid = synth::AIStateMapper::ensureNodeUuid(graph.getNodeForId(added));
            break;
        }
        EXPECT_TRUE(eqUuid.isNotEmpty());
        return track.id;
    }
    void addNote(synth::TrackId track, double start, double length, int pitch) {
        const auto clip = doc().addClip(track, start, length, "Part");
        synth::MidiNote note;
        note.lengthBeats = length;
        note.pitch = pitch;
        EXPECT_TRUE(doc().addNote(clip, note).isValid());
    }
};
} // namespace

TEST(ClashScanInTheApp, FindsTheClashingBarsForEveryEqInOneScanAndPutsTheEngineBack) {
    SongRig rig;
    EXPECT_EQ(rig.scan().state(), State::Idle);
    EXPECT_FALSE(rig.scan().scannedEq(rig.bassEq));
    EXPECT_EQ(rig.scan().scannedMap(), nullptr);
    const int edits = rig.app->getUndoManager().getEditSerial();
    rig.scanToTheEnd();
    rig.expectAsBefore();
    EXPECT_EQ(rig.app->getUndoManager().getEditSerial(), edits) << "a scan is not an edit";

    const auto places = rig.scan().placesFor(rig.bassEq, rig.leadStrip);
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].firstBar, 5);
    EXPECT_EQ(places[0].lastBar, 8);
    EXPECT_DOUBLE_EQ(places[0].startBeat, 16.0);
    EXPECT_DOUBLE_EQ(places[0].endBeat, 32.0);
    EXPECT_TRUE(rig.scan().scannedEq(rig.bassEq));
    EXPECT_FALSE(rig.scan().wasSilent(rig.bassEq));
    EXPECT_DOUBLE_EQ(rig.scan().scannedEndBeat(), SongRig::kSongBeats);
    ASSERT_NE(rig.scan().scannedMap(), nullptr);

    // The other EQ of the project answers from the same scan.
    const auto others = rig.scan().placesFor(rig.leadEq, rig.bassStrip);
    ASSERT_EQ(others.size(), 1u);
    EXPECT_EQ(others[0].firstBar, 5);
    EXPECT_EQ(others[0].lastBar, 8);
    EXPECT_EQ(rig.scan().state(), State::Done);
}

TEST(ClashScanInTheApp, CancelPutsEverythingBackAndKeepsTheOlderResult) {
    SongRig rig;
    rig.startAndRenderSome();
    rig.scan().cancel();
    rig.expectAsBefore();
    EXPECT_EQ(rig.scan().state(), State::Idle) << "nothing was found out yet";

    rig.scanToTheEnd();
    rig.startAndRenderSome();
    EXPECT_EQ(rig.scan().placesFor(rig.bassEq, rig.leadStrip).size(), 1u) << "the older result answers meanwhile";
    rig.scan().cancel();
    rig.expectAsBefore();
    EXPECT_EQ(rig.scan().state(), State::Done);
    EXPECT_EQ(rig.scan().placesFor(rig.bassEq, rig.leadStrip).size(), 1u);
}

TEST(ClashScanInTheApp, AnEditAnUndoAndARedoEndTheScanBeforeTheyHappen) {
    SongRig rig;
    auto& undo = rig.app->getUndoManager();
    rig.startAndRenderSome();
    const auto clips = [&] { return rig.doc().getTrack(rig.lead)->clips.size(); };
    const auto before = clips();
    bool attachedAtTheEdit = false;
    undo.recordTimelineChange(rig.doc(), [&] {
        attachedAtTheEdit = rig.app->getAudioEngine().isReceivingDeviceCallbacks();
        rig.doc().addClip(rig.lead, 70.0, 4.0, "More");
    });
    EXPECT_TRUE(attachedAtTheEdit) << "the edit ran while the render still owned the engine";
    rig.expectAsBefore();

    rig.startAndRenderSome();
    ASSERT_TRUE(undo.undo());
    rig.expectAsBefore();
    EXPECT_EQ(clips(), before);

    rig.startAndRenderSome();
    ASSERT_TRUE(undo.redo());
    rig.expectAsBefore();
    EXPECT_EQ(clips(), before + 1);
}

TEST(ClashScanInTheApp, DeletingACardAndAddingATrackEndTheScan) {
    SongRig rig;
    rig.startAndRenderSome();
    auto& graph = rig.app->getAudioEngine().getGraph();
    const auto node = synth::ui::moduleWithUuid(graph, rig.leadEq);
    rig.app->getGraphEditor().requestDeleteModule(node);
    rig.expectAsBefore();
    EXPECT_EQ(graph.getNodeForId(node), nullptr);

    rig.startAndRenderSome();
    rig.app->simulateAddAudioTrackClick();
    rig.expectAsBefore();
    EXPECT_EQ(rig.doc().getTracks().size(), 3u);
}

TEST(ClashScanInTheApp, PlayEndsTheScanAndPlays) {
    SongRig rig;
    rig.startAndRenderSome();
    rig.run(AppCommands::togglePlayback); // clicks the Play button from the message queue
    synth::test::waitUntil([&] { return rig.scan().state() != State::Scanning; }, 60000);
    rig.expectLive();
    synth::test::waitUntil([&] { return rig.transport().getPositionSnapshot().playing; }, 60000);
    EXPECT_TRUE(rig.transport().getPositionSnapshot().playing);
    EXPECT_GE(rig.transport().getPositionSnapshot().ppq, 5.99) << "from where the playhead stood, not from the scan";

    rig.transport().stop();
    rig.transport().locateBeat(6.0);
    rig.waitForBeat(6.0);
    rig.startAndRenderSome();
    rig.app->getStatusBar().getTransportButton().onClick();
    rig.expectLive();
    synth::test::waitUntil([&] { return rig.transport().getPositionSnapshot().playing; }, 60000);
    EXPECT_TRUE(rig.transport().getPositionSnapshot().playing);
}

TEST(ClashScanInTheApp, ALoopASeekAndATempoSetDuringTheScanEndItAndStay) {
    SongRig rig;
    rig.startAndRenderSome();
    ASSERT_FALSE(rig.transport().refusesUser()); // as every loop control asks first
    rig.transport().setLoop(20.0, 28.0, true);
    rig.expectLive();
    synth::test::waitUntil([&] { return rig.transport().getPositionSnapshot().loopStartPpq == 20.0; }, 60000);
    EXPECT_DOUBLE_EQ(rig.transport().getPositionSnapshot().loopStartPpq, 20.0);
    EXPECT_DOUBLE_EQ(rig.transport().getPositionSnapshot().loopEndPpq, 28.0);
    EXPECT_TRUE(rig.transport().getPositionSnapshot().looping);

    rig.startAndRenderSome();
    rig.transport().locateBeat(24.0);
    rig.expectLive();
    rig.waitForBeat(24.0);

    rig.startAndRenderSome();
    rig.transport().setBpm(97.0);
    rig.expectLive();
    EXPECT_DOUBLE_EQ(rig.transport().getDocumentState().bpm, 97.0);
}

TEST(ClashScanInTheApp, ClosingTheEqWindowEndsTheScanAtOnceAndSwitchingItsEqDoesNot) {
    SongRig rig;
    rig.host().showEq(rig.bassEq);
    synth::test::flushMessageQueue();
    ASSERT_NE(rig.window().getComponent(), nullptr);
    rig.startAndRenderSome();
    rig.host().showEq(rig.leadEq);
    synth::test::flushMessageQueue();
    ASSERT_EQ(rig.host().getEditedEq(), rig.leadEq);
    EXPECT_EQ(rig.scan().state(), State::Scanning);

    rig.window()->closeButtonPressed();
    rig.expectAsBefore();

    synth::test::waitUntil([&] { return rig.window().getComponent() == nullptr; }, 60000);
    rig.host().showEq(rig.bassEq);
    synth::test::flushMessageQueue();
    rig.startAndRenderSome();
    rig.host().close();
    rig.expectAsBefore();
}

TEST(ClashScanInTheApp, AnotherProjectEndsTheScanAndForgetsTheResult) {
    SongRig rig;
    rig.scanToTheEnd();
    rig.startAndRenderSome();
    rig.app->newPatchForTest();
    EXPECT_EQ(rig.scan().state(), State::Idle);
    EXPECT_TRUE(rig.app->getAudioEngine().isReceivingDeviceCallbacks());
    EXPECT_FALSE(rig.transport().isDisplayHeld());
    EXPECT_FALSE(rig.scan().scannedEq(rig.bassEq));
    EXPECT_TRUE(rig.scan().placesFor(rig.bassEq, rig.leadStrip).empty());

    SongRig opened;
    opened.startAndRenderSome();
    ASSERT_TRUE(opened.app->openProjectForTest(
        juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("eq-compare-band.agsproj")));
    EXPECT_EQ(opened.scan().state(), State::Idle);
    EXPECT_TRUE(opened.app->getAudioEngine().isReceivingDeviceCallbacks());
    EXPECT_FALSE(opened.transport().isDisplayHeld());
}

TEST(ClashScanInTheApp, TheUnsavedChangesQuestionEndsTheScanInsteadOfRefusing) {
    SongRig rig;
    ASSERT_TRUE(
        rig.app->getUndoManager().recordTimelineChange(rig.doc(), [&] { rig.doc().setTrackMuted(rig.lead, true); }));
    rig.startAndRenderSome();
    bool asked = false, attachedWhenAsked = false;
    rig.app->unsavedChangesPrompt = [&](const juce::String&, auto) {
        asked = true;
        attachedWhenAsked = rig.app->getAudioEngine().isReceivingDeviceCallbacks();
    };
    rig.app->loadPresetGuardedForTest(0); // New, Open and Quit ask through the same guard
    EXPECT_TRUE(asked);
    EXPECT_TRUE(attachedWhenAsked);
    rig.expectAsBefore();
}

TEST(ClashScanInTheApp, APasteDuringTheScanLandsAtTheUsersPlayhead) {
    SongRig rig;
    auto& panel = rig.app->getTimelinePanel();
    const auto& clips = rig.doc().getTrack(rig.lead)->clips;
    const auto before = clips.size();
    panel.getClipSelection().setSelection({clips.back().id});
    ASSERT_TRUE(panel.copySelectedClips());
    rig.startAndRenderSome();
    synth::test::waitUntil([&] { return rig.transport().getPositionSnapshot().ppq > 12.0; }, 60000);
    ASSERT_EQ(rig.scan().state(), State::Scanning);
    ASSERT_GT(rig.transport().getPositionSnapshot().ppq, 12.0) << "too near the user's own beat to tell them apart";
    ASSERT_TRUE(panel.pasteClipsAtPlayhead());
    rig.expectAsBefore();
    const auto& after = rig.doc().getTrack(rig.lead)->clips;
    ASSERT_EQ(after.size(), before + 1);
    EXPECT_TRUE(std::any_of(after.begin(), after.end(), [](const synth::Clip& c) { return c.startBeat == 6.0; }));
}

TEST(ClashScanInTheApp, RecordEndsTheScanAndRecordsFromTheUsersPlayhead) {
    SongRig rig;
    rig.doc().setTrackArmed(rig.lead, true);
    rig.startAndRenderSome();
    rig.app->getTimelinePanel().getTransportBar().onRecordToggled(true);
    rig.app->timerCallback();
    EXPECT_NE(rig.scan().state(), State::Scanning);
    EXPECT_TRUE(rig.app->getAudioEngine().isReceivingDeviceCallbacks());
    EXPECT_FALSE(rig.transport().isDisplayHeld());
    EXPECT_TRUE(rig.app->isRecordingActiveForTest());
    synth::test::waitUntil([&] { return rig.transport().getPositionSnapshot().playing; }, 60000);
    EXPECT_GE(rig.transport().getPositionSnapshot().ppq, 3.99) << "at most the count-in before it";
    rig.app->getTimelinePanel().getTransportBar().onRecordToggled(false);
    rig.transport().stop();
}

TEST(ClashScanInTheApp, TellsTheWindowWhenAnAnswerChanges) {
    struct Counter : juce::ChangeListener {
        void changeListenerCallback(juce::ChangeBroadcaster*) override { ++calls; }
        int calls = 0;
    } counter;
    SongRig rig;
    rig.scan().addChangeListener(&counter);
    const auto toldAfter = [&](const std::function<void()>& act) {
        rig.app->timerCallback();
        synth::test::flushMessageQueue();
        counter.calls = 0;
        act();
        rig.app->timerCallback();
        synth::test::flushMessageQueue();
        return counter.calls > 0;
    };
    EXPECT_FALSE(toldAfter([] {}));
    EXPECT_TRUE(toldAfter([&] { rig.startAndRenderSome(); }));
    synth::test::waitUntil([&] { return rig.scan().state() == State::Done; }, 120000);
    EXPECT_TRUE(toldAfter([&] { rig.transport().setBpm(97.0); })) << "stale";
    EXPECT_TRUE(toldAfter([&] { rig.app->setAudioTakeCapturingForTest(true); })) << "refused now";
    EXPECT_TRUE(toldAfter([&] { rig.app->setAudioTakeCapturingForTest(false); }));
    rig.scan().removeChangeListener(&counter);
}

TEST(ClashScanInTheApp, TheAppGoesAwayInTheMiddleOfAScan) {
    SongRig rig;
    rig.startAndRenderSome();
    rig.app.reset();
    synth::test::flushMessageQueue();
}

TEST(ClashScanInTheApp, GoingToAPlaceLoopsItAndTheResultStaysAlsoThroughUndoAndRedo) {
    SongRig rig;
    rig.scanToTheEnd();
    const auto place = rig.scan().placesFor(rig.bassEq, rig.leadStrip).at(0);
    EXPECT_FALSE(rig.scan().isAt(place));
    rig.scan().goTo(place);
    EXPECT_TRUE(rig.scan().isAt(place));
    rig.waitForBeat(16.0);
    const auto now = rig.transport().getPositionSnapshot();
    EXPECT_FALSE(now.playing);
    EXPECT_TRUE(now.looping);
    EXPECT_DOUBLE_EQ(now.loopStartPpq, 16.0);
    EXPECT_DOUBLE_EQ(now.loopEndPpq, 32.0);

    auto& undo = rig.app->getUndoManager();
    const int edits = undo.getEditSerial();
    rig.settleTransport();
    ASSERT_GT(undo.getEditSerial(), edits) << "the loop is an undo step";
    EXPECT_EQ(rig.scan().state(), State::Done);
    ASSERT_TRUE(undo.undo());
    EXPECT_DOUBLE_EQ(rig.transport().getDocumentState().loopStartBeat, 4.0);
    EXPECT_EQ(rig.scan().state(), State::Done);
    EXPECT_FALSE(rig.scan().isAt(place)) << "another loop";
    ASSERT_TRUE(undo.redo());
    EXPECT_EQ(rig.scan().state(), State::Done);
    EXPECT_TRUE(rig.scan().isAt(place));
}

TEST(ClashScanInTheApp, AnEditThatCanChangeTheSoundMakesTheResultStale) {
    SongRig rig;
    auto& undo = rig.app->getUndoManager();
    rig.scanToTheEnd();
    undo.recordTimelineChange(rig.doc(), [&] { rig.doc().setTrackMuted(rig.lead, true); });
    EXPECT_EQ(rig.scan().state(), State::Stale);
    EXPECT_EQ(rig.scan().placesFor(rig.bassEq, rig.leadStrip).size(), 1u) << "still the older places";

    rig.scanToTheEnd();
    EXPECT_TRUE(rig.scan().placesFor(rig.bassEq, rig.leadStrip).empty()) << "a muted track clashes with nothing";
    EXPECT_TRUE(rig.scan().wasSilent(rig.leadEq));
    ASSERT_TRUE(undo.undo());
    EXPECT_EQ(rig.scan().state(), State::Stale);
}

TEST(ClashScanInTheApp, ATempoOrATimeSignatureEditMakesTheResultStale) {
    SongRig rig;
    rig.scanToTheEnd();
    rig.transport().setBpm(97.0);
    EXPECT_EQ(rig.scan().state(), State::Stale) << "at once, not when it becomes an undo step";
    rig.settleTransport();
    EXPECT_EQ(rig.scan().state(), State::Stale);

    rig.scanToTheEnd();
    rig.transport().setTimeSignature(3, 4);
    EXPECT_EQ(rig.scan().state(), State::Stale);
}

TEST(ClashScanInTheApp, ATempoEditMadeJustBeforeTheScanIsPartOfIt) {
    SongRig rig;
    rig.transport().setBpm(97.0); // not an undo step yet
    rig.scanToTheEnd();
    rig.settleTransport();
    EXPECT_EQ(rig.scan().state(), State::Done);
    EXPECT_TRUE(rig.app->getUndoManager().canUndo());
}

TEST(ClashScanInTheApp, RefusesWithAReason) {
    SongRig rig;
    rig.app->setAudioTakeCapturingForTest(true);
    EXPECT_EQ(rig.scan().problem(), "Stop recording to scan the song");
    rig.scan().start();
    EXPECT_EQ(rig.scan().state(), State::Idle);
    rig.app->setAudioTakeCapturingForTest(false);
    EXPECT_EQ(rig.scan().problem(), juce::String());

    rig.app->newPatchForTest();
    EXPECT_EQ(rig.scan().problem(), "Nothing to scan: the song is empty");
    rig.scan().start();
    EXPECT_EQ(rig.scan().state(), State::Idle);
    EXPECT_TRUE(rig.app->getAudioEngine().isReceivingDeviceCallbacks());
}

TEST(ClashScanInTheApp, ThePluginRefuses) {
    AudioEngine engine(AudioEngine::HostMode::Hosted);
    engine.initialise();
    engine.prepareForHost(44100.0, 512, 0, 2);
    synth::theme::ThemeManager themes;
    synth::theme::AppLookAndFeel look;
    MainComponent app(themes, look, engine, std::make_unique<synth::test::SavedProjectFixtureProvider>());
    auto& scan = *app.getGraphEditor().getCardKeyboard().getEqClashScan();
    EXPECT_EQ(scan.problem(), "The plugin cannot scan the song. Scan it in the app.");
    scan.start();
    EXPECT_EQ(scan.state(), State::Idle);
}

TEST(ClashScanInTheApp, SaysThatOnlySoloedTracksWereScanned) {
    SongRig rig;
    rig.doc().setTrackSoloed(rig.bass, true);
    rig.scanToTheEnd();
    EXPECT_EQ(rig.scan().note(), "Solo is on: only soloed tracks were scanned");
    EXPECT_TRUE(rig.scan().wasSilent(rig.leadEq));
    rig.doc().setTrackSoloed(rig.bass, false);
    rig.scanToTheEnd();
    EXPECT_EQ(rig.scan().note(), juce::String());
}

// A track with a mixer channel is soloed on its strip, and the strips listen ahead of the solo gate.
TEST(ClashScanInTheApp, AChannelsSoloLeavesTheOthersOut) {
    SongRig rig;
    auto& engine = rig.app->getAudioEngine();
    const auto soloBass = [&](bool on) {
        juce::AudioProcessorGraph::NodeID strip;
        for (const auto* node : engine.getGraph().getNodes())
            if (node->properties["uuid"].toString() == rig.bassStrip)
                strip = node->nodeID;
        ASSERT_TRUE(engine.setChannelStripSoloed(strip, on));
    };
    soloBass(true);
    rig.scanToTheEnd();
    EXPECT_EQ(rig.scan().note(), "Solo is on: only soloed tracks were scanned");
    EXPECT_TRUE(rig.scan().placesFor(rig.bassEq, rig.leadStrip).empty());
    EXPECT_FALSE(rig.scan().wasSilent(rig.bassEq));
    EXPECT_TRUE(rig.scan().wasSilent(rig.leadEq));
    soloBass(false);
    rig.scanToTheEnd();
    EXPECT_EQ(rig.scan().note(), juce::String());
    EXPECT_EQ(rig.scan().placesFor(rig.bassEq, rig.leadStrip).size(), 1u);
}

TEST(ClashScanInTheApp, AWriteLaneIsNotWrittenByTheScan) {
    SongRig rig;
    const auto parameters = rig.app->getAutomatableParametersForTest(rig.bass);
    ASSERT_FALSE(parameters.empty());
    const auto lane = rig.app->addAutomationLaneForTest(rig.bass, parameters.front());
    ASSERT_TRUE(lane.isValid());
    const auto write = static_cast<int>(synth::LaneRecordMode::Write);
    ASSERT_TRUE(rig.doc().setLaneRecordMode(lane, write));
    synth::test::flushMessageQueue();
    rig.app->timerCallback();
    const int edits = rig.app->getUndoManager().getEditSerial();
    const auto before = juce::JSON::toString(rig.doc().toVar());
    rig.startAndRenderSome();
    rig.app->timerCallback();
    ASSERT_EQ(rig.scan().state(), State::Scanning);
    synth::test::waitUntil([&] { return rig.scan().state() != State::Scanning; }, 120000);
    rig.app->timerCallback();
    rig.app->timerCallback();
    EXPECT_EQ(rig.scan().state(), State::Done);
    EXPECT_EQ(rig.app->getUndoManager().getEditSerial(), edits);
    EXPECT_EQ(juce::JSON::toString(rig.doc().toVar()), before);
}

TEST(ClashScanInTheApp, ASaveDuringTheScanWritesTheUsersLoop) {
    SongRig rig;
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("scan_" + juce::Uuid().toString() + ".agsproj");
    rig.startAndRenderSome();
    ASSERT_TRUE(rig.app->saveProjectForTest(file));
    rig.scan().cancel();
    SongRig reopened;
    ASSERT_TRUE(reopened.app->openProjectForTest(file));
    const auto& saved = reopened.transport().getDocumentState();
    EXPECT_TRUE(saved.loopEnabled);
    EXPECT_DOUBLE_EQ(saved.loopStartBeat, 4.0);
    EXPECT_DOUBLE_EQ(saved.loopEndBeat, 12.0);
    file.deleteRecursively();
}
