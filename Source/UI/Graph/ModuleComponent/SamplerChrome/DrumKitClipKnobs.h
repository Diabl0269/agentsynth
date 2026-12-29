#pragma once

// The Drum Kit card's top block: Density and Variation of every clip that plays the kit, one line under them saying so.
// With no track playing the kit the knobs are dimmed (they still turn) and the line says why.
// docs/modules/drum-kit.md#the-card.

#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/ModuleComponent/CardKnobSlider.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentChrome.h"
#include "UI/Layout/UIAnimation.h"
#include <array>
#include <memory>

namespace synth::ui {

class DrumKitClipKnobs {
public:
    static constexpr const char* kPlaysLine = "For all clips that play this kit";
    static constexpr const char* kNoTrackLine = "No track plays this kit yet";
    static constexpr float kDimmedAlpha = 0.45f;

    /** The height of the block and the gap under it. */
    static int height();

    /** Adds its components to the card; the kit must outlive this unless releaseBindings() is called. */
    DrumKitClipKnobs(const InstrumentChrome::Host& host, DrumKitModule& kit);
    ~DrumKitClipKnobs();

    /** Places the block from `y`; returns the y below it. */
    int layout(int y, int contentX, int contentW, bool apply);
    /** Asks again whether a track plays the kit; the knobs fade to the answer. */
    void refresh();
    /** The kit is already freed: gives up the attachments without touching its parameters. */
    void releaseBindings();

    CardKnobSlider& density() noexcept { return knobs_[0]; }
    CardKnobSlider& variation() noexcept { return knobs_[1]; }
    juce::Label& line() noexcept { return line_; }
    AnimationDriver& dimDriverForTest() noexcept { return dimDriver_; }

private:
    void dimTo(float target);

    std::function<bool()> clipsPlay_;
    std::function<void(juce::Component&, juce::RangedAudioParameter*)> rebindLearnable_;
    std::array<juce::RangedAudioParameter*, 2> params_{};
    std::array<CardKnobSlider, 2> knobs_;
    std::array<juce::Label, 2> captions_;
    juce::Label line_;
    std::array<std::unique_ptr<juce::SliderParameterAttachment>, 2> attachments_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver dimDriver_;
    float dimTarget_ = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumKitClipKnobs)
};

} // namespace synth::ui
