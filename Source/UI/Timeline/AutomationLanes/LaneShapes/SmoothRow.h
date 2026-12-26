#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

// The "Smooth" row: its name, a 0 to 100% bar and the percent. The Draw shape list shows it for Noise, an LFO row's
// Shape menu for Sample & Hold. Left/Right step it (with Shift, by one percent); Up/Down are left to the list or menu
// that hosts it. Values are 0 to 1. Message thread only.
class SmoothRow : public juce::Component {
public:
    static constexpr int kHeight = 26;

    explicit SmoothRow(double value);
    ~SmoothRow() override;

    std::function<void(double)> onChange;
    std::function<void()> onDragStart;
    std::function<void()> onDragEnd;
    std::function<void()> onFocus; ///< the bar took the keyboard

    juce::Slider& getSlider() noexcept;
    double getValue() const;
    /** Steps the value when `key` is Left or Right; false for any other key. */
    bool nudge(const juce::KeyPress& key);
    /** Draws the focus ring for a host that hands the bar its keys without moving the focus to it (a pop-up menu). */
    void setKeyed(bool keyed);
    bool isKeyed() const noexcept { return keyed_; }

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

private:
    class Bar;
    juce::String percentText() const;

    std::unique_ptr<Bar> bar_;
    bool keyed_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SmoothRow)
};

} // namespace synth::ui
