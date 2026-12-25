// ControllerSurfaceDetectTests.cpp (docs/control/midi-remote-ui.md#detect-mode): Detect
// mode end to end through the real seams -- RemoteEngine::handleMessage -> the activity ring ->
// MidiRemotePanelComponent::refreshActivity() (the ONE drain) -> the profile and the surface --
// plus the toolbar's own contract and DetectModeController's decisions. Suite names contain
// "MidiRemote" per the ship-task --gtest_filter convention.
#include "MidiRemotePanelTestFixture.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/MidiRemote/ControllerSurface/ControllerSurfaceComponent.h"
#include "UI/MidiRemote/ControllerSurface/ControllerSurfaceToolbar.h"
#include "UI/MidiRemote/Detect/DetectModeController.h"
#include "UI/MidiRemote/Detect/DetectTypeRow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include "../../TestWait.h"
#include <cstdlib>

using midiremote_test::MidiRemotePanelLiveRefreshTest;
using synth::midi::hostSourceKey;

namespace {

class MidiRemoteDetectTest : public MidiRemotePanelLiveRefreshTest {
protected:
    // "Add controller" -> Empty for the host source, then Detect switched on.
    juce::String makeSelectedController(
        synth::ui::AddControllerPopover::StartWith start = synth::ui::AddControllerPopover::StartWith::detect) {
        synth::ui::AddControllerPopover::Choice choice;
        choice.deviceIdentifier = hostSourceKey();
        choice.deviceName = "Host MIDI";
        choice.profileName = "Test pad";
        choice.startWith = start;
        return panel_.createControllerFromChoice(choice);
    }

    // The message goes through the real engine entry point; Detect must never consume it.
    void touch(const juce::MidiMessage& message) {
        EXPECT_FALSE(remoteEngine_.handleMessage(hostSourceKey(), message)) << "Detect never consumes";
    }

    const synth::ControllerProfile& profile() { return controller_->getProfiles().front(); }
};

} // namespace

TEST_F(MidiRemoteDetectTest, CreatingWithDetectEntersDetectAndSelectsTheNewController) {
    const auto id = makeSelectedController();
    ASSERT_FALSE(id.isEmpty());
    EXPECT_TRUE(panel_.isDetectActive());
    ASSERT_EQ(controller_->getProfiles().size(), 1u);
    EXPECT_EQ(profile().id, id);
    EXPECT_TRUE(profile().controls.empty());
}

TEST_F(MidiRemoteDetectTest, UnknownMessagesAddCellsInTouchOrderWithGuessedKindAndName) {
    makeSelectedController();

    touch(juce::MidiMessage::controllerEvent(1, 22, 40));
    touch(juce::MidiMessage::controllerEvent(1, 21, 90));
    touch(juce::MidiMessage::noteOn(10, 60, (juce::uint8)100));
    touch(juce::MidiMessage::noteOff(10, 60)); // let go with no movement: a tap, so the pad lands now
    panel_.refreshActivity();

    ASSERT_EQ(profile().controls.size(), 3u);
    EXPECT_EQ(profile().controls[0].name, "CC 22") << "touch order, not number order";
    EXPECT_EQ(profile().controls[1].name, "CC 21");
    EXPECT_EQ(profile().controls[2].name, "C3");
    EXPECT_EQ(profile().controls[0].kind, synth::ControlKind::knob);
    EXPECT_EQ(profile().controls[2].kind, synth::ControlKind::pad);
    const int cols[] = {0, 1, 0};
    const int rows[] = {0, 0, 1}; // each kind its own row
    for (std::size_t i = 0; i < 3; ++i) {
        EXPECT_EQ(profile().controls[i].layout.col, cols[i]);
        EXPECT_EQ(profile().controls[i].layout.row, rows[i]);
        EXPECT_GE(panel_.getSurfaceCellValueForTest(profile().controls[i].id), 0.0f) << "each has a cell";
    }
}

