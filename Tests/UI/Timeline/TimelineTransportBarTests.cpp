// TimelineTransportBarTests.cpp
//
// The timeline panel's transport bar — play/stop/record/loop + BPM/time-signature editors +
// the bar:beat readout — and the app-level MidiRecorder wiring the record button needs.
//
// Two groups of coverage, the same split TimelinePanelTests.cpp/TimelinePlayheadTests.cpp use:
//   1. synth::ui::TimelineTransportBar in isolation, driven with a raw synth::TransportService (or,
//      for the pure formatBarBeat table and the readout's repaint-count seam, no transport at all).
//   2. MainComponent's record wiring — MidiRecorder's app-level wiring (the armed-track lookup, the
//      auto-commit-on-stop poll).

#include "../../TestWait.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include "UserSettings.h"
#include <gtest/gtest.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

// ============================================================================
// 1. synth::ui::TimelineTransportBar in isolation.
// ============================================================================

// ---- 1. FormatBarBeatTable ----

TEST(TimelineTransportBarTest, FormatBarBeatTable) {
    using synth::ui::TimelineTransportBar;

    EXPECT_EQ(TimelineTransportBar::formatBarBeat(0.0, 4, 4), "001.1.000");
    EXPECT_EQ(TimelineTransportBar::formatBarBeat(4.0, 4, 4), "002.1.000");
    EXPECT_EQ(TimelineTransportBar::formatBarBeat(5.5, 4, 4), "002.2.480");
    EXPECT_EQ(TimelineTransportBar::formatBarBeat(3.0, 3, 4), "002.1.000");
    EXPECT_EQ(TimelineTransportBar::formatBarBeat(0.25, 4, 4), "001.1.240");
}

// ---- 2. ButtonsDriveTransport ----

TEST(TimelineTransportBarTest, ButtonsDriveTransport) {
    synth::TransportService transport;
    transport.prepare(48000.0, 512);

    synth::ui::TimelineTransportBar bar;
    bar.setTransport(&transport);
    bar.setSize(500, 28);

    // Click play -> (tick) playing.
    bar.getPlayStopButton().onClick();
    transport.tick(512);
    EXPECT_TRUE(transport.getPositionSnapshot().playing);

    // Click again -> stopped. The play/stop click reads the transport's CURRENT snapshot (not a
    // cached button state), so this needs no updateFromTransport() resync in between.
    bar.getPlayStopButton().onClick();
    transport.tick(512);
    EXPECT_FALSE(transport.getPositionSnapshot().playing);

    // Loop toggle with no bounds ever set on this transport -> its own [0, 4) default.
    bar.getLoopButton().onClick();
    transport.tick(512);
    auto snap = transport.getPositionSnapshot();
    EXPECT_TRUE(snap.looping);
    EXPECT_DOUBLE_EQ(snap.loopStartPpq, 0.0);
    EXPECT_DOUBLE_EQ(snap.loopEndPpq, 4.0);

    // Toggle off, set custom bounds directly, toggle on again -> preserves them rather than
    // resetting to the default.
    bar.getLoopButton().onClick();
    transport.tick(512);
    ASSERT_TRUE(transport.setLoop(8.0, 16.0, false));
    transport.tick(512);
    bar.getLoopButton().onClick();
    transport.tick(512);
    snap = transport.getPositionSnapshot();
    EXPECT_TRUE(snap.looping);
    EXPECT_DOUBLE_EQ(snap.loopStartPpq, 8.0);
    EXPECT_DOUBLE_EQ(snap.loopEndPpq, 16.0);
}

// ---- 3. BpmAndTimeSigEditorsApply ----

TEST(TimelineTransportBarTest, BpmAndTimeSigEditorsApply) {
    synth::TransportService transport;
    transport.prepare(48000.0, 512);

    synth::ui::TimelineTransportBar bar;
    bar.setTransport(&transport);
    bar.setSize(500, 28);

    bar.getBpmLabel().setText("140.0", juce::sendNotificationSync);
    transport.tick(512);
    EXPECT_DOUBLE_EQ(transport.getPositionSnapshot().bpm, 140.0);

    bar.getTimeSigLabel().setText("3/4", juce::sendNotificationSync);
    transport.tick(512);
    auto snap = transport.getPositionSnapshot();
    EXPECT_EQ(snap.timeSigNumerator, 3);
    EXPECT_EQ(snap.timeSigDenominator, 4);

    // "4/5": denominator 5 is not an accepted note-value denominator, so setTimeSignature rejects
    // it outright (no command posted) and the label must revert to the last known-good text.
    bar.getTimeSigLabel().setText("4/5", juce::sendNotificationSync);
    EXPECT_EQ(bar.getTimeSigLabel().getText(), "3/4");
    transport.tick(512);
    snap = transport.getPositionSnapshot();
    EXPECT_EQ(snap.timeSigNumerator, 3);
    EXPECT_EQ(snap.timeSigDenominator, 4);
}

