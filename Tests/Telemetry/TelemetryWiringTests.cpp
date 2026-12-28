#include "../App/MainComponent/MainComponentTestFixture.h"
#include "../TestSettingsHelpers.h"
#include "../TestWait.h"
#include "../UniqueTempDir.h"
#include "AudioEngine/AudioEngine.h"
#include "ShortcutManager/AppCommands.h"
#include "Telemetry/TelemetryService.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UsageStatsSendingGuard.h"

// Topic: MainComponent's usage statistics wiring: nothing is recorded or written while the setting is off, the
// setting switches recording on and off live, and each user action reaches its counter once.

namespace {
using synth::telemetry::Feature;

class TelemetryWiringTest : public MainComponentTest {
protected:
    void SetUp() override {
        MainComponentTest::SetUp();
        keyGuard =
            std::make_unique<synth::test::PersistedKeysGuard>(juce::StringArray{synth::kShareUsageStatsSettingKey});
        cleanFiles();
        setShareSetting(false);
    }
    void TearDown() override {
        keyGuard.reset();
        cleanFiles();
        MainComponentTest::TearDown();
    }

    static void cleanFiles() {
        synth::telemetry::TelemetryIdStore().erase();
        synth::telemetry::TelemetryRecorder::defaultQueueFile().deleteFile();
    }

    static void setShareSetting(bool on) {
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::userSettingsOptions());
        props.getUserSettings()->setValue(synth::kShareUsageStatsSettingKey, on);
        props.getUserSettings()->saveIfNeeded();
    }

    static int featureCount(synth::telemetry::TelemetryService& service, Feature feature) {
        const auto& today = service.getRecorder().getToday();
        return today ? today->features[static_cast<size_t>(feature)] : 0;
    }

    static int moduleCount(synth::telemetry::TelemetryService& service, const char* name) {
        const auto& today = service.getRecorder().getToday();
        return today ? today->modules[static_cast<size_t>(synth::telemetry::moduleIndexForFactoryName(name))] : 0;
    }

    std::unique_ptr<synth::test::PersistedKeysGuard> keyGuard;
    synth::test::UsageStatsSendingGuard releaseBuild;
};
} // namespace

TEST_F(TelemetryWiringTest, OffByDefaultRecordsNothingAndLeavesNoFiles) {
    MainComponent mc(std::make_unique<MockProvider>());
    auto* service = mc.getTelemetryServiceForTest();
    ASSERT_NE(service, nullptr);
    EXPECT_FALSE(service->getRecorder().isEnabled());

    mc.getGraphEditor().addModuleAtCanvasPosition("Oscillator", {100, 100}, {});
    EXPECT_FALSE(service->getRecorder().getToday().has_value());
    EXPECT_TRUE(synth::telemetry::TelemetryIdStore().load().isEmpty());
    EXPECT_FALSE(synth::telemetry::TelemetryRecorder::defaultQueueFile().existsAsFile());
}

TEST_F(TelemetryWiringTest, LaunchingWithTheSettingOffRemovesALeftoverId) {
    synth::telemetry::TelemetryIdStore().create();
    MainComponent mc(std::make_unique<MockProvider>());
    EXPECT_TRUE(synth::telemetry::TelemetryIdStore().load().isEmpty());
}

TEST_F(TelemetryWiringTest, LaunchingOptedInCountsTheSessionAndUsesOneId) {
    setShareSetting(true);
    MainComponent mc(std::make_unique<MockProvider>());
    auto* service = mc.getTelemetryServiceForTest();
    ASSERT_NE(service, nullptr);
    ASSERT_TRUE(service->getRecorder().isEnabled());
    EXPECT_EQ(service->getRecorder().getToday()->sessions, 1);
    EXPECT_EQ(service->getRecorder().getTelemetryId(), synth::telemetry::TelemetryIdStore().load());
}

TEST_F(TelemetryWiringTest, AddingAModuleCountsItsTypeOnce) {
    setShareSetting(true);
    MainComponent mc(std::make_unique<MockProvider>());
    auto* service = mc.getTelemetryServiceForTest();
    mc.getGraphEditor().addModuleAtCanvasPosition("Oscillator", {100, 100}, {});
    mc.getGraphEditor().addModuleAtCanvasPosition("Amp Env", {300, 100}, {});
    EXPECT_EQ(moduleCount(*service, "Oscillator"), 1);
    EXPECT_EQ(moduleCount(*service, "Amp Env"), 1);
}

TEST_F(TelemetryWiringTest, AGraphLoadedFromAProjectCountsNoModules) {
    setShareSetting(true);
    MainComponent mc(std::make_unique<MockProvider>());
    auto* service = mc.getTelemetryServiceForTest();
    const auto dir = synth::test::uniqueTempPath("telemetry-wiring", ".agsproj");
    ASSERT_TRUE(mc.saveProjectForTest(dir));
    EXPECT_EQ(featureCount(*service, Feature::PresetSaved), 1);
    ASSERT_TRUE(mc.openProjectForTest(dir));
    EXPECT_EQ(featureCount(*service, Feature::ProjectOpened), 1);
    int modules = 0;
    for (int count : service->getRecorder().getToday()->modules)
        modules += count;
    EXPECT_EQ(modules, 0) << "loading a project builds modules without a user adding them";
    dir.deleteRecursively();
}