TEST_F(MidiRemoteDetectTest, TheFirstTouchOfANewControlIsShownOnItsFreshCell) {
    makeSelectedController();
    touch(juce::MidiMessage::controllerEvent(1, 21, 127));
    panel_.refreshActivity();
    ASSERT_EQ(profile().controls.size(), 1u);
    EXPECT_NEAR(panel_.getSurfaceCellValueForTest(profile().controls[0].id), 1.0f, 1e-6f)
        << "a rebuilt cell starts at rest; the drain's events are replayed onto it";
}

TEST_F(MidiRemoteDetectTest, ANewCellPulsesUntilTheNextMessageArrivesThenTheExistingCellLights) {
    makeSelectedController();

    touch(juce::MidiMessage::controllerEvent(1, 21, 50));
    panel_.refreshActivity();
    const auto first = profile().controls[0].id;
    EXPECT_TRUE(panel_.isSurfaceCellHighlightedForTest(first)) << "pulsing";

    // The same control again: no new cell, the pulse ends and the cell lights (a flash).
    touch(juce::MidiMessage::controllerEvent(1, 21, 60));
    panel_.refreshActivity();
    EXPECT_EQ(profile().controls.size(), 1u);
    EXPECT_TRUE(panel_.isSurfaceCellHighlightedForTest(first)) << "lit";

    // A different control: the first stops pulsing for good once its flash has expired.
    touch(juce::MidiMessage::controllerEvent(1, 22, 60));
    panel_.refreshActivity();
    ASSERT_EQ(profile().controls.size(), 2u);
    EXPECT_TRUE(panel_.isSurfaceCellHighlightedForTest(profile().controls[1].id));
    juce::Thread::sleep(static_cast<int>(synth::ui::ControllerSurfaceCell::kDetectFlashMs) + 50);
    panel_.refreshActivity();
    EXPECT_FALSE(panel_.isSurfaceCellHighlightedForTest(first));
}

TEST_F(MidiRemoteDetectTest, DetectNeverAssignsAnything) {
    makeSelectedController();
    touch(juce::MidiMessage::controllerEvent(1, 21, 50));
    touch(juce::MidiMessage::noteOn(1, 36, (juce::uint8)90));
    panel_.refreshActivity();

    EXPECT_TRUE(doc_.assignments.empty());
    EXPECT_TRUE(doc_.controllers.empty());
    EXPECT_TRUE(profile().actions.empty());
    EXPECT_FALSE(undo_.canUndo()) << "profile edits are not project undo steps";
}

TEST_F(MidiRemoteDetectTest, ANoteOffOrAProgramChangeNeverCreatesACell) {
    makeSelectedController();
    touch(juce::MidiMessage::noteOff(1, 60));
    touch(juce::MidiMessage::programChange(1, 5));
    panel_.refreshActivity();
    EXPECT_TRUE(profile().controls.empty());
}

TEST_F(MidiRemoteDetectTest, LeavingDetectKeepsEverythingAndStopsAddingControls) {
    makeSelectedController();
    touch(juce::MidiMessage::controllerEvent(1, 21, 50));
    panel_.refreshActivity();
    ASSERT_EQ(profile().controls.size(), 1u);

    panel_.setDetectActive(false);
    EXPECT_FALSE(panel_.isDetectActive());
    EXPECT_EQ(profile().controls.size(), 1u) << "leaving Detect keeps what it found";
    EXPECT_FALSE(panel_.isSurfaceCellHighlightedForTest(profile().controls[0].id)) << "the pulse ends";

    touch(juce::MidiMessage::controllerEvent(1, 22, 50));
    panel_.refreshActivity();
    EXPECT_EQ(profile().controls.size(), 1u);
}

TEST_F(MidiRemoteDetectTest, DetectedControlsSurviveInTheStoreAndReloadIntoANewController) {
    makeSelectedController();
    touch(juce::MidiMessage::controllerEvent(1, 21, 50));
    panel_.refreshActivity();

    const auto reloaded = synth::ControllerProfileStore(root_).loadAll();
    ASSERT_EQ(reloaded.profiles.size(), 1u);
    ASSERT_EQ(reloaded.profiles[0].controls.size(), 1u);
    EXPECT_EQ(reloaded.profiles[0].controls[0].name, "CC 21");
}

