#pragma once

// SliderValueGlide.h -- the glide of one RestoreGlidingSlider's drawn value, and the bracket that starts it on every
// slider a restore moved (AppUndoManager opens one around each restore). Message thread only.

#include "UI/Layout/KeyGlide/KeyedPointTween.h"
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace synth::ui {

class SliderValueGlide : private juce::Timer {
public:
    explicit SliderValueGlide(juce::Slider& slider);
    ~SliderValueGlide() override;

    void setKey(const juce::String& key) { key_ = key; }
    /** Called with the value drawn on every frame, and with the final one at the end: for a readout outside the slider.
     */
    std::function<void(double value)> onDrawnValue;
    /** For a slider that is only polled, or told of a change later: re-reads its value from the model. Run inside the
     *  restore, before the bracket looks at where the slider ends up. */
    std::function<void()> refreshFromModel;

    /** True from the moment a restore moved the value until it is drawn at rest, or the value changes again. */
    bool isActive() const;
    double drawnProportion() const;
    /** Below 1 only during the Reduce Motion fade. */
    float alpha() const;
    /** Draws the slider at its own value at once. */
    void land();

    /** Every glide made from now on runs off screen, also in a slider a restore builds. */
    static void forceAllForTest(bool force);
    void forceAnimateForTest(bool force);
    /** Draws the slider travelling from `proportion` of its travel to its value, the value box saying the new value
     *  at once: a control that took another's place (a knob swapped for the length knob on a Sync flip). */
    void glideFrom(double proportion);
    void stepForTest(double ms);

private:
    friend class SliderGlideBracket;
    void hold(double from);
    void release();
    void start();
    void timerCallback() override;
    bool isHiddenByAncestor() const;
    void frame();
    KeyedPointTween& tween();

    juce::Slider& slider_;
    juce::String key_;
    const std::uint64_t id_;
    std::optional<double> held_; // drawn here until the glide may start
    double resting_ = 0.0;
    int waited_ = 0;
    bool forced_ = false;
    bool pointerOnly_ = false;               // glideFrom(): the value box is not counted along
    std::unique_ptr<KeyedPointTween> tween_; // made on the first glide: most sliders never need one
};

/** Remembers where every gliding slider is drawn when it is made; hold() and release() then glide the ones that moved.
 */
class SliderGlideBracket {
public:
    SliderGlideBracket();
    /** The document is restored: every slider that moved is drawn at its old place. Before pictures of cards are taken.
     */
    void hold();
    /** Starts the glides. After the cards' own motion was armed. */
    void release();

private:
    static void refreshPolledSliders();
    struct Drawn {
        juce::String key;
        double proportion = 0.0;
    };
    std::map<std::uint64_t, Drawn> byId_;
    std::map<juce::String, double> byKey_;
    std::vector<std::uint64_t> held_;
};

} // namespace synth::ui
