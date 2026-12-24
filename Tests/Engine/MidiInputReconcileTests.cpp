// MidiInputReconcileTests.cpp
//
// A MIDI input device ticked in Settings > Audio's MIDI Input list AFTER app launch (a
// controller plugged in later, or one the OS enumerates late) must become visible to MIDI
// Learn/MIDI Remote and to general MIDI input, not just whatever was available when
// AudioEngine::initialiseDevices()'s one-shot launch loop ran. AudioEngine::changeListenerCallback
// now calls reconcileMidiInputs() (Source/AudioEngine/AudioEngineMidi.cpp) on every
// AudioDeviceManager change broadcast to keep midiInputs in step with the Audio tab's checkboxes.
//
// juce::MidiInput's constructor is private (only openDevice()/createNewDevice() can make one, and
// both talk to real OS MIDI drivers -- see Tests/Engine/BounceExporter/BounceExporterTransportTests.cpp's
// own note on this), so the "a ticked device actually ends up open" leg cannot be proven headlessly
// here -- see the file-level note in each test below for exactly what IS provable without hardware.
//
// House rules as everywhere else (Tests/Engine/AudioInputTests.cpp): no real audio/MIDI device
// opened, no sleeps, no network. A HostMode::Standalone engine here never has initialise() called
// on it, since that opens a real audio device; changeListenerCallback is invoked directly instead
// of relying on juce::ChangeBroadcaster's async dispatch, the same way other tests in this repo
// drive a callback method directly rather than pumping a message loop.

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/MidiInputChoices.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

namespace {

/** AudioEngine with the "what MIDI devices does JUCE see as connected" query intercepted -- the
 *  same seam pattern as SeamEngine (Tests/Engine/AudioInputTests.cpp) overriding
 *  initialiseDevices(), but for reconcileMidiInputs()'s own device-list query (availableMidiInputs()),
 *  so a test can inject devices without a real controller attached to the machine running it. */
class MidiSeamEngine : public AudioEngine {
public:
    using AudioEngine::AudioEngine;

    std::vector<juce::MidiDeviceInfo> fakeDevices;

protected:
    juce::Array<juce::MidiDeviceInfo> availableMidiInputs() const override {
        juce::Array<juce::MidiDeviceInfo> result;
        for (auto& info : fakeDevices)
            result.add(info);
        return result;
    }
};

juce::MidiDeviceInfo makeFakeDevice(const juce::String& name, const juce::String& identifier) {
    juce::MidiDeviceInfo info;
    info.name = name;
    info.identifier = identifier;
    return info;
}

} // namespace

// ============================================================================
// HostMode::Hosted never touches the device list (Source/CLAUDE.md's MIDI-path tripwire)
// ============================================================================

TEST(MidiInputReconcileTest, HostedModeNeverOpensAnythingEvenWhenTicked) {
    // Ticking a fake device AND running the reconcile must still be a complete no-op in Hosted
    // mode -- changeListenerCallback's own isHosted() guard makes reconcileMidiInputs()
    // structurally unreachable, so this proves the guard, not merely "nothing matched".
    MidiSeamEngine engine(AudioEngine::HostMode::Hosted);
    engine.fakeDevices.push_back(makeFakeDevice("Fake Controller", "fake-id-1"));
    engine.getDeviceManager().setMidiInputDeviceEnabled("fake-id-1", true);

    engine.changeListenerCallback(&engine.getDeviceManager());

    EXPECT_TRUE(engine.getOpenMidiInputIdentifiers().empty());
}

// ============================================================================
// The callback only ever reacts to its own device manager
// ============================================================================

TEST(MidiInputReconcileTest, WrongBroadcasterIsIgnored) {
    // changeListenerCallback is only ever subscribed to the engine's own deviceManager; a stray
    // call with a different broadcaster must not run the reconcile at all.
    MidiSeamEngine engine(AudioEngine::HostMode::Standalone);
    engine.fakeDevices.push_back(makeFakeDevice("Fake Controller", "fake-id-1"));
    engine.getDeviceManager().setMidiInputDeviceEnabled("fake-id-1", true);

    juce::ChangeBroadcaster unrelated;
    engine.changeListenerCallback(&unrelated);

    EXPECT_TRUE(engine.getOpenMidiInputIdentifiers().empty());
}

// ============================================================================
// With the launch rule off (TestMain's process-wide seam), only an enabled device is a candidate
// ============================================================================

TEST(MidiInputReconcileTest, UntickedDeviceIsNeverOpened) {
    MidiSeamEngine engine(AudioEngine::HostMode::Standalone);
    engine.fakeDevices.push_back(makeFakeDevice("Fake Controller", "fake-id-1"));
    // Deliberately never ticked in the device manager.

    engine.changeListenerCallback(&engine.getDeviceManager());

    EXPECT_TRUE(engine.getOpenMidiInputIdentifiers().empty());
}