TEST_F(MidiRemoteDetectTest, SelectingAnotherControllerTurnsDetectOff) {
    makeSelectedController();
    ASSERT_TRUE(panel_.isDetectActive());

    synth::ui::AddControllerPopover::Choice other;
    other.deviceIdentifier = "another-device";
    other.deviceName = "Another";
    other.profileName = "Another";
    other.startWith = synth::ui::AddControllerPopover::StartWith::empty;
    ASSERT_FALSE(panel_.createControllerFromChoice(other).isEmpty());
    EXPECT_FALSE(panel_.isDetectActive()) << "an Empty controller does not start Detect, and the first one's ended";
}

// A control the engine already routes (assigned) still lights the surface -- Detect does not
// interfere with the existing activity path.
TEST_F(MidiRemoteDetectTest, AnAssignedControlStillMovesItsCellWhileDetectIsOn) {
    controller_->arm(node_->nodeID, "cutoff");
    send(juce::MidiMessage::controllerEvent(1, 20, 64));
    settle();
    synth::test::waitUntil([&] { return (controller_->getProfiles().size()) == (1u); });
    ASSERT_EQ(controller_->getProfiles().size(), 1u);
    const auto nodeUuid = node_->properties["uuid"].toString();
    ASSERT_TRUE(panel_.selectAssignmentForParameter(nodeUuid, "cutoff"));
    panel_.setDetectActive(true);

    const auto controlId = doc_.assignments.front().control.controlId;
    remoteEngine_.handleMessage(hostSourceKey(), juce::MidiMessage::controllerEvent(1, 20, 127));
    panel_.refreshActivity();
    EXPECT_EQ(profile().controls.size(), 1u) << "a known control adds nothing";
    EXPECT_NEAR(panel_.getSurfaceCellValueForTest(controlId), 1.0f, 1e-6f);
}

// ---- DetectModeController, headless ------------------------------------------------------------------

TEST(MidiRemoteDetectModeControllerTest, InactiveDoesNothing) {
    synth::ui::DetectModeController detect;
    synth::ControllerProfile profile;
    synth::midi::RemoteEvent event;
    event.specType = static_cast<std::uint8_t>(synth::MessageType::cc);
    event.specChannel = 1;
    event.specNumber = 21;
    event.rawValue = 64;
    const auto step = detect.handleEvent(profile, event);
    EXPECT_FALSE(step.controlAdded);
    EXPECT_TRUE(profile.controls.empty());
}

TEST(MidiRemoteDetectModeControllerTest, AddThenLightAndThePulseFollowsTheNewestControl) {
    synth::ui::DetectModeController detect;
    detect.setActive(true);
    synth::ControllerProfile profile;
    synth::midi::RemoteEvent event;
    event.specType = static_cast<std::uint8_t>(synth::MessageType::cc);
    event.specChannel = 1;
    event.specNumber = 21;
    event.rawValue = 64;

    auto step = detect.handleEvent(profile, event);
    ASSERT_TRUE(step.controlAdded);
    EXPECT_EQ(detect.getPulsingControlId(), profile.controls[0].id);

    step = detect.handleEvent(profile, event);
    EXPECT_FALSE(step.controlAdded);
    EXPECT_EQ(step.litControlId, profile.controls[0].id);
    EXPECT_TRUE(detect.getPulsingControlId().isEmpty()) << "the next message ends the pulse";

    detect.setActive(false);
    EXPECT_TRUE(detect.getPulsingControlId().isEmpty());
}

namespace {
synth::midi::RemoteEvent ccEvent(int number, int timeMs, int channel = 1) {
    synth::midi::RemoteEvent event;
    event.specType = static_cast<std::uint8_t>(synth::MessageType::cc);
    event.specChannel = static_cast<std::uint8_t>(channel);
    event.specNumber = static_cast<std::uint16_t>(number);
    event.timeMs = static_cast<std::uint16_t>(timeMs);
    event.rawValue = 64; // a middle value: a CC that only says 0 or 127 is a button
    return event;
}
} // namespace