// ---- 4. ReadoutRepaintsOnlyOnStringChange ----

TEST(TimelineTransportBarTest, ReadoutRepaintsOnlyOnStringChange) {
    synth::ui::TimelineTransportBar bar;
    bar.setSize(800, 28);

    synth::TransportService::PositionSnapshot snap;
    snap.ppq = 0.0;
    snap.timeSigNumerator = 4;
    snap.timeSigDenominator = 4;

    bar.updateFromTransport(snap);
    EXPECT_EQ(bar.getReadoutRepaintCountForTest(), 1);
    EXPECT_EQ(bar.getReadoutTextForTest(), "001.1.000");

    // Same tick value again -> no additional repaint.
    bar.updateFromTransport(snap);
    EXPECT_EQ(bar.getReadoutRepaintCountForTest(), 1);

    // Crosses a tick boundary -> one more repaint.
    snap.ppq = 0.5;
    bar.updateFromTransport(snap);
    EXPECT_EQ(bar.getReadoutRepaintCountForTest(), 2);
}

// ---- 5. SnapshotSmoke ----

TEST(TimelineTransportBarTest, SnapshotSmoke) {
    synth::ui::TimelineTransportBar bar;
    bar.setSize(800, 28);

    auto stopped = bar.createComponentSnapshot(bar.getLocalBounds());
    EXPECT_FALSE(stopped.isNull());
    EXPECT_EQ(stopped.getWidth(), 800);
    EXPECT_EQ(stopped.getHeight(), 28);

    bar.getPlayStopButton().setToggleState(true, juce::dontSendNotification);
    bar.getLoopButton().setToggleState(true, juce::dontSendNotification);
    bar.setRecordingState(true);

    auto playingAndRecording = bar.createComponentSnapshot(bar.getLocalBounds());
    EXPECT_FALSE(playingAndRecording.isNull());
    EXPECT_EQ(playingAndRecording.getWidth(), 800);
    EXPECT_EQ(playingAndRecording.getHeight(), 28);
}

// ---- 6. EveryInteractiveChildHasATooltip ----

// The founder-facing "more tooltips generally" ask, pinned structurally: every control on the bar
// that implements juce::SettableTooltipClient must carry non-empty text, so a future control added
// to the bar without one fails here instead of shipping silently.
TEST(TimelineTransportBarTest, EveryInteractiveChildHasATooltip) {
    synth::ui::TimelineTransportBar bar;
    bar.setSize(500, 28);

    int tooltipClientsChecked = 0;
    for (int i = 0; i < bar.getNumChildComponents(); ++i) {
        auto* child = bar.getChildComponent(i);
        if (auto* tooltipClient = dynamic_cast<juce::SettableTooltipClient*>(child)) {
            EXPECT_TRUE(tooltipClient->getTooltip().isNotEmpty())
                << "component id " << child->getComponentID() << " has no tooltip";
            ++tooltipClientsChecked;
        }
    }
    // The 6 glyph buttons (the metronome's options and count-in are in its corner menu), the BPM/time-sig labels, the
    // Tap button, the song key field and the position readout.
    EXPECT_EQ(tooltipClientsChecked, 11);
}

// ---- 7. RecordReadsRedWhenEngaged ----

