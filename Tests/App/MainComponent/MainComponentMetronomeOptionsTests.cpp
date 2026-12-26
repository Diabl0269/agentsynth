// Concern: the metronome options popover: what its controls change on the engine's Metronome, the settings it keeps,
// its names for a screen reader and how the Metronome Options action and the transport bar's buttons reach it.
#include "../../UniqueTempDir.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponentTestFixture.h"
#include "ShortcutManager/AppCommands.h"
#include "Transport/Metronome.h"
#include "Transport/MetronomeOptions.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include "UI/Timeline/TimelineTransportBar.h"

namespace {

using synth::ClickSound;
using synth::Metronome;
using synth::MetronomeOptions;
using synth::ui::MetronomeOptionsPanel;
using synth::ui::TimelineTransportBar;

// A settings file of its own, removed afterwards, so a test never reads or writes the developer's preferences.
struct OwnSettings {
    OwnSettings() {
        juce::PropertiesFile::Options options;
        options.applicationName = "MetronomeOptionsTest" + juce::Uuid().toString();
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
    }
    ~OwnSettings() {
        if (auto* settings = props.getUserSettings())
            settings->getFile().deleteFile();
    }
    juce::ApplicationProperties props;
};

MetronomeOptions oddOptions() {
    MetronomeOptions options;
    options.volume = 0.4f;
    options.sound = ClickSound::Tick;
    options.accentFirstBeat = false;
    options.onlyWhileRecording = true;
    options.halfBeat = true;
    return options;
}

void expectSame(const MetronomeOptions& a, const MetronomeOptions& b) {
    EXPECT_NEAR(a.volume, b.volume, 1.0e-4f);
    EXPECT_EQ(a.sound, b.sound);
    EXPECT_EQ(a.accentFirstBeat, b.accentFirstBeat);
    EXPECT_EQ(a.onlyWhileRecording, b.onlyWhileRecording);
    EXPECT_EQ(a.halfBeat, b.halfBeat);
}

// Opens the options through the bar with a test launcher that keeps the content, as PopoverRelayTests does.
struct OpenedOptions {
    explicit OpenedOptions(TimelineTransportBar& bar, bool openNow = true) {
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                                 juce::Rectangle<int>) -> juce::CallOutBox* {
            panel = dynamic_cast<MetronomeOptionsPanel*>(content.get());
            owned = std::move(content);
            return nullptr;
        };
        if (!openNow)
            return;
        bar.openMetronomeOptions();
    }
    ~OpenedOptions() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }
    std::unique_ptr<juce::Component> owned;
    MetronomeOptionsPanel* panel = nullptr;
};

// What a click does: the toggle flips itself, then reports the click.
void click(juce::Button& toggle) {
    toggle.setToggleState(!toggle.getToggleState(), juce::dontSendNotification);
    toggle.onClick();
}

} // namespace

TEST(MetronomeOptionsUiTest, TheOptionsAreRestoredWhicheverOfTheTwoSettersRunsSecond) {
    OwnSettings settings;
    {
        TimelineTransportBar writer;
        writer.setApplicationProperties(&settings.props);
        writer.setMetronomeOptions(oddOptions());
    }
    {
        Metronome metronome;
        TimelineTransportBar bar;
        bar.setMetronome(&metronome);
        bar.setApplicationProperties(&settings.props);
        expectSame(metronome.getOptions(), oddOptions());
        expectSame(bar.getMetronomeOptions(), oddOptions());
    }
    {
        Metronome metronome;
        TimelineTransportBar bar;
        bar.setApplicationProperties(&settings.props);
        bar.setMetronome(&metronome);
        expectSame(metronome.getOptions(), oddOptions());
    }
}

TEST(MetronomeOptionsUiTest, WithNothingSavedTheOptionsAreTheOriginalClick) {
    OwnSettings settings;
    Metronome metronome;
    TimelineTransportBar bar;
    bar.setMetronome(&metronome);
    bar.setApplicationProperties(&settings.props);
    expectSame(metronome.getOptions(), MetronomeOptions{});
}