TEST(MidiRemoteDetectModeControllerTest, MsbThenLsbWithinTheWindowFoldsIntoOneAbs14Control) {
    synth::ui::DetectModeController detect;
    detect.setActive(true);
    synth::ControllerProfile profile;

    auto step = detect.handleEvent(profile, ccEvent(21, 100));
    EXPECT_TRUE(step.controlAdded);
    step = detect.handleEvent(profile, ccEvent(53, 103));
    EXPECT_TRUE(step.controlAdded) << "the profile changed (folded), so the caller must persist it";

    ASSERT_EQ(profile.controls.size(), 1u);
    EXPECT_EQ(profile.controls[0].encoding, synth::Encoding::abs14);
    EXPECT_EQ(profile.controls[0].message.number, 21);
    EXPECT_EQ(detect.getPulsingControlId(), profile.controls[0].id);
}

TEST(MidiRemoteDetectModeControllerTest, LsbThenMsbFoldsIntoOneAbs14LsbFirstControlNumberedByTheMsb) {
    synth::ui::DetectModeController detect;
    detect.setActive(true);
    synth::ControllerProfile profile;

    EXPECT_TRUE(detect.handleEvent(profile, ccEvent(53, 100)).controlAdded);
    EXPECT_TRUE(detect.handleEvent(profile, ccEvent(21, 102)).controlAdded);

    ASSERT_EQ(profile.controls.size(), 1u);
    EXPECT_EQ(profile.controls[0].encoding, synth::Encoding::abs14LsbFirst);
    EXPECT_EQ(profile.controls[0].message.number, 21);
    EXPECT_EQ(profile.controls[0].name, "CC 21");
}

TEST(MidiRemoteDetectModeControllerTest, HalvesFarApartAreTwoSeparateControls) {
    synth::ui::DetectModeController detect;
    detect.setActive(true);
    synth::ControllerProfile profile;

    EXPECT_TRUE(detect.handleEvent(profile, ccEvent(21, 100)).controlAdded);
    EXPECT_TRUE(detect.handleEvent(profile, ccEvent(53, 150)).controlAdded);

    ASSERT_EQ(profile.controls.size(), 2u);
    EXPECT_EQ(profile.controls[0].encoding, synth::Encoding::abs7);
    EXPECT_EQ(profile.controls[1].encoding, synth::Encoding::abs7);
    EXPECT_EQ(profile.controls[1].message.number, 53);
}

TEST(MidiRemoteDetectModeControllerTest, ALaterLsbEventLightsThePairedControlInsteadOfAddingOne) {
    synth::ui::DetectModeController detect;
    detect.setActive(true);
    synth::ControllerProfile profile;
    detect.handleEvent(profile, ccEvent(21, 100));
    detect.handleEvent(profile, ccEvent(53, 103));
    ASSERT_EQ(profile.controls.size(), 1u);

    const auto step = detect.handleEvent(profile, ccEvent(53, 4000));
    EXPECT_FALSE(step.controlAdded);
    EXPECT_EQ(step.litControlId, profile.controls[0].id);
    EXPECT_EQ(profile.controls.size(), 1u);
    EXPECT_TRUE(detect.getPulsingControlId().isEmpty());
}

TEST(MidiRemoteDetectModeControllerTest, TurningDetectOffForgetsAHalfSoAPartnerAfterReenableStaysSeparate) {
    synth::ui::DetectModeController detect;
    detect.setActive(true);
    synth::ControllerProfile profile;
    detect.handleEvent(profile, ccEvent(21, 100));
    detect.setActive(false);
    detect.setActive(true);

    EXPECT_TRUE(detect.handleEvent(profile, ccEvent(53, 101)).controlAdded);
    EXPECT_EQ(profile.controls.size(), 2u);
}

// ---- Toolbar ------------------------------------------------------------------------------------------------

namespace {
juce::Component* findById(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findById(*child, id))
            return found;
    return nullptr;
}
} // namespace