TEST(MidiInputReconcileTest, TickedDeviceThatCannotActuallyOpenIsASafeNoOp) {
    // A bogus identifier can never resolve to a real juce::MidiInput (openDevice() returns
    // nullptr for it), so this cannot prove a REAL device ends up open -- only that ticking one,
    // then running the reconcile, never throws/crashes and leaves the open set exactly where a
    // failed open leaves it. See the file header for why the positive "it actually opened" leg
    // cannot be proven headlessly.
    MidiSeamEngine engine(AudioEngine::HostMode::Standalone);
    engine.fakeDevices.push_back(makeFakeDevice("Fake Controller", "Definitely-Not-A-Real-Identifier-92348"));
    engine.getDeviceManager().setMidiInputDeviceEnabled("Definitely-Not-A-Real-Identifier-92348", true);

    EXPECT_NO_THROW(engine.changeListenerCallback(&engine.getDeviceManager()));
    EXPECT_TRUE(engine.getOpenMidiInputIdentifiers().empty());
}

// ============================================================================
// onMidiDevicesChanged only fires when the open set actually changed
// ============================================================================

TEST(MidiInputReconcileTest, NothingToDoNeverFiresOnMidiDevicesChanged) {
    // A pure sample-rate/buffer-size change also broadcasts through this same
    // changeListenerCallback -- the hook must not fire (and MidiLearnController::refreshSources()
    // must not re-run) when reconcileMidiInputs() found nothing to open or close.
    MidiSeamEngine engine(AudioEngine::HostMode::Standalone);
    bool fired = false;
    engine.onMidiDevicesChanged = [&] { fired = true; };

    engine.changeListenerCallback(&engine.getDeviceManager());

    EXPECT_FALSE(fired);
}

TEST(MidiInputReconcileTest, HostedModeNeverFiresOnMidiDevicesChanged) {
    MidiSeamEngine engine(AudioEngine::HostMode::Hosted);
    engine.fakeDevices.push_back(makeFakeDevice("Fake Controller", "fake-id-1"));
    engine.getDeviceManager().setMidiInputDeviceEnabled("fake-id-1", true);
    bool fired = false;
    engine.onMidiDevicesChanged = [&] { fired = true; };

    engine.changeListenerCallback(&engine.getDeviceManager());

    EXPECT_FALSE(fired);
}

// ============================================================================
// Hotplug: an input plugged in after launch, the user's switches, replugs, and what arrived
// ============================================================================
// The rules are tested on synth::planMidiInputs with made-up devices. The engine tests open a real in-process virtual
// source and skip where the machine has no OS MIDI service.

namespace {

using Devices = juce::Array<juce::MidiDeviceInfo>;

const juce::MidiDeviceInfo kKeys{"Keys", "keys-1"};
const juce::MidiDeviceInfo kSynth{"Synth", "synth-1"};
const juce::MidiDeviceInfo kSynthReplugged{"Synth", "synth-2"};

bool all(const juce::String&) { return true; }

synth::MidiInputPlan plan(const Devices& available, const Devices& open, const synth::MidiInputChoices& choices) {
    return synth::planMidiInputs(available, open, choices, all, true);
}

/** The launch rule, on for one test. */
struct OpenAllInputs {
    OpenAllInputs() { AudioEngine::setOpenAllMidiInputsForTest(true); }
    ~OpenAllInputs() { AudioEngine::setOpenAllMidiInputsForTest(false); }
};

/** An engine that sees only the test's own virtual source, never the machine's real inputs. */
class PluggableEngine : public AudioEngine {
public:
    using AudioEngine::AudioEngine;
    juce::String sourceName;

protected:
    Devices availableMidiInputs() const override {
        Devices result;
        for (const auto& info : juce::MidiInput::getAvailableDevices())
            if (info.name == sourceName)
                result.add(info);
        return result;
    }
};

struct VirtualSource {
    juce::String name = "Hotplug Test Source " + juce::Uuid().toString().substring(0, 8);
    std::unique_ptr<juce::MidiOutput> output;
    juce::MidiDeviceInfo info;

    bool plugIn() {
#if !JUCE_WINDOWS
        output = juce::MidiOutput::createNewDevice(name);
#endif
        if (output == nullptr)
            return false;
        const auto deadline = juce::Time::getMillisecondCounter() + 5000;
        while (juce::Time::getMillisecondCounter() < deadline) {
            for (const auto& device : juce::MidiInput::getAvailableDevices())
                if (device.name == name) {
                    info = device;
                    return true;
                }
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        }
        return false;
    }
};

long openCount(const AudioEngine& engine, const juce::String& identifier) {
    const auto open = engine.getOpenMidiInputIdentifiers();
    return std::count(open.begin(), open.end(), identifier);
}

} // namespace

