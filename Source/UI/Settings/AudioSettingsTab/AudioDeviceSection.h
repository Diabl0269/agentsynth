#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Settings/AudioSettingsTab/AudioAdvancedToggle.h"
#include "UI/Settings/AudioSettingsTab/AudioSettingsSection.h"
#include "UI/Settings/AudioSettingsTab/AudioSettingsSource.h"
#include <functional>
#include <juce_audio_utils/juce_audio_utils.h>
#include <memory>

// The Device section: the output device (with a Test button) and, where inputs and outputs are separate, the input
// device, all from the juce::AudioDeviceManager. A collapsed Advanced row holds the device type (where there is more
// than one), the sample rate, the buffer size, the interface's control panel and Render cores (how many CPU cores play
// the tracks). A Bluetooth output gets a one-line note, and a Bluetooth input a warning with a button that switches to
// a wired microphone; all three fade in and out. A pick in the Input box is remembered as the user's own. The header
// summary reads "48000 Hz . 256 samples (5.3 ms) . CoreAudio".
class AudioDeviceSection : public AudioSettingsSection {
public:
    AudioDeviceSection(juce::AudioDeviceManager& deviceManager, AudioSettingsSource& source);

    int preferredHeight(int width) const override;
    juce::String summary() const override;
    void refresh() override;
    void resized() override;
    void lookAndFeelChanged() override;

    /** Opens or closes the Advanced rows (they fade and the section's height follows); false lands at once. */
    void setAdvancedOpen(bool open, bool animate = true);
    bool isAdvancedOpen() const noexcept { return advancedToggle_.isOpen(); }
    /** Called after the user opens or closes Advanced, so the owner can remember it. */
    std::function<void(bool open)> onAdvancedToggled;
    /** Called whenever preferredHeight changes without a refresh (the Advanced fade); the owner re-lays out. */
    std::function<void()> onLayoutChanged;
    /** Whether the named device is a Bluetooth or built-in one; the source's answers, which a test may replace. */
    std::function<bool(const juce::String& deviceName)> isBluetooth, isBuiltIn;

    /** Called with the picked device's name and JUCE's error when it will not open; unset, an alert shows them. */
    std::function<void(const juce::String& deviceName, const juce::String& error)> onOpenFailed;

    juce::ComboBox& getOutputBoxForTest() { return output_; }
    juce::ComboBox& getSampleRateBoxForTest() { return rate_; }
    juce::TextButton& getTestButtonForTest() { return test_; }
    juce::ComboBox& getInputBoxForTest() { return input_; }
    juce::ComboBox& getBufferBoxForTest() { return buffer_; }
    juce::ComboBox& getTypeBoxForTest() { return type_; }
    juce::ComboBox& getRenderCoresBoxForTest() { return cores_; }
    AudioAdvancedToggle& getAdvancedToggleForTest() { return advancedToggle_; }
    juce::Label& getBluetoothNoteForTest() { return bluetoothNote_; }
    juce::Label& getMicWarningForTest() { return micWarning_; }
    juce::TextButton& getUseWiredMicButtonForTest() { return useWiredMic_; }
    float micWarningProgressForTest() const { return micWarningFade_.progress(); }
    juce::Label& getAdvancedHintForTest() { return advancedHint_; }
    float advancedProgressForTest() const { return advancedFade_.progress(); }

private:
    void populate();
    void populateRenderCores();
    void applyDeviceChoice(bool isInput);
    juce::String openPicked(juce::AudioDeviceManager::AudioDeviceSetup setup,
                            const synth::AudioInputLayoutStore::DeviceSettings& remembered, bool isInput);
    void updateNotes(const juce::AudioDeviceManager::AudioDeviceSetup& setup, bool separate);
    int noteHeight(const juce::Label& note, const synth::ui::FadeVisibility& fade, int width) const;
    int micButtonHeight() const;
    synth::audio::Transports transports() const;
    void useWiredMicrophone();
    int advancedRows() const;

    juce::AudioDeviceManager& deviceManager_;
    AudioSettingsSource& source_;
    juce::Label typeLabel_{{}, "Audio device type"}, outputLabel_, inputLabel_{{}, "Input"},
        rateLabel_{{}, "Sample rate"}, bufferLabel_{{}, "Buffer size"}, coresLabel_{{}, "Render cores"};
    juce::ComboBox type_, output_, input_, rate_, buffer_, cores_;
    juce::TextButton test_{"Test"};
    juce::TextButton controlPanel_{"Control panel"};
    juce::Label bluetoothNote_, micWarning_;
    juce::TextButton useWiredMic_{"Use built-in microphone"};
    synth::ui::FadeVisibility bluetoothNoteFade_{&bluetoothNote_};
    synth::ui::FadeVisibility micWarningFade_{&micWarning_};
    synth::ui::FadeVisibility useWiredMicFade_{&useWiredMic_};
    juce::Label advancedHint_; // under Advanced while no device is open, so the open row is never empty
    AudioAdvancedToggle advancedToggle_;
    juce::Component advanced_; // holds the device type, sample rate, buffer size and control panel
    synth::ui::FadeVisibility advancedFade_{&advanced_};
    bool populating_ = false;
};