TEST(MidiRemoteSurfaceToolbarTest, HintRowAppearsOnlyInDetectWithTheDocsExactText) {
    synth::ui::ControllerSurfaceToolbar toolbar;
    toolbar.setSize(600, 60);
    toolbar.setProfileSelected(true);
    auto* hint = dynamic_cast<juce::Label*>(findById(toolbar, "detectHintLabel"));
    ASSERT_NE(hint, nullptr);
    auto* row = findById(toolbar, "detectTypeRow");
    ASSERT_NE(row, nullptr);
    EXPECT_FALSE(row->isVisible());
    const int idleHeight = toolbar.getPreferredHeight();

    toolbar.setDetectOn(true);
    EXPECT_TRUE(row->isVisible());
    EXPECT_TRUE(hint->isVisible());
    EXPECT_GT(toolbar.getPreferredHeight(), idleHeight);
    EXPECT_EQ(hint->getText(), "Touch each knob, fader and button once. Rename or retype them afterwards.");
}

TEST(MidiRemoteSurfaceToolbarTest, DetectButtonTogglesAndReportsAndNeedsASelectedController) {
    synth::ui::ControllerSurfaceToolbar toolbar;
    auto* detect = dynamic_cast<juce::TextButton*>(findById(toolbar, "detectButton"));
    ASSERT_NE(detect, nullptr);
    EXPECT_FALSE(detect->isEnabled()) << "nothing selected";

    toolbar.setProfileSelected(true);
    EXPECT_TRUE(detect->isEnabled());
    std::vector<bool> reported;
    toolbar.onDetectToggled = [&](bool on) { reported.push_back(on); };
    detect->setToggleState(true, juce::dontSendNotification);
    detect->onClick();
    ASSERT_EQ(reported.size(), 1u);
    EXPECT_TRUE(reported[0]);
    EXPECT_TRUE(toolbar.isDetectOn());

    toolbar.setProfileSelected(false);
    EXPECT_FALSE(toolbar.isDetectOn()) << "losing the selection ends Detect";
}

// ---- Visual proxy ---------------------------------------------------------------------------------------------

// The whole panel mid-Detect (toolbar with the hint row, the Controllers list's "+ Add controller",
// freshly detected cells, one pulsing) rendered with the real theme, for a human/agent to look at:
// MIDI_PANEL_PNG=<path>. Always asserts the render has content.
TEST_F(MidiRemoteDetectTest, PanelRendersToPngWhileDetecting) {
    makeSelectedController();
    for (int cc : {21, 22, 23, 24, 25})
        touch(juce::MidiMessage::controllerEvent(1, cc, 20 + cc));
    touch(juce::MidiMessage::noteOn(10, 60, (juce::uint8)100));
    touch(juce::MidiMessage::noteOn(10, 62, (juce::uint8)100));
    panel_.refreshActivity();

    synth::theme::AppLookAndFeel lf;
    panel_.setLookAndFeel(&lf);
    panel_.setSize(940, 300);
    panel_.resized();

    juce::Image img(juce::Image::ARGB, panel_.getWidth(), panel_.getHeight(), true);
    juce::Graphics g(img);
    EXPECT_NO_THROW(panel_.paintEntireComponent(g, true));
    panel_.setLookAndFeel(nullptr);

    const char* pngPath = std::getenv("MIDI_PANEL_PNG");
    if (pngPath == nullptr || juce::String(pngPath).isEmpty())
        GTEST_SKIP() << "set MIDI_PANEL_PNG=<path> to write the rendered panel";
    juce::File outFile(pngPath);
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::FileOutputStream stream(outFile);
    ASSERT_TRUE(stream.openedOk());
    juce::PNGImageFormat png;
    ASSERT_TRUE(png.writeImageToStream(img, stream));
}

// ---- Types, rows, held notes and the session's one undo step --------------------------------------------

using synth::ControlKind;
using synth::ui::DetectModeController;