// ---- What to open and close ----

TEST(MidiInputPlanTest, ADeviceThatAppearsAfterLaunchIsOpened) {
    const auto result = plan({kKeys, kSynth}, {kKeys}, {});
    ASSERT_EQ(result.open.size(), 1);
    EXPECT_EQ(result.open[0].identifier, "synth-1");
    EXPECT_TRUE(result.close.isEmpty());
}

TEST(MidiInputPlanTest, AnUnpluggedDeviceIsClosed) {
    const auto result = plan({kKeys}, {kKeys, kSynth}, {});
    EXPECT_TRUE(result.open.isEmpty());
    EXPECT_EQ(result.close, juce::StringArray{"synth-1"});
}

TEST(MidiInputPlanTest, AReplugUnderANewIdentifierSwapsTheOpenInput) {
    const auto result = plan({kSynthReplugged}, {kSynth}, {});
    ASSERT_EQ(result.open.size(), 1);
    EXPECT_EQ(result.open[0].identifier, "synth-2");
    EXPECT_EQ(result.close, juce::StringArray{"synth-1"});
}

TEST(MidiInputPlanTest, ASwitchedOffDeviceStaysClosedAndIsClosedIfOpen) {
    synth::MidiInputChoices choices;
    choices.setOff(kSynth, true, {kSynth});
    EXPECT_TRUE(plan({kSynth}, {}, choices).open.isEmpty());
    EXPECT_EQ(plan({kSynth}, {kSynth}, choices).close, juce::StringArray{"synth-1"});
    // Still off when it comes back under a new identifier.
    EXPECT_TRUE(plan({kSynthReplugged}, {}, choices).open.isEmpty());
}

TEST(MidiInputPlanTest, AnOpenOrTwiceListedDeviceIsNeverOpenedAgain) {
    EXPECT_TRUE(plan({kSynth}, {kSynth}, {}).open.isEmpty());
    EXPECT_EQ(plan({kSynth, kSynth}, {}, {}).open.size(), 1);
}

TEST(MidiInputChoicesTest, SwitchingBackOnUnlistsAndTheListSurvivesASave) {
    synth::MidiInputChoices saved;
    EXPECT_TRUE(saved.setOff(kSynth, true, {kSynth}));
    synth::MidiInputChoices loaded;
    loaded.loadJson(saved.toJson());
    EXPECT_TRUE(loaded.isOff(kSynth, {kSynth}));
    EXPECT_FALSE(loaded.isOff(kKeys, {kSynth, kKeys}));
    EXPECT_TRUE(loaded.setOff(kSynth, false, {kSynth}));
    EXPECT_FALSE(loaded.isOff(kSynth, {kSynth}));
    loaded.loadJson("not json");
    EXPECT_FALSE(loaded.isOff(kSynth, {kSynth}));
}

TEST(MidiInputChoicesTest, ASecondDeviceWithTheSameNameIsNotSwitchedOffWithIt) {
    synth::MidiInputChoices choices;
    choices.setOff(kSynth, true, {kSynth, kSynthReplugged});
    EXPECT_FALSE(choices.isOff(kSynthReplugged, {kSynth, kSynthReplugged}));
}

TEST(MidiInputResolveTest, ATracksInputIsFoundAgainByAUniqueName) {
    EXPECT_EQ(synth::resolveMidiInputId("synth-1", "Synth", {kSynth}), "synth-1");
    EXPECT_EQ(synth::resolveMidiInputId("synth-1", "Synth", {kKeys, kSynthReplugged}), "synth-2");
    EXPECT_EQ(synth::resolveMidiInputId("synth-1", "Synth", {kKeys}), "synth-1");
    EXPECT_EQ(synth::resolveMidiInputId("gone", "Synth", {kSynth, kSynthReplugged}), "gone");
    EXPECT_EQ(synth::resolveMidiInputId({}, {}, {kSynth}), juce::String());
}

// ---- The engine, against a real virtual source ----

// The engine reacts to the device manager's broadcast, so it needs JUCE to send one when an input appears.
TEST(MidiInputHotplugTest, TheDeviceManagerBroadcastsWhenAnInputAppears) {
    struct Listener : juce::ChangeListener {
        int calls = 0;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { ++calls; }
    } listener;
    juce::AudioDeviceManager manager;
    manager.addChangeListener(&listener);

    VirtualSource source;
    if (!source.plugIn())
        GTEST_SKIP() << "no OS MIDI service";
    for (int i = 0; i < 300 && listener.calls == 0; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);

    EXPECT_GT(listener.calls, 0);
    manager.removeChangeListener(&listener);
}