// Record-red is a constant, not a theme token: an engaged record button must read as RED whatever
// the theme's accent is (see TimelineTransportBar::kRecordRedArgb).
TEST(TimelineTransportBarTest, RecordReadsRedWhenEngaged) {
    synth::theme::AppLookAndFeel lf;
    synth::ui::TimelineTransportBar bar;
    bar.setLookAndFeel(&lf);
    bar.setSize(500, 35);
    const auto chipColour = [&] {
        auto& record = bar.getRecordButton();
        return record.createComponentSnapshot(record.getLocalBounds(), false).getPixelAt(3, record.getHeight() / 2);
    };
    const auto recordRed = juce::Colour(synth::ui::TimelineTransportBar::kRecordRedArgb);
    for (const auto& theme : synth::theme::builtInThemes()) {
        lf.applyTheme(theme);
        bar.sendLookAndFeelChange();
        ASSERT_NE(theme.colors.accent, recordRed) << "the test is only meaningful if they differ";
        EXPECT_NE(chipColour(), recordRed) << theme.name << ": idle record is a neutral chip";
        bar.setRecordingState(true);
        EXPECT_EQ(chipColour().toDisplayString(false), recordRed.toDisplayString(false)) << theme.name;
        bar.setRecordingState(false);
        EXPECT_NE(chipColour(), recordRed) << theme.name;
    }
    bar.setLookAndFeel(nullptr);
}

// ---- 8. GlyphButtonsShareOneSizeAndGap ----

// Every playback button is the same 28 x 24 chip, 4 px from the next, whole in a bar shorter than the full strip too.
TEST(TimelineTransportBarTest, GlyphButtonsShareOneSizeAndGap) {
    synth::ui::TimelineTransportBar bar;
    for (const int height : {35, 34, 29}) {
        bar.setSize(500, height);
        const std::vector<juce::Button*> buttons = {&bar.getReturnToStartButton(), &bar.getPlayStopButton(),
                                                    &bar.getRecordButton(),        &bar.getLoopButton(),
                                                    &bar.getPunchButton(),         &bar.getMetronomeButton()};
        for (size_t i = 0; i < buttons.size(); ++i) {
            const auto bounds = buttons[i]->getBounds();
            EXPECT_EQ(bounds.getWidth(), 28) << "height " << height;
            EXPECT_EQ(bounds.getHeight(), 24) << "height " << height;
            EXPECT_TRUE(bar.getLocalBounds().contains(bounds)) << "height " << height;
            if (i > 0)
                EXPECT_EQ(bounds.getX() - buttons[i - 1]->getRight(), 4) << "height " << height;
        }
    }
}

// ============================================================================
// 2. MainComponent's record wiring.
// ============================================================================

class MockProviderTB : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockTB"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"MockModel"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        AIResponse response;
        response.success = true;
        response.content = "Mock response.";
        if (callback)
            callback(response);
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "MockModel";
    int requestTimeoutMs = 240000;
};

class TimelineTransportBarAppWiringTest : public ::testing::Test {
protected:
    // Same hermetic reset as TimelinePanelTests.cpp/TimelinePlayheadTests.cpp: MainComponent's
    // delegating ctor reads the shared on-disk "Agent Synth" properties.
    void resetPanelKeys() {
        juce::PropertiesFile::Options opts = synth::userSettingsOptions();

        juce::ApplicationProperties props;
        props.setStorageParameters(opts);
        if (auto* s = props.getUserSettings()) {
            s->setValue("librarySidebarVisible", "1");
            s->setValue("aiPanelVisible", "0");
            s->setValue("minimapVisible", "1");
            s->setValue("bottomDockVisible", "0");
            s->removeValue("recordStartsPlayback");
            s->saveIfNeeded();
        }
    }

    void SetUp() override { resetPanelKeys(); }
    void TearDown() override { resetPanelKeys(); }

    // Nothing here wants a real device clocking the graph underneath it: the transport is ticked
    // by hand and MidiRecorder is driven directly, exactly like MidiRecorderTests.cpp's own Harness.
    static void quiesceEngine(MainComponent& mc) { mc.getAudioEngine().suspendDeviceCallback(); }
};

// ---- 6. RecordRollsWithoutAnArmedTrack ----

// Record does not require an armed track (docs/timeline/transport.md#recording):
// pressing Record always rolls the transport with the indicator lit, exactly like Play plus a lit
// record indicator when nothing is armed to capture into.
TEST_F(TimelineTransportBarAppWiringTest, RecordRollsWithoutAnArmedTrack) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);

    auto& bar = mc.getTimelinePanel().getTransportBar();
    auto& transport = mc.getAudioEngine().getTransport();

    // No armed track anywhere in the doc: the click is HONOURED — the indicator lights, the
    // transport rolls, no take of either kind starts, and a transient status message explains the
    // silence (asserted via StatusBarComponent's own test hook).
    bar.getRecordButton().onClick();
    EXPECT_TRUE(bar.isRecordingForTest());
    EXPECT_FALSE(mc.getMidiRecorderForTest().isRecording());
    EXPECT_EQ(mc.getStatusBar().getTransientMessageForTest(), "Recording started - no track is armed");
    transport.tick(512); // drains the play() posted by "record implies roll"
    EXPECT_TRUE(transport.getPositionSnapshot().playing);

    // Record off cleanly: no take was ever in flight, so commitAudioRecording()/
    // commitMidiRecording() are both no-ops past turning the indicator back off.
    bar.getRecordButton().onClick();
    EXPECT_FALSE(bar.isRecordingForTest());
    EXPECT_FALSE(mc.getMidiRecorderForTest().isRecording());
}