TEST_F(TelemetryWiringTest, ExportingAPatchCountsASave) {
    setShareSetting(true);
    MainComponent mc(std::make_unique<MockProvider>());
    auto* service = mc.getTelemetryServiceForTest();
    const auto file = synth::test::uniqueTempPath("telemetry-patch", ".json");
    mc.exportPatchOnlyForTest(file);
    EXPECT_EQ(featureCount(*service, Feature::PresetSaved), 1);
    file.deleteFile();
}

TEST_F(TelemetryWiringTest, StartingTheTransportCountsTimelineUseOnlyWhenItActuallyStarts) {
    setShareSetting(true);
    MainComponent mc(std::make_unique<MockProvider>());
    mc.getAudioEngine().suspendDeviceCallback();
    auto* service = mc.getTelemetryServiceForTest();
    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::transportPlay, false));
    EXPECT_EQ(featureCount(*service, Feature::TimelineUsed), 1);
}

TEST_F(TelemetryWiringTest, ThePlayStopButtonCountsTimelineUseWhenItStartsTheTransport) {
    setShareSetting(true);
    MainComponent mc(std::make_unique<MockProvider>());
    mc.getAudioEngine().suspendDeviceCallback();
    auto* service = mc.getTelemetryServiceForTest();
    // Space runs togglePlayback, which clicks the transport bar's Play / Stop button; triggerClick() posts the
    // click, so pump the message loop before reading the counter.
    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::togglePlayback, false));
    synth::test::waitUntil([&] { return (featureCount(*service, Feature::TimelineUsed)) == (1); });
    EXPECT_EQ(featureCount(*service, Feature::TimelineUsed), 1);
}

TEST_F(TelemetryWiringTest, TheSettingSwitchesRecordingOnAndOffWhileRunning) {
    MainComponent mc(std::make_unique<MockProvider>());
    auto* service = mc.getTelemetryServiceForTest();
    ASSERT_FALSE(service->getRecorder().isEnabled());

    auto& settings = *mc.getAppPropertiesForTest().getUserSettings();
    synth::telemetry::TelemetryIdStore().create(); // what the Preferences toggle does first
    settings.setValue(synth::kShareUsageStatsSettingKey, true);
    synth::test::waitUntil([&] { return service->getRecorder().isEnabled(); });
    ASSERT_TRUE(service->getRecorder().isEnabled());
    mc.getGraphEditor().addModuleAtCanvasPosition("Oscillator", {100, 100}, {});
    EXPECT_EQ(moduleCount(*service, "Oscillator"), 1);

    settings.setValue(synth::kShareUsageStatsSettingKey, false);
    synth::test::waitUntil([&] { return !service->getRecorder().isEnabled(); });
    EXPECT_FALSE(service->getRecorder().isEnabled());
    EXPECT_FALSE(service->getRecorder().getToday().has_value());
    EXPECT_TRUE(synth::telemetry::TelemetryIdStore().load().isEmpty());
}

// A build made from source (the default): no service, and the id and queue of the installed release stay as they are.
namespace {
class TelemetryNonReleaseBuildTest : public TelemetryWiringTest {
protected:
    static juce::File idFile() { return synth::telemetry::TelemetryIdStore().getFile(); }
    static juce::File queueFile() { return synth::telemetry::TelemetryRecorder::defaultQueueFile(); }

    static void seedReleaseFiles() {
        synth::telemetry::TelemetryIdStore().create();
        ASSERT_TRUE(queueFile().replaceWithText("left by the installed release"));
    }

    synth::test::UsageStatsSendingGuard sourceBuild{false};
};
} // namespace

TEST_F(TelemetryNonReleaseBuildTest, LaunchingMakesNoServiceAndLeavesTheReleaseFilesAlone) {
    // Off is the case that matters most: a service started with the setting off would delete both files.
    for (const bool shared : {false, true}) {
        setShareSetting(shared);
        seedReleaseFiles();
        const auto id = idFile().loadFileAsString();
        {
            MainComponent mc(std::make_unique<MockProvider>());
            EXPECT_EQ(mc.getTelemetryServiceForTest(), nullptr);
            mc.getGraphEditor().addModuleAtCanvasPosition("Oscillator", {100, 100}, {});
        }
        EXPECT_EQ(idFile().loadFileAsString(), id) << "setting on: " << shared;
        EXPECT_EQ(queueFile().loadFileAsString(), "left by the installed release") << "setting on: " << shared;
    }
}

TEST_F(TelemetryNonReleaseBuildTest, TurningSharingOnKeepsTheExistingFilesAndOffStillDeletesThem) {
    seedReleaseFiles();
    const auto id = idFile().loadFileAsString();
    MainComponent mc(std::make_unique<MockProvider>());
    auto& settings = *mc.getAppPropertiesForTest().getUserSettings();

    synth::telemetry::applyShareUsageStatsChoice(settings, true); // the Preferences toggle
    mc.applyTelemetryPreference();
    EXPECT_EQ(mc.getTelemetryServiceForTest(), nullptr);
    EXPECT_EQ(idFile().loadFileAsString(), id);
    EXPECT_EQ(queueFile().loadFileAsString(), "left by the installed release");

    // Opting out is a promise about the shared files, whichever build the person does it in.
    synth::telemetry::applyShareUsageStatsChoice(settings, false);
    EXPECT_FALSE(idFile().existsAsFile());
    EXPECT_FALSE(queueFile().existsAsFile());
}
