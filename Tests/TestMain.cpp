#include "AudioEngine/AudioEngine.h"
#include "Auth/KeychainTokenStore.h"
#include "MainComponent/MainComponent.h"
#include "Plugin/Hosting/PluginScanService.h"
#include "SilentLookAndFeel.h"
#include "SoundPacks/SoundPackFetch.h"
#include "TestMode/AutomationHiding.h"
#include "TestWait.h"
#include "Timeline/AudioClipProcess.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UserSettings.h"
#include "WindowsCrashReport.h"
#include <cstdlib>
#include <gtest/gtest.h>
#include <iostream>
#include <juce_events/juce_events.h>
#include <string>
#include <vector>
#if !JUCE_WINDOWS
#include <unistd.h>
#endif

#if !JUCE_WINDOWS
// The scan child of PluginScanTest.CancellingAScanDoesNotWaitForAProcessThePluginLeftBehind: it hangs, and a process of
// its own that inherited its stdout outlives it for a few seconds. "Loading" is the file the test waits for.
static bool runHeldPipeScanChild(const juce::StringArray& args) {
    const int flag = args.indexOf(synth::PluginScanService::kScanArgvFlag);
    if (flag < 0 || args[flag + 1] != "TestHeldPipe")
        return false;
    constexpr unsigned kHoldSeconds = 10;
    if (fork() == 0) {
        sleep(kHoldSeconds);
        _exit(0);
    }
    juce::File(args[flag + 2]).create();
    sleep(kHoldSeconds);
    return true;
}
#endif

// Drain pending async messages after each test to prevent cross-test pollution from callAsync/timer callbacks. It
// runs every message already queued, not a fixed slice: a test that builds hundreds of cards (CardBodyOverlap) leaves
// more async updates than a 10 ms slice delivers, and the next test's first click then waits behind them. The limit
// only guards against a queue that never drains: on a Linux coverage build such a backlog has taken minutes, and what
// is left after a short limit makes later tests' own waits (a socket reply, a posted callback) run out.
class MessageQueueDrainer : public ::testing::EmptyTestEventListener {
    void OnTestEnd(const ::testing::TestInfo&) override {
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
            if (!synth::test::flushMessageQueue(kDrainLimitMs))
                std::cout << "MessageQueueDrainer: the queue did not drain in " << kDrainLimitMs << " ms" << std::endl;
        synth::ui::resetFocusVisibleForTest(); // a test that pressed the mouse last leaves every focus ring hidden
    }
    static constexpr int kDrainLimitMs = 300000;
};

// The motion test seams are process-wide: a test that turns one on and never back off makes every later test in the
// same process (and so which shard it lands in) animate where it expects an instant change. After each test this names
// a test that left one changed, puts the default back so the rest of the run is unaffected, and fails the run.
class MotionSeamLeakCheck : public ::testing::EmptyTestEventListener {
public:
    static std::vector<std::string>& leakers() {
        static std::vector<std::string> names;
        return names;
    }

private:
    void OnTestEnd(const ::testing::TestInfo& info) override {
        const bool leaked = synth::ui::FadeVisibility::animatesOffScreenForTest() ||
                            synth::ui::PopupMotion::animatesOffScreenForTest() ||
                            synth::ui::animationMode() != synth::ui::AnimationMode::followSystem;
        if (!leaked)
            return;
        leakers().push_back(std::string(info.test_suite_name()) + "." + info.name());
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::PopupMotion::setAnimateOffScreenForTest(false);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    }
};

// The real-audio-device switch is process-wide: a test that turns it on and never back off lets every later engine open
// the developer's output. After each test this names a test that left it on, puts it back off and fails the run.
class RealAudioDeviceLeakCheck : public ::testing::EmptyTestEventListener {
public:
    static std::vector<std::string>& leakers() {
        static std::vector<std::string> names;
        return names;
    }

private:
    void OnTestEnd(const ::testing::TestInfo& info) override {
        if (!AudioEngine::realAudioDevicesAllowed())
            return;
        leakers().push_back(std::string(info.test_suite_name()) + "." + info.name());
        AudioEngine::setRealAudioDevicesAllowedForTest(false);
    }
};