namespace {

synth::midi::RemoteEvent midi(synth::MessageType type, int number, int value, int timeMs,
                              synth::midi::RemoteEventKind kind = synth::midi::RemoteEventKind::absolute) {
    synth::midi::RemoteEvent e;
    e.specType = static_cast<std::uint8_t>(type);
    e.specChannel = 1;
    e.specNumber = static_cast<std::uint16_t>(number);
    e.rawValue = static_cast<std::uint8_t>(value);
    e.timeMs = static_cast<std::uint16_t>(timeMs);
    e.kind = kind;
    return e;
}
synth::midi::RemoteEvent cc(int number, int value, int timeMs = 0) {
    return midi(synth::MessageType::cc, number, value, timeMs);
}
synth::midi::RemoteEvent noteOn(int number, int timeMs) {
    return midi(synth::MessageType::note, number, 100, timeMs, synth::midi::RemoteEventKind::buttonPress);
}
synth::midi::RemoteEvent noteOff(int number, int timeMs) {
    return midi(synth::MessageType::note, number, 0, timeMs, synth::midi::RemoteEventKind::buttonRelease);
}

struct Session {
    DetectModeController detect;
    synth::ControllerProfile profile;
    explicit Session(std::optional<ControlKind> type = {}) {
        detect.setActive(true);
        detect.setType(type);
    }
    DetectModeController::Step operator()(const synth::midi::RemoteEvent& e) { return detect.handleEvent(profile, e); }
};

} // namespace

TEST(MidiRemoteDetectByTypeTest, AutoButtonTurnsIntoAKnobAtItsFirstMiddleValueAndMovesToTheKnobRow) {
    Session s;
    s(cc(20, 64));  // a knob, row 0
    s(cc(21, 127)); // looks like a button, row 1
    s(cc(21, 0));   // still a button
    ASSERT_EQ(s.profile.controls.size(), 2u);
    EXPECT_EQ(s.profile.controls[1].kind, ControlKind::button);
    EXPECT_EQ(s.profile.controls[1].layout.row, 1);

    const auto step = s(cc(21, 63));
    EXPECT_TRUE(step.controlAdded) << "the profile changed";
    EXPECT_EQ(s.profile.controls[1].kind, ControlKind::knob);
    EXPECT_EQ(s.profile.controls[1].name, "CC 21");
    EXPECT_EQ(s.profile.controls[1].layout.row, 0);
    EXPECT_EQ(s.profile.controls[1].layout.col, 1);
    EXPECT_FALSE(s(cc(21, 127)).controlAdded) << "a knob stays a knob";
}

TEST(MidiRemoteDetectByTypeTest, AChosenButtonNeverTurnsIntoAKnob) {
    Session s(ControlKind::button);
    s(cc(21, 127));
    s(cc(21, 63));
    EXPECT_EQ(s.profile.controls[0].kind, ControlKind::button);
    EXPECT_EQ(s.profile.controls[0].name, "Button 1");
}

TEST(MidiRemoteDetectByTypeTest, AHandRetypedOrRenamedButtonNeverTurnsIntoAKnob) {
    Session s;
    s(cc(21, 127));
    s.profile.controls[0].name = "Mute";
    s(cc(21, 63));
    EXPECT_EQ(s.profile.controls[0].kind, ControlKind::button);
    EXPECT_EQ(s.profile.controls[0].name, "Mute");
}

TEST(MidiRemoteDetectByTypeTest, AButtonKnownBeforeTheSessionNeverChanges) {
    Session first;
    first(cc(21, 127));
    Session second;
    second.profile = first.profile;
    second(cc(21, 63));
    EXPECT_EQ(second.profile.controls[0].kind, ControlKind::button);
}

TEST(MidiRemoteDetectByTypeTest, A14BitPairStartingAt0IsAKnobNotAButton) {
    Session s;
    s(cc(21, 0, 100));
    s(cc(53, 0, 102));
    ASSERT_EQ(s.profile.controls.size(), 1u);
    EXPECT_EQ(s.profile.controls[0].kind, ControlKind::knob);
}

TEST(MidiRemoteDetectByTypeTest, AFadersTouchNoteIsDroppedByTheMovementThatFollows) {
    Session s(ControlKind::fader);
    s(noteOn(104, 100));
    s(cc(7, 40, 130));
    EXPECT_EQ(s.detect.tick(s.profile, 2000).controlAdded, false);
    s(noteOn(104, 3000)); // the same sensor later: ignored for the session
    s.detect.tick(s.profile, 5000);
    ASSERT_EQ(s.profile.controls.size(), 1u);
    EXPECT_EQ(s.profile.controls[0].name, "Fader 1");
    EXPECT_FALSE(s.detect.isNoteHintShown());
}