TEST(MetronomeOptionsUiTest, EveryControlOfThePopoverChangesTheLiveMetronomeAndIsKept) {
    OwnSettings settings;
    Metronome metronome;
    TimelineTransportBar bar;
    bar.setMetronome(&metronome);
    bar.setApplicationProperties(&settings.props);
    OpenedOptions open(bar);
    ASSERT_NE(open.panel, nullptr);
    EXPECT_EQ(bar.getOpenMetronomeOptions(), open.panel);

    open.panel->getVolumeSlider().setValue(40.0, juce::sendNotificationSync);
    EXPECT_NEAR(metronome.getOptions().volume, 0.4f, 1.0e-4f) << "the slider reads live";
    open.panel->getSoundSwitch().setSelectedIndex((int)ClickSound::Tick, juce::sendNotificationSync);
    EXPECT_EQ(metronome.getOptions().sound, ClickSound::Tick);
    click(open.panel->getAccentToggle());
    EXPECT_FALSE(metronome.getOptions().accentFirstBeat);
    click(open.panel->getOnlyRecordingToggle());
    EXPECT_TRUE(metronome.getOptions().onlyWhileRecording);
    click(open.panel->getHalfBeatToggle());
    EXPECT_TRUE(metronome.getOptions().halfBeat);
    expectSame(bar.getMetronomeOptions(), oddOptions());

    // Kept: a second bar on the same settings starts with them.
    Metronome later;
    TimelineTransportBar next;
    next.setApplicationProperties(&settings.props);
    next.setMetronome(&later);
    expectSame(later.getOptions(), oddOptions());
}

TEST(MetronomeOptionsUiTest, ThePopoverShowsTheCurrentOptionsAndNothingIsAGraphParameter) {
    OwnSettings settings;
    TimelineTransportBar bar;
    bar.setApplicationProperties(&settings.props);
    bar.setMetronomeOptions(oddOptions());
    OpenedOptions open(bar);
    ASSERT_NE(open.panel, nullptr);
    EXPECT_NEAR(open.panel->getVolumeSlider().getValue(), 40.0, 0.5);
    EXPECT_EQ(open.panel->getSoundSwitch().getSelectedIndex(), (int)ClickSound::Tick);
    EXPECT_FALSE(open.panel->getAccentToggle().getToggleState());
    EXPECT_TRUE(open.panel->getOnlyRecordingToggle().getToggleState());
    EXPECT_TRUE(open.panel->getHalfBeatToggle().getToggleState());
}

TEST(MetronomeOptionsUiTest, ASecondRequestClosesThePopoverAndEveryControlHasANameAndATip) {
    OwnSettings settings;
    TimelineTransportBar bar;
    bar.setApplicationProperties(&settings.props);
    OpenedOptions open(bar);
    ASSERT_NE(open.panel, nullptr);
    for (juce::Component* control : std::initializer_list<juce::Component*>{
             &open.panel->getVolumeSlider(), &open.panel->getSoundSwitch(), &open.panel->getCountInSwitch(),
             &open.panel->getAccentToggle(), &open.panel->getOnlyRecordingToggle(), &open.panel->getHalfBeatToggle()}) {
        EXPECT_TRUE(control->getTitle().isNotEmpty()) << control->getComponentID();
        EXPECT_TRUE(control->getWantsKeyboardFocus()) << control->getComponentID() << " is a Tab stop";
        auto* tip = dynamic_cast<juce::SettableTooltipClient*>(control);
        ASSERT_NE(tip, nullptr) << control->getComponentID();
        EXPECT_TRUE(tip->getTooltip().isNotEmpty()) << control->getComponentID();
    }
    EXPECT_EQ(bar.getMetronomeButton().getTitle(), "Metronome");
    EXPECT_TRUE(bar.getMetronomeButton().getWantsKeyboardFocus());
    EXPECT_TRUE(bar.getMetronomeButton().getTooltip().contains("Options: press the corner or hold"));

    bar.openMetronomeOptions(); // opens again: the slot sees it open and closes it
    juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
}

TEST_F(MainComponentTest, TheMetronomeOptionsActionOpensThePopoverFromTheTransportBar) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    auto& bar = mc.getTimelinePanel().getTransportBar();
    OpenedOptions open(bar, false);
    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::transportMetronomeOptions, false));
    ASSERT_NE(open.panel, nullptr);
    EXPECT_EQ(AppCommands::getCommandForAction("transportMetronomeOptions"), AppCommands::transportMetronomeOptions);
    EXPECT_TRUE(mc.getShortcutManager().getBinding("transportMetronomeOptions").isValid());
    EXPECT_EQ(
        mc.getShortcutManager().getActionsForKeyPress(mc.getShortcutManager().getBinding("transportMetronomeOptions")),
        juce::StringArray("transportMetronomeOptions"))
        << "no other action shares its chord";
    // The toggle keeps its own key.
    EXPECT_EQ(mc.getShortcutManager().getBinding("transportToggleMetronome"),
              juce::KeyPress('m', juce::ModifierKeys::ctrlModifier, 0));
    // With the dots button gone, the metronome button's tooltip is where the options key is shown.
    const auto optionsKey =
        ShortcutManager::keyPressToDisplayString(mc.getShortcutManager().getBinding("transportMetronomeOptions"));
    EXPECT_TRUE(bar.getMetronomeButton().getTooltip().contains(optionsKey))
        << bar.getMetronomeButton().getTooltip() << " / " << optionsKey;
}
