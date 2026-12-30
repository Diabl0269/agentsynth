#pragma once

// HarmonicBars.h -- a wave's first 32 harmonics as bars: how strong each is, or where in its cycle it starts. Drag over
// the bars, or choose one with left and right and move it with up and down.
#include "Modules/WavetableOscillatorModule/DrawnTable.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class HarmonicBars final
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    HarmonicBars();
    ~HarmonicBars() override;

    /** The bars glide to them, or are there at once while a drag moves them. */
    void setHarmonics(std::vector<wavetable::Harmonic> harmonics);
    void setShowsPhase(bool phase);

    /** A drag or a key press is about to change bars. */
    std::function<void()> onGestureStart;
    std::function<void(int index, wavetable::Harmonic)> onChange;
    /** The drag is over; a key press ends at once. */
    std::function<void()> onGestureEnd;

    int getChosen() const noexcept { return chosen_; }
    juce::String getAccessibilityValueText() const;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    juce::Rectangle<float> plot() const;
    /** A bar's height, 0 to 1 for a level (its square root, so quiet harmonics show) and -1 to 1 for a phase. */
    float shown(const wavetable::Harmonic& harmonic) const;
    wavetable::Harmonic withShown(wavetable::Harmonic harmonic, float height) const;
    int barAt(float x) const;
    void dragTo(juce::Point<float> at);
    void change(int index, float height);
    void aim();
    void choose(int index);

    std::vector<wavetable::Harmonic> harmonics_;
    std::vector<float> drawn_, from_;
    bool phase_ = false, dragging_ = false;
    int chosen_ = 0;
    std::optional<juce::Point<float>> last_;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver glide_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HarmonicBars)
};

} // namespace synth::ui