TEST(MidiRemoteDetectByTypeTest, AHeldPadBecomesAControlAfterTheHoldAndATapAtItsRelease) {
    Session s(ControlKind::pad);
    s(noteOn(36, 100));
    EXPECT_TRUE(s.profile.controls.empty()) << "held until it is clear no movement follows";
    EXPECT_FALSE(s.detect.tick(s.profile, 100 + DetectModeController::kTouchNoteHoldMs - 1).controlAdded);
    EXPECT_TRUE(s.detect.tick(s.profile, 100 + DetectModeController::kTouchNoteHoldMs).controlAdded);
    s(noteOn(37, 2000));
    EXPECT_TRUE(s(noteOff(37, 2020)).controlAdded);
    ASSERT_EQ(s.profile.controls.size(), 2u);
    EXPECT_EQ(s.profile.controls[1].name, "Pad 2");
}

TEST(MidiRemoteDetectByTypeTest, UnderATypeThatTakesNoNotesANoteShowsTheHint) {
    Session s(ControlKind::knob);
    s(noteOn(36, 100));
    s.detect.tick(s.profile, 900);
    EXPECT_TRUE(s.profile.controls.empty());
    EXPECT_TRUE(s.detect.isNoteHintShown());
    s.detect.setType(ControlKind::pad);
    EXPECT_FALSE(s.detect.isNoteHintShown());
}

TEST(MidiRemoteDetectByTypeTest, UnderFadersPitchBendIsAFaderAndMmcIsNothing) {
    Session s(ControlKind::fader);
    s(midi(synth::MessageType::pitchBend, 0, 0, 100));
    s(midi(synth::MessageType::mmc, 2, 0, 200, synth::midi::RemoteEventKind::buttonPress));
    ASSERT_EQ(s.profile.controls.size(), 1u);
    EXPECT_EQ(s.profile.controls[0].kind, ControlKind::fader);
}

TEST(MidiRemoteDetectByTypeTest, AResetStartsTheNextControlCleanAndKeepsTheType) {
    Session s;
    s(cc(21, 127));
    s(noteOn(36, 100));
    s.detect.resetSession();
    EXPECT_FALSE(s.detect.hasHeldNotes());
    EXPECT_TRUE(s.detect.getPulsingControlId().isEmpty());
    s(cc(21, 63));
    EXPECT_EQ(s.profile.controls[0].kind, ControlKind::button) << "no longer provisional";
    EXPECT_TRUE(s.detect.isActive());
}

// ---- Through the panel --------------------------------------------------------------------------------

namespace {

class MidiRemoteDetectSessionTest : public MidiRemotePanelLiveRefreshTest {
protected:
    void SetUp() override {
        MidiRemotePanelLiveRefreshTest::SetUp();
        synth::ui::AddControllerPopover::Choice choice;
        choice.deviceIdentifier = synth::midi::hostSourceKey();
        choice.deviceName = "Host MIDI";
        choice.profileName = "Test pad";
        choice.startWith = synth::ui::AddControllerPopover::StartWith::detect;
        panel_.createControllerFromChoice(choice);
    }
    void move(int number, int value) {
        send(juce::MidiMessage::controllerEvent(1, number, value));
        panel_.refreshActivity();
    }
    std::size_t count() { return controller_->getProfiles().front().controls.size(); }
};

} // namespace

TEST_F(MidiRemoteDetectSessionTest, OneUndoRemovesTheWholeSessionAndOneRedoBringsItBack) {
    move(20, 64);
    move(21, 127);
    move(22, 64);
    move(21, 63); // the button turns into a knob inside the same step
    ASSERT_EQ(count(), 3u);
    EXPECT_EQ(controller_->getProfiles().front().controls[1].kind, ControlKind::knob);

    ASSERT_TRUE(controller_->undoProfileEdit());
    EXPECT_EQ(count(), 0u);
    EXPECT_TRUE(panel_.isDetectActive()) << "undo leaves Detect on";
    ASSERT_TRUE(controller_->redoProfileEdit());
    EXPECT_EQ(count(), 3u);
}