// The Mixer's section hide flags, the bottom dock's open flag and the metronome's count-in are saved in the settings
// file every MainComponent in the process loads, and in the one a shard's re-run starts from: a test that leaves one
// changed makes later mixers open with no insert or send rows, or later windows open with the dock showing (a serial
// run then fails tests the shards pass), or a later Record start bars early. The same goes for the level Normalize
// remembers, which a later Normalize reads as its target. After each test this names a test that changed one, puts it
// back and fails the run. The file is only parsed when its time or size changed.
class SharedSettingsLeakCheck : public ::testing::EmptyTestEventListener {
public:
    static std::vector<std::string>& leakers() {
        static std::vector<std::string> names;
        return names;
    }

private:
    static constexpr const char* kKeys[] = {"mixerSectionInsertsHidden", "mixerSectionSendsHidden",
                                            "mixerSectionEqHidden", "bottomDockVisible", "timelineCountInBars"};
    // Kept as text: no key and any value all differ.
    static constexpr const char* kTextKeys[] = {synth::kNormalizeLevelSettingKey};

    void OnTestStart(const ::testing::TestInfo&) override { before_ = read(); }

    void OnTestEnd(const ::testing::TestInfo& info) override {
        const auto after = read();
        if (after == before_)
            return;
        leakers().push_back(std::string(info.test_suite_name()) + "." + info.name());
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::userSettingsOptions());
        if (auto* settings = props.getUserSettings()) {
            // Every one of these defaults to off (0), and a stored "0" is not the same as no key (the dock migrates an
            // old key only when the new one is absent), so off is restored by removing it.
            for (int i = 0; i < (int)std::size(kKeys); ++i)
                if (before_[i] != "0")
                    settings->setValue(kKeys[i], before_[i]);
                else
                    settings->removeValue(kKeys[i]);
            for (int i = 0; i < (int)std::size(kTextKeys); ++i)
                if (const auto& value = before_[(int)std::size(kKeys) + i]; value.isNotEmpty())
                    settings->setValue(kTextKeys[i], value);
                else
                    settings->removeValue(kTextKeys[i]);
            settings->saveIfNeeded();
        }
    }

    // One number per key (a flag is 0 or 1; a missing one reads as "0"), then each text key's value (a missing one
    // reads as empty).
    juce::StringArray read() {
        const auto file = synth::userSettingsOptions().getDefaultFile();
        const auto time = file.getLastModificationTime();
        const auto size = file.getSize();
        if (!cached_.isEmpty() && time == time_ && size == size_)
            return cached_;
        time_ = time;
        size_ = size;
        juce::PropertiesFile settings(file, synth::userSettingsOptions());
        cached_.clear();
        for (const auto* key : kKeys)
            cached_.add(juce::String(settings.getIntValue(key, 0)));
        for (const auto* key : kTextKeys)
            cached_.add(settings.getValue(key));
        return cached_;
    }

    juce::StringArray before_, cached_;
    juce::Time time_;
    juce::int64 size_ = 0;
};

// A dialog still on the desktop when its test ends outlives the test's own objects it shows (a module, a rig): JUCE
// deletes a closed dialog on a later message-loop turn, here in MessageQueueDrainer, and its destructor then reads
// freed memory, crashing some later test at random. Listeners end in reverse order, so this runs before the drain. It
// names each test once per window and fails the run; the test deletes its windows before its objects go
// (ModalCloseKeys' DialogsDeletedFirst).
class DialogLeakCheck : public ::testing::EmptyTestEventListener {
public:
    static std::vector<std::string>& leakers() {
        static std::vector<std::string> names;
        return names;
    }

private:
    void OnTestEnd(const ::testing::TestInfo& info) override {
        auto& desktop = juce::Desktop::getInstance();
        bool leaked = false;
        for (int i = 0; i < desktop.getNumComponents(); ++i) {
            auto* dialog = dynamic_cast<juce::DialogWindow*>(desktop.getComponent(i));
            if (dialog == nullptr || isReported(*dialog))
                continue;
            reported_.emplace_back(dialog);
            leaked = true;
        }
        if (leaked)
            leakers().push_back(std::string(info.test_suite_name()) + "." + info.name());
    }

    bool isReported(const juce::Component& dialog) const {
        for (const auto& seen : reported_)
            if (seen.getComponent() == &dialog)
                return true;
        return false;
    }

    std::vector<juce::Component::SafePointer<juce::Component>> reported_;
};