// ---- 6b. RecordWithAnArmedTrackIsUnchanged ----

// The pre-existing armed-track path is untouched by removing the arming requirement above.
TEST_F(TimelineTransportBarAppWiringTest, RecordWithAnArmedTrackIsUnchanged) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);

    auto& bar = mc.getTimelinePanel().getTransportBar();
    auto& transport = mc.getAudioEngine().getTransport();

    auto& doc = mc.getTimelineDoc();
    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    ASSERT_TRUE(doc.setTrackArmed(trackId, true));

    bar.getRecordButton().onClick();
    EXPECT_TRUE(bar.isRecordingForTest());
    EXPECT_TRUE(mc.getMidiRecorderForTest().isRecording());

    transport.tick(512); // drains the play() posted by "record implies roll"
    EXPECT_TRUE(transport.getPositionSnapshot().playing);
}

// ---- 6c. "Record also starts playback" ----

namespace {
void setRecordStartsPlayback(MainComponent& mc, bool on) {
    mc.getAppPropertiesForTest().getUserSettings()->setValue("recordStartsPlayback", on ? "1" : "0");
}
} // namespace

// The default (preference untouched) is today's behaviour: the record command, which Ctrl+R is bound to, rolls the
// transport.
TEST_F(TimelineTransportBarAppWiringTest, RecordCommandStartsTheTransportByDefault) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);
    auto& transport = mc.getAudioEngine().getTransport();

    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::transportRecord, false));
    synth::test::flushMessageQueue();
    transport.tick(512);
    EXPECT_TRUE(mc.getTimelinePanel().getTransportBar().isRecordingForTest());
    EXPECT_TRUE(transport.getPositionSnapshot().playing);
}

// Preference off: the command engages recording and leaves the transport stopped. A MIDI take is armed at once (the
// recorder captures nothing while stopped) and commits when the transport that Play started stops.
TEST_F(TimelineTransportBarAppWiringTest, RecordCommandWithThePreferenceOffDoesNotStartTheTransport) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);
    setRecordStartsPlayback(mc, false);
    auto& transport = mc.getAudioEngine().getTransport();
    auto& bar = mc.getTimelinePanel().getTransportBar();
    const auto trackId = mc.getTimelineDoc().addTrack(synth::TrackKind::Midi, "Track 1");
    ASSERT_TRUE(mc.getTimelineDoc().setTrackArmed(trackId, true));

    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::transportRecord, false));
    synth::test::waitUntil([&] { return bar.isRecordingForTest() && mc.getMidiRecorderForTest().isRecording(); });
    transport.tick(512);
    EXPECT_TRUE(bar.isRecordingForTest()) << "recording is engaged";
    EXPECT_FALSE(transport.getPositionSnapshot().playing) << "but nothing started the transport";
    EXPECT_TRUE(mc.getMidiRecorderForTest().isRecording());

    // Play starts the take's clock; the same Record press toggles recording off again.
    transport.play();
    transport.tick(512);
    EXPECT_TRUE(transport.getPositionSnapshot().playing);
    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::transportRecord, false));
    synth::test::waitUntil([&] { return !bar.isRecordingForTest() && !mc.getMidiRecorderForTest().isRecording(); });
    EXPECT_FALSE(bar.isRecordingForTest());
    EXPECT_FALSE(mc.getMidiRecorderForTest().isRecording());
}