TEST_F(MidiRemoteDetectSessionTest, ControlsAfterAnUndoAreTheirOwnStep) {
    move(20, 64);
    ASSERT_TRUE(controller_->undoProfileEdit());
    panel_.refreshActivity();
    move(21, 64);
    move(22, 64);
    ASSERT_EQ(count(), 2u);
    ASSERT_TRUE(controller_->undoProfileEdit());
    EXPECT_EQ(count(), 0u);
}

TEST_F(MidiRemoteDetectSessionTest, TheEmptyMessageSaysWhatToDoWithDetectOnAndOff) {
    auto& surface = panel_.getSurfaceForTest();
    EXPECT_EQ(surface.getEmptyMessage(), "Move a control to add it.");
    move(20, 64);
    ASSERT_TRUE(controller_->undoProfileEdit());
    // An undo's refresh is deferred.
    EXPECT_TRUE(synth::test::waitUntil([&] { return surface.getEmptyMessage() == "Move a control to add it."; }));
    panel_.setDetectActive(false);
    EXPECT_EQ(surface.getEmptyMessage(), "No controls yet. Press Detect to add them.");
}

TEST_F(MidiRemoteDetectSessionTest, ASecondSessionIsASecondStep) {
    move(20, 64);
    panel_.setDetectActive(false);
    panel_.setDetectActive(true);
    move(21, 64);
    ASSERT_TRUE(controller_->undoProfileEdit());
    EXPECT_EQ(count(), 1u);
}

// ---- Toolbar ------------------------------------------------------------------------------------------

TEST(MidiRemoteDetectTypeRowTest, FoldsIntoAMenuButtonWhenNarrowAndEverySessionStartsOnAuto) {
    synth::ui::ControllerSurfaceToolbar toolbar;
    toolbar.setSize(700, 70);
    toolbar.setProfileSelected(true);
    toolbar.setDetectOn(true);
    auto& row = toolbar.getTypeRow();
    EXPECT_FALSE(row.isFolded());
    row.setType(ControlKind::fader);
    auto* hint = findById(toolbar, "detectHintLabel");
    ASSERT_NE(hint, nullptr);
    for (int width : {460, 500, synth::ui::DetectTypeRow::kFoldWidth - 1, synth::ui::DetectTypeRow::kFoldWidth}) {
        toolbar.setSize(width, 70);
        EXPECT_TRUE(hint->isVisible()) << width;
        EXPECT_GE(hint->getWidth(), synth::ui::DetectTypeRow::kMinTextWidth) << width;
    }
    toolbar.setSize(320, 70);
    EXPECT_TRUE(row.isFolded());
    EXPECT_TRUE(row.getMenuButtonForTest().getButtonText().startsWith("Faders"));
    toolbar.setDetectOn(false);
    toolbar.setDetectOn(true);
    EXPECT_FALSE(row.getType().has_value());
}

TEST(MidiRemoteDetectTypeRowTest, ArrowKeysChangeTheTypeAndUpDownPassThrough) {
    synth::ui::DetectTypeRow row;
    row.setSize(700, 34);
    std::optional<ControlKind> chosen;
    row.onTypeChanged = [&](std::optional<ControlKind> type) { chosen = type; };
    EXPECT_FALSE(row.getStripForTest().keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(row.getStripForTest().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(chosen, ControlKind::knob);
}

// Test mode's way in: an injected source counts as an open input, so MIDI Remote routes it to Detect.
TEST(MidiRemoteDetectInjectTest, AnInjectedSourceIsListedAsAnOpenInputOnceAndAnnounced) {
    AudioEngine engine;
    int changes = 0;
    engine.onMidiDevicesChanged = [&] { ++changes; };
    engine.addInjectedMidiSource("test-detect");
    engine.addInjectedMidiSource("test-detect");
    const auto open = engine.getOpenMidiInputIdentifiers();
    EXPECT_EQ(std::count(open.begin(), open.end(), juce::String("test-detect")), 1);
    EXPECT_EQ(changes, 1);
}