// A call-out box still on the desktop when its test ends holds the modal state, so every later test's clicks go to it.
// It names each test once per box and fails the run; the test closes its popovers before it returns
// (synth::test::finishPopupTest in UI/Layout/PopupTestCleanup.h).
class CallOutLeakCheck : public ::testing::EmptyTestEventListener {
public:
    static std::vector<std::string>& leakers() {
        static std::vector<std::string> names;
        return names;
    }

private:
    void OnTestEnd(const ::testing::TestInfo& info) override {
        auto& desktop = juce::Desktop::getInstance();
        bool leaked = false;
        for (int i = 0; i < desktop.getNumComponents(); ++i) {
            auto* box = dynamic_cast<juce::CallOutBox*>(desktop.getComponent(i));
            if (box == nullptr || isReported(*box))
                continue;
            reported_.emplace_back(box);
            leaked = true;
        }
        if (leaked)
            leakers().push_back(std::string(info.test_suite_name()) + "." + info.name());
    }

    bool isReported(const juce::Component& box) const {
        for (const auto& seen : reported_)
            if (seen.getComponent() == &box)
                return true;
        return false;
    }

    std::vector<juce::Component::SafePointer<juce::Component>> reported_;
};

// Test-mode clicks (TestModeInput) leave the synthetic pointer where they last pressed, for the tooltip and the popover
// click-away rules; it never carries into the next test, which would read a press at that stale point.
class SyntheticPointerReset : public ::testing::EmptyTestEventListener {
    void OnTestEnd(const ::testing::TestInfo&) override { synth::ui::clearSyntheticPointer(); }
};

