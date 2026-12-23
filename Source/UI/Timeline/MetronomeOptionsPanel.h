#pragma once

#include "Transport/MetronomeOptions.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/**
 * The metronome's options popover: click volume, the click sound, the count-in before a take, an accent on the first
 * beat, click only while recording and a click on every half beat. It grows out of the transport bar's metronome button
 * in a juce::CallOutBox and stays open while the options change; each change is reported at once, so the click answers
 * on the next beat. The options are app settings (not undoable, not in the project).
 * docs/timeline/transport.md#metronome-and-count-in.
 */
class MetronomeOptionsPanel
    : public juce::Component
    , public PopoverContent {
public:
    static constexpr int kWidth = 260;

    /** `countInBars` 0-2 (Off, 1 bar, 2 bars). */
    MetronomeOptionsPanel(const MetronomeOptions& initial, int countInBars);
    ~MetronomeOptionsPanel() override;

    /** Fired with the options as shown after any control changes. */
    std::function<void(const MetronomeOptions&)> onChange;
    /** Fired with the bars (0-2) when the count-in choice changes. */
    std::function<void(int)> onCountInChange;
    /** Shows a count-in changed elsewhere; fires nothing. */
    void setCountInBars(int bars);

    const MetronomeOptions& getOptions() const noexcept { return options_; }
    bool growsFromOpener() const override { return true; }

    juce::Slider& getVolumeSlider() noexcept { return *volume_; }
    CardSegmentedSwitch& getSoundSwitch() noexcept { return sound_; }
    CardSegmentedSwitch& getCountInSwitch() noexcept { return countIn_; }
    juce::ToggleButton& getAccentToggle() noexcept { return accent_; }
    juce::ToggleButton& getOnlyRecordingToggle() noexcept { return onlyRecording_; }
    juce::ToggleButton& getHalfBeatToggle() noexcept { return halfBeat_; }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void lookAndFeelChanged() override;
    void visibilityChanged() override;

private:
    void applyColours();
    void changed();
    void addToggle(juce::ToggleButton& toggle, const char* id, const char* tip, bool on);

    MetronomeOptions options_;
    juce::Label title_{"title", "Metronome"};
    juce::Label volumeLabel_{"volumeLabel", "Click volume"};
    juce::Label volumeValue_{"volumeValue"};
    juce::Label soundLabel_{"soundLabel", "Sound"};
    juce::Label countInLabel_{"countInLabel", "Count-in"};
    std::unique_ptr<juce::Slider> volume_; // a FineDragSlider, made in the constructor
    CardSegmentedSwitch sound_;
    CardSegmentedSwitch countIn_;
    juce::ToggleButton accent_{"Accent first beat"};
    juce::ToggleButton onlyRecording_{"Only while recording"};
    juce::ToggleButton halfBeat_{"Click every half beat"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MetronomeOptionsPanel)
};

} // namespace synth::ui
