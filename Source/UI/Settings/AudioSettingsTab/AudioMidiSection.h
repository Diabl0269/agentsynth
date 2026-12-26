#pragma once

#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Settings/AudioSettingsTab/AudioSettingsSection.h"
#include "UI/Settings/AudioSettingsTab/AudioSettingsSource.h"
#include <memory>
#include <vector>

// The MIDI section: one switch per MIDI input (on = it plays the patch), the MIDI output choice, a "Send clock" switch
// with a clock offset field per MIDI output (the project's tempo, Play and Stop reach that hardware), and the caption
// naming the controllers that have a MIDI Remote profile and are opened whether or not they are on.
class AudioMidiSection : public AudioSettingsSection {
public:
    AudioMidiSection(AudioSettingsSource& source, const juce::StringArray& profiledControllers);

    int preferredHeight(int width) const override;
    juce::String summary() const override;
    void refresh() override;
    void resized() override;
    void lookAndFeelChanged() override;

    /** Empty when there is no caption. */
    juce::String getCaptionText() const { return caption_.isVisible() ? caption_.getText() : juce::String(); }
    int getNumInputSwitchesForTest() const { return (int)switches_.size(); }
    juce::ToggleButton& getInputSwitchForTest(int index) { return *switches_[(size_t)index]; }
    int getNumClockSwitchesForTest() const { return (int)clockRows_.size(); }
    juce::ToggleButton& getClockSwitchForTest(int index) { return clockRows_[(size_t)index]->toggle; }
    synth::ui::CardStepper& getClockOffsetForTest(int index) { return clockRows_[(size_t)index]->offset; }

private:
    // One MIDI output's clock: the "Send clock" switch and how many ms later (or, negative, earlier) it is sent.
    struct ClockRow {
        explicit ClockRow(const juce::String& device)
            : toggle("Send clock to " + device)
            , offset("Clock offset for " + device) {}
        juce::ToggleButton toggle;
        synth::ui::CardStepper offset;
    };

    void refreshClockRows();
    int captionHeight(int width) const;
    void refreshInputSwitches();

    AudioSettingsSource& source_;
    std::vector<std::unique_ptr<juce::ToggleButton>> switches_;
    juce::StringArray inputIds_; // what the input switches were built from
    std::vector<std::unique_ptr<ClockRow>> clockRows_;
    juce::StringArray clockIds_; // what the clock rows were built from
    std::vector<AudioMidiDevice> outputs_;
    juce::Label inputsNone_;
    juce::Label outputLabel_{{}, "MIDI output"};
    juce::ComboBox output_;
    juce::Label caption_;
};
