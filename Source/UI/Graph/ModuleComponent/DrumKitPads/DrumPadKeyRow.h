#pragma once

// The Drum Kit card's "Follow song key" row above the pads: the switch (the kit's followSongKey parameter) and the name
// of the key it follows, which glows once when the key changes. docs/modules/drum-kit.md#following-the-song-key.

#include "Modules/DrumKit/DrumKitModule.h"
#include "Music/MusicalScale.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth::ui {

class DrumPadKeyRow : public juce::Component {
public:
    static constexpr int kHeight = 22;
    static constexpr double kGlowMs = 300.0;

    /** The kit must outlive this. */
    explicit DrumPadKeyRow(DrumKitModule& kit);

    /** Shows the song key (or "No key", or "Off" with the switch off); cheap when nothing changed. */
    void refresh(const std::optional<synth::MusicalScale>& songKey);
    /** The kit is already freed: gives up the switch's attachment without touching its parameter. */
    void releaseBindings() { (void)attachment_.release(); }

    juce::ToggleButton& toggle() noexcept { return toggle_; }
    juce::Label& keyLabel() noexcept { return key_; }
    bool isGlowing() const noexcept { return glow_ > 0.0f; }

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    void lookAndFeelChanged() override;

private:
    void startGlow();

    DrumKitModule& kit_;
    juce::ToggleButton toggle_{"Follow song key"};
    juce::Label key_;
    std::unique_ptr<juce::ButtonParameterAttachment> attachment_;
    bool seeded_ = false;
    float glow_ = 0.0f;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver glowDriver_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumPadKeyRow)
};

} // namespace synth::ui
