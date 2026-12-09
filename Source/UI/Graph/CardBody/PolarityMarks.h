#pragma once

// PolarityMarks (docs/layout/polarity-mark.md): which of a card's outputs the user has set to swing both ways, and how
// far each one's mark shows. Only a source whose polarity is a switch on the module counts (each Macros controller,
// the LFO's Bipolar); one fixed by its kind (an oscillator) never shows a mark. The mark fades with a flip (an undo
// or redo too) and is there at once when the card is built or not on screen, or under Animations Off.

#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth {

/** Output `channel`'s polarity when the user can switch it (true = bipolar), nothing when it is fixed. */
std::optional<bool> switchablePolarity(const juce::AudioProcessor& module, int channel);

/** What a switchable output's name adds to say its range: ", 0 to 1" or ", bipolar, -1 to +1"; empty when fixed. */
juce::String polarityRangeWords(const juce::AudioProcessor& module, int channel);

/** The switch behind output `channel`'s polarity, or null when it has none. */
juce::AudioParameterBool* polaritySwitch(juce::AudioProcessor& module, int channel);

class PolarityMarks final
    : private juce::AudioProcessorParameter::Listener
    , private juce::AsyncUpdater {
public:
    static constexpr double kMs = 150.0;
    static constexpr double kReducedMs = 80.0;

    /** `card` hosts the marks (its parent decides whether a change can animate); `module` must outlive this. */
    PolarityMarks(juce::Component& card, juce::AudioProcessor& module);
    ~PolarityMarks() override;

    /** 0..1: how much output `channel`'s bipolar mark shows now (0 for a fixed or unipolar output). */
    float mark(int channel) const;
    /** Whether any output can switch polarity (nothing to draw or listen to otherwise). */
    bool any() const noexcept { return !channels_.empty(); }

    /** Every frame of a fade and every landed change: the owner pushes the marks to its controls and repaints. */
    std::function<void()> onMarksChanged;
    /** Once per flip that reached the marks (not per frame): names that say the polarity are rebuilt. */
    std::function<void()> onPolarityChanged;

    /** Stops listening; with `processorAlive` false the switches are already freed and are not touched. */
    void release(bool processorAlive);
    /** Reads the switches now (a pending async update runs at once). */
    void refreshNow();
    bool isFading() const noexcept { return driver_.isRunning(); }
    /** Test seam: advances the running fade to `ms` after it began. */
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    struct Channel {
        int channel = 0;
        juce::AudioParameterBool* param = nullptr;
        bool on = false;
        float from = 0.0f; // the mark when the running fade began
    };

    void parameterValueChanged(int, float) override { triggerAsyncUpdate(); }
    void parameterGestureChanged(int, bool) override {}
    void handleAsyncUpdate() override;
    float shown(const Channel& c) const;
    void land();

    juce::Component& card_;
    juce::VBlankAnimatorUpdater updater_;
    ui::AnimationDriver driver_;
    std::vector<Channel> channels_;
    float e_ = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PolarityMarks)
};

} // namespace synth
