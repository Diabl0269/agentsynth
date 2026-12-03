#pragma once

#include "UI/Layout/UIAnimation.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The thinking indicator of the chat: three LED dots in the accent that pulse one after another while Synthy works. One
// phase (a 1.2 s loop) drives all three, each dot a fixed 0.2 s behind the one before. Under reduced motion or Off the
// dots hold steady and lit. Started and stopped by the owner, which keeps the VBlankAnimatorUpdater alive.
class ThinkingDots : public juce::Component {
public:
    static constexpr int kDots = 3;
    static constexpr double kCycleMs = 1200.0;
    static constexpr double kStaggerMs = 200.0;
    static constexpr int kDotSize = 6;
    static constexpr int kDotGap = 4;
    static constexpr int kPad = 3; // room for the halo
    static constexpr int kWidth = kDots * kDotSize + (kDots - 1) * kDotGap;

    ThinkingDots();
    ~ThinkingDots() override;

    /** The level (0.35 to 1) of dot `index` at loop position `phase` (0 to 1): a rise to 1 at 40% of its own cycle,
     *  then a fall. Pure, so tests read three dots at one instant. */
    static float levelAt(int index, float phase);

    void paint(juce::Graphics& g) override;
    void startPulse(juce::VBlankAnimatorUpdater& updater);
    void stopPulse(juce::VBlankAnimatorUpdater& updater);

    /** True while the loop runs; false when stopped and when held steady under reduced motion. */
    bool isPulsing() const { return updater_ != nullptr; }
    float levelForTesting(int index) const { return levels_[(size_t)index]; }
    /** Moves the loop to `phase` without time passing (a test reads the staggered levels at one instant). */
    void setPhaseForTesting(float phase) { setPhase(phase); }

private:
    void setPhase(float phase);
    void loop();

    synth::ui::AnimationDriver anim_;
    juce::VBlankAnimatorUpdater* updater_ = nullptr;
    std::array<float, kDots> levels_{1.0f, 1.0f, 1.0f};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ThinkingDots)
};

} // namespace synth