int main(int argc, char** argv) {
    // The real ChildLauncher re-executes THIS binary with `--scan-plugin <fmt> <file> <token>`
    // (any test that lets a MainComponent's eager scan use the default launcher). Serve that as
    // Main.cpp does and exit BEFORE gtest starts: otherwise the child re-runs the whole suite (and
    // inherits AGENTSYNTH_SETTINGS_DIR / GTEST_SHARD_INDEX), racing its parent on the same
    // settings file -- flaky tests.
    {
        juce::StringArray args;
        for (int i = 0; i < argc; ++i)
            args.add(juce::String::fromUTF8(argv[i]));
#if !JUCE_WINDOWS
        if (runHeldPipeScanChild(args))
            return 1;
#endif
        juce::String scanXml;
        if (const auto exitCode = synth::runPluginScanChildMode(args, scanXml, /*suppressCrashDialog=*/true)) {
            if (scanXml.isNotEmpty())
                std::cout << scanXml << std::endl;
            std::cout.flush();
            return *exitCode;
        }
    }

#if JUCE_WINDOWS
    synth::tests::crashreport::install();
#endif
    juce::ScopedJuceInitialiser_GUI juceInit;

    // The suite puts real native windows and dialogs on the desktop; they stay invisible, click-through and never take
    // focus, so the developer keeps using the machine while it runs. AGENTSYNTH_TESTS_VISIBLE=1 shows them again.
    const char* visible = std::getenv("AGENTSYNTH_TESTS_VISIBLE");
    if (visible == nullptr || std::string(visible) != "1")
        synth::testmode::hideAutomationWindows();
    ::testing::InitGoogleTest(&argc, argv);
    synth::testmode::muteAlertSounds(); // an app look and feel in a test stays silent too
    ::testing::UnitTest::GetInstance()->listeners().Append(new synth::tests::SilentAlertSoundsListener());
    ::testing::UnitTest::GetInstance()->listeners().Append(new MessageQueueDrainer());
    ::testing::UnitTest::GetInstance()->listeners().Append(new MotionSeamLeakCheck());
    ::testing::UnitTest::GetInstance()->listeners().Append(new RealAudioDeviceLeakCheck());
    ::testing::UnitTest::GetInstance()->listeners().Append(new SharedSettingsLeakCheck());
    ::testing::UnitTest::GetInstance()->listeners().Append(new DialogLeakCheck());
    ::testing::UnitTest::GetInstance()->listeners().Append(new CallOutLeakCheck());
    ::testing::UnitTest::GetInstance()->listeners().Append(new SyntheticPointerReset());

    // The ONE call site that reads AGENTSYNTH_SETTINGS_DIR, so a shipped binary can never
    // be redirected via it (see test-patterns.md's "on-disk path" section for the full seam).
    // Without it, every run still gets a private, fresh settings folder of its own: the suite
    // must never read or write the developer's real settings file (recent projects, the plugin
    // scan list, preferences), and two runs in different worktrees must never share one.
    juce::String settingsDirOverride(
        std::getenv("AGENTSYNTH_SETTINGS_DIR") != nullptr ? std::getenv("AGENTSYNTH_SETTINGS_DIR") : "");
    juce::File ownedSettingsDir;
    if (settingsDirOverride.isEmpty()) {
        ownedSettingsDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getChildFile("agentsynth-tests-settings-" + juce::Uuid().toDashedString());
        ownedSettingsDir.createDirectory();
        settingsDirOverride = ownedSettingsDir.getFullPathName();
    }
    synth::setSettingsDirOverrideForTests(settingsDirOverride);

    // No test may read the machine's own Reduce Motion setting: CI runners and developer Macs differ, so a test that
    // expects motion without pinning it passed locally and failed on CI. Tests that want it on say so.
    synth::ui::setSystemReducedMotionForTest(false);

    // No test may reach the real sound pack host: the default fetcher answers "offline" (tests inject their own).
    synth::soundpacks::setHttpBlockedForTesting(true);

    // Every MainComponent's MidiLearnController gets a temp ControllerProfileStore instead
    // of the developer's real folder -- set once so ~50 MainComponent*Tests.cpp files don't have
    // to know MIDI Remote exists. Nested in this run's own settings folder, so concurrent runs
    // and shards don't race each other's deleteRecursively() -- see test-patterns.md.
    const auto controllerProfilesDir =
        juce::File(settingsDirOverride).getChildFile("agentsynth-tests-controller-profiles");
    controllerProfilesDir.deleteRecursively();
    MainComponent::setControllerProfileTestDirectory(controllerProfilesDir);

    // Every MainComponent builds an AccountService that reads the stored sign-in token at
    // startup. Keep that in memory so the suite never touches the developer's real Keychain item
    // (an unsigned or re-signed Tests binary would otherwise raise the login-keychain password
    // prompt on every run).
    synth::KeychainTokenStore::useInMemoryStoreForProcess(true);

    // No test engine opens the machine's MIDI inputs: virtual sources are visible machine-wide, so under parallel
    // shards a test's engine would receive another process's messages while its own graph changes.
    AudioEngine::setOpenAllMidiInputsForTest(false);

    // No test engine opens the machine's real audio output either: a test that plays with the metronome on would click
    // out loud on a developer Mac, which CI (no device) never showed. Engines get a device type with no devices.
    AudioEngine::setRealAudioDevicesAllowedForTest(false);

    int result = RUN_ALL_TESTS();
    for (const auto& name : MotionSeamLeakCheck::leakers()) {
        std::cerr << "[  LEAKED  ] " << name
                  << " left a motion test seam changed (FadeVisibility/PopupMotion off-screen animation or the "
                     "Animations mode); restore it before the test returns"
                  << std::endl;
        result = 1;
    }
    for (const auto& name : RealAudioDeviceLeakCheck::leakers()) {
        std::cerr << "[  LEAKED  ] " << name
                  << " left the real audio device switch on; turn it back off before the test returns" << std::endl;
        result = 1;
    }
    for (const auto& name : SharedSettingsLeakCheck::leakers()) {
        std::cerr << "[  LEAKED  ] " << name
                  << " left a Mixer section, the bottom dock or the Normalize level changed in the settings file; "
                     "restore it with "
                     "synth::test::PersistedKeysGuard"
                  << std::endl;
        result = 1;
    }
    for (const auto& name : DialogLeakCheck::leakers()) {
        std::cerr << "[  LEAKED  ] " << name
                  << " left a dialog window open: it is deleted after the objects it shows; delete it before they go"
                  << std::endl;
        result = 1;
    }
    for (const auto& name : CallOutLeakCheck::leakers()) {
        std::cerr << "[  LEAKED  ] " << name
                  << " left a call-out box open: it holds the modal state, so every later test's clicks go to it; "
                     "close it before the test returns"
                  << std::endl;
        result = 1;
    }
    if (ownedSettingsDir != juce::File())
        ownedSettingsDir.deleteRecursively();
    return result;
}