TEST(MidiInputHotplugTest, AnInputPluggedInAfterLaunchIsOpenedOnce) {
    const OpenAllInputs launchRule;
    PluggableEngine engine(AudioEngine::HostMode::Standalone);
    VirtualSource source;
    engine.sourceName = source.name;
    engine.changeListenerCallback(&engine.getDeviceManager()); // nothing plugged in yet
    ASSERT_TRUE(engine.getOpenMidiInputIdentifiers().empty());

    if (!source.plugIn())
        GTEST_SKIP() << "no OS MIDI service";
    engine.changeListenerCallback(&engine.getDeviceManager()); // never ticked in Settings
    engine.changeListenerCallback(&engine.getDeviceManager());

    EXPECT_EQ(openCount(engine, source.info.identifier), 1);
}

TEST(MidiInputHotplugTest, SwitchingAnInputOffClosesItAndAReplugDoesNotReopenIt) {
    const OpenAllInputs launchRule;
    PluggableEngine engine(AudioEngine::HostMode::Standalone);
    VirtualSource source;
    engine.sourceName = source.name;
    if (!source.plugIn())
        GTEST_SKIP() << "no OS MIDI service";
    engine.changeListenerCallback(&engine.getDeviceManager());
    ASSERT_EQ(openCount(engine, source.info.identifier), 1);
    EXPECT_TRUE(engine.isMidiInputOn(source.info));

    engine.setMidiInputOn(source.info, false);
    engine.changeListenerCallback(&engine.getDeviceManager());
    engine.openMidiDevicesForRemote({source.name});
    EXPECT_EQ(openCount(engine, source.info.identifier), 0);
    EXPECT_FALSE(engine.isMidiInputOn(source.info));

    engine.setMidiInputOn(source.info, true);
    EXPECT_EQ(openCount(engine, source.info.identifier), 1);
}

TEST(MidiInputHotplugTest, APluginNeverOpensAPluggedInInput) {
    const OpenAllInputs launchRule;
    PluggableEngine engine(AudioEngine::HostMode::Hosted);
    VirtualSource source;
    engine.sourceName = source.name;
    if (!source.plugIn())
        GTEST_SKIP() << "no OS MIDI service";
    engine.changeListenerCallback(&engine.getDeviceManager());
    engine.setMidiInputOn(source.info, true);
    EXPECT_TRUE(engine.getOpenMidiInputIdentifiers().empty());
}

// ---- What arrived, for the headers and the log ----

TEST(MidiInputActivityTest, NotesAreCountedPerDeviceAndChannel) {
    AudioEngine engine(AudioEngine::HostMode::Standalone);
    auto& sources = engine.getMidiInputSources();
    const int synth = sources.sourceFor("synth-1");
    const int keys = sources.sourceFor("keys-1");

    engine.handleIncomingMidiMessageFromSource("synth-1", juce::MidiMessage::noteOn(3, 60, 1.0f));
    engine.handleIncomingMidiMessageFromSource("synth-1", juce::MidiMessage::noteOff(3, 60));
    engine.handleIncomingMidiMessageFromSource("synth-1", juce::MidiMessage::controllerEvent(3, 1, 10));

    EXPECT_EQ(sources.getNoteCount(synth, 3), 1u);
    EXPECT_EQ(sources.getNoteCount(synth, 1), 0u);
    EXPECT_EQ(sources.getNoteCount(keys, 3), 0u);
    EXPECT_EQ(sources.getNoteCount(synth::MidiInputSources::kNoSource, 3), 1u);
    const auto first = sources.getNoteStamp(synth, 3);
    engine.handleIncomingMidiMessageFromSource("keys-1", juce::MidiMessage::noteOn(1, 60, 1.0f));
    EXPECT_GT(sources.getNoteStamp(keys, 1), first);
}

TEST(MidiInputActivityTest, ADevicesFirstMessageIsReportedOnce) {
    AudioEngine engine(AudioEngine::HostMode::Standalone);
    auto& sources = engine.getMidiInputSources();
    sources.sourceFor("synth-1");

    engine.handleIncomingMidiMessageFromSource("synth-1", juce::MidiMessage::controllerEvent(1, 1, 10));
    engine.handleIncomingMidiMessageFromSource("synth-1", juce::MidiMessage::noteOn(1, 60, 1.0f));
    const auto first = sources.takeFirstMessages();
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first[0].identifier, "synth-1");
    EXPECT_EQ(first[0].status, 0xb0);
    engine.handleIncomingMidiMessageFromSource("synth-1", juce::MidiMessage::noteOn(1, 61, 1.0f));
    EXPECT_TRUE(sources.takeFirstMessages().empty());
}