TEST_F(TimelineTransportBarAppWiringTest, RecordWithThePreferenceOffAndNothingArmedHangsNothing) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);
    setRecordStartsPlayback(mc, false);
    auto& transport = mc.getAudioEngine().getTransport();
    auto& bar = mc.getTimelinePanel().getTransportBar();

    bar.getRecordButton().onClick();
    transport.tick(512);
    EXPECT_TRUE(bar.isRecordingForTest());
    EXPECT_FALSE(transport.getPositionSnapshot().playing);
    EXPECT_FALSE(mc.getMidiRecorderForTest().isRecording());

    bar.getRecordButton().onClick(); // pressing Record again cancels cleanly
    EXPECT_FALSE(bar.isRecordingForTest());
}

// An audio take waits for Play (its tap would otherwise record the stopped input); once the transport rolls the 10 Hz
// poll starts it through the normal path.
TEST_F(TimelineTransportBarAppWiringTest, AnAudioTakeWaitsForPlayWhenThePreferenceIsOff) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);
    setRecordStartsPlayback(mc, false);
    auto& transport = mc.getAudioEngine().getTransport();
    auto& bar = mc.getTimelinePanel().getTransportBar();
    const auto trackId = mc.getTimelineDoc().addTrack(synth::TrackKind::Audio, "Audio 1");
    ASSERT_TRUE(mc.getTimelineDoc().setTrackAudioInput(trackId, {synth::AudioInputChoice::Kind::WholeMix}));
    ASSERT_TRUE(mc.getTimelineDoc().setTrackArmed(trackId, true));

    bar.getRecordButton().onClick();
    transport.tick(512);
    EXPECT_TRUE(bar.isRecordingForTest());
    EXPECT_FALSE(transport.getPositionSnapshot().playing);
    EXPECT_EQ(mc.getStatusBar().getTransientMessageForTest(), "Record is on - press Play to start the audio take");

    transport.play();
    transport.tick(512);
    mc.timerCallback(); // the 10 Hz poll sees the transport rolling and starts the take through the normal path
    EXPECT_TRUE(bar.isRecordingForTest()) << "the take started: the indicator stays lit";
    EXPECT_TRUE(transport.getPositionSnapshot().playing);

    bar.getRecordButton().onClick(); // Record off commits cleanly
    EXPECT_FALSE(bar.isRecordingForTest());
}

TEST_F(TimelineTransportBarAppWiringTest, TheRecordTooltipFollowsThePreference) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);
    auto& button = mc.getTimelinePanel().getTransportBar().getRecordButton();
    EXPECT_TRUE(button.getTooltip().contains("implies Play"));

    setRecordStartsPlayback(mc, false);
    // the settings broadcast is asynchronous
    synth::test::waitUntil([&] { return !button.getTooltip().contains("implies Play"); });
    EXPECT_FALSE(button.getTooltip().contains("implies Play")) << button.getTooltip();
    EXPECT_TRUE(button.getTooltip().contains("press Play")) << button.getTooltip();

    setRecordStartsPlayback(mc, true);
    synth::test::waitUntil([&] { return button.getTooltip().contains("implies Play"); });
    EXPECT_TRUE(button.getTooltip().contains("implies Play"));
}

// ---- 7. StopWhileRecordingCommitsOnce ----

TEST_F(TimelineTransportBarAppWiringTest, StopWhileRecordingCommitsOnce) {
    MainComponent mc(std::make_unique<MockProviderTB>());
    mc.setSize(1600, 900);
    quiesceEngine(mc);

    auto& doc = mc.getTimelineDoc();
    const auto trackId = doc.addTrack(synth::TrackKind::Midi, "Track 1");
    ASSERT_TRUE(doc.setTrackArmed(trackId, true));

    auto& bar = mc.getTimelinePanel().getTransportBar();
    auto& transport = mc.getAudioEngine().getTransport();
    auto& recorder = mc.getMidiRecorderForTest();

    bar.getRecordButton().onClick();
    ASSERT_TRUE(bar.isRecordingForTest());
    transport.tick(512); // drains the play() posted by "record implies roll"
    mc.timerCallback();  // wasTransportPlaying_ catches up to true — still playing, no commit
    ASSERT_TRUE(transport.getPositionSnapshot().playing);
    ASSERT_TRUE(recorder.isRecording());

    // Capture one note across two blocks — driven exactly like MidiRecorderTests.cpp's Harness
    // (transport.tick() then recorder.captureBlock() against the returned BlockTimeInfo).
    {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 10);
        const auto& info = transport.tick(512);
        recorder.captureBlock(midi, info);
    }
    {
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 20);
        const auto& info = transport.tick(512);
        recorder.captureBlock(midi, info);
    }

    ASSERT_TRUE(transport.stop());
    transport.tick(512); // drains stop()
    ASSERT_FALSE(transport.getPositionSnapshot().playing);

    mc.timerCallback(); // playing -> stopped while recording: auto-commits exactly once
    EXPECT_FALSE(bar.isRecordingForTest());
    EXPECT_FALSE(recorder.isRecording());
    ASSERT_EQ(doc.getTrack(trackId)->clips.size(), 1u);
    EXPECT_TRUE(mc.getUndoManager().canUndo());

    // A second poll tick must not double-commit — the transport is already stopped, so the
    // wasTransportPlaying_ edge never re-fires.
    mc.timerCallback();
    EXPECT_EQ(doc.getTrack(trackId)->clips.size(), 1u);
}

// ---- Inline editor theming ----

// THE bug: the BPM field typed WHITE text, invisible on every light theme.
//
// An editable juce::Label opens a juce::TextEditor whose colours do NOT come from the app's
// TextEditor ids. juce::Label::createEditorComponent copies Label::textWhenEditingColourId over
// TextEditor::textColourId afterwards, but only when that id "isColourSpecified" — and
// LookAndFeel_V4 DOES specify it, from its own default-scheme white. So AppLookAndFeel set
// TextEditor::textColourId correctly and V4's white clobbered it on the way into the editor.
//
// Asserted against the theme TOKENS in both a light and a dark theme rather than against any
// literal colour, so this cannot be "fixed" by hardcoding a second constant.
namespace {
struct EditorColours {
    juce::Colour text, background, caret;
};

EditorColours openEditorColours(juce::Label& label) {
    label.showEditor();
    auto* editor = label.getCurrentTextEditor();
    if (editor == nullptr)
        return {};
    const EditorColours out{editor->findColour(juce::TextEditor::textColourId),
                            editor->findColour(juce::TextEditor::backgroundColourId),
                            editor->findColour(juce::CaretComponent::caretColourId)};
    // DISCARD: this test is about colours, and committing would fire onTextChange -> setBpm() /
    // setTimeSignature() as a side effect.
    label.hideEditor(true);
    return out;
}
} // namespace

TEST(TimelineTransportBarTest, InlineFieldEditorsTakeTheirColoursFromTheTheme) {
    for (const auto& theme : {synth::theme::makeDaylight(), synth::theme::makeObsidian()}) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);

        synth::ui::TimelineTransportBar bar;
        bar.setLookAndFeel(&lf);
        bar.setSize(500, 28);

        const auto& c = lf.getTheme().colors;
        for (auto* label : {&bar.getBpmLabel(), &bar.getTimeSigLabel()}) {
            ASSERT_TRUE(label->isEditableOnDoubleClick()) << "precondition: this field opens an inline editor";
            const auto colours = openEditorColours(*label);

            EXPECT_EQ(colours.text, c.textPrimary) << "editor text must be the theme's text token, in " << theme.id;
            EXPECT_EQ(colours.background, c.bg0) << "editor background token, in " << theme.id;
            EXPECT_EQ(colours.caret, c.accent) << "caret token, in " << theme.id;

            // The actual user-visible failure: text the same colour as what it sits on.
            EXPECT_NE(colours.text, colours.background) << "typed text must contrast with the field, in " << theme.id;
        }

        bar.setLookAndFeel(nullptr);
    }
}

// The regression in its plainest form: on a LIGHT theme the editor text must not be white, which is
// what V4's unoverridden Label::textWhenEditingColourId supplied.
TEST(TimelineTransportBarTest, InlineFieldEditorTextIsNotWhiteOnALightTheme) {
    const auto daylight = synth::theme::makeDaylight();
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(daylight);

    synth::ui::TimelineTransportBar bar;
    bar.setLookAndFeel(&lf);
    bar.setSize(500, 28);

    ASSERT_LT(daylight.colors.bg0.getPerceivedBrightness(), 1.0f);
    ASSERT_GT(daylight.colors.bg0.getPerceivedBrightness(), 0.5f) << "precondition: Daylight is a LIGHT theme";

    const auto colours = openEditorColours(bar.getBpmLabel());
    EXPECT_NE(colours.text, juce::Colours::white);
    // Dark text on a light field: the contrast the user could not see before.
    EXPECT_LT(colours.text.getPerceivedBrightness(), colours.background.getPerceivedBrightness());

    bar.setLookAndFeel(nullptr);
}
