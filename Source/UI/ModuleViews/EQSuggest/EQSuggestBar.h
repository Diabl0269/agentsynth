// EQSuggestBar.h -- the second row of the EQ window's toolbar while a suggestion shows: how much of it, before or
// after, drop it or keep it. docs/layout/visualizers.md#suggesting-bands.
#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class CardSegmentedSwitch;

/** Tab goes through Amount, Before and After, Dismiss and Apply. Amount: arrows step 5 %, with Shift 1 %. Return on the
 *  switch turns it over. Every key it does not use goes on to the window. */
class EQSuggestBar : public juce::Component {
public:
    static constexpr int kHeight = 26;

    EQSuggestBar();
    ~EQSuggestBar() override;

    /** `byDrag` is false for a key or a screen reader. */
    std::function<void(float amount, bool byDrag)> onAmount;
    std::function<void(bool after)> onHear;
    std::function<void()> onDismiss, onApply;

    /** Shows a new suggestion's values without calling back. */
    void setValues(float amount, bool after);
    /** False: Before and After would sound the same, and their tooltip says so. True when that changed. */
    bool setCanHear(bool canHear);

    juce::Slider& getAmount() noexcept { return *amount_; }
    CardSegmentedSwitch& getSwitch() noexcept { return *hear_; }
    juce::TextButton& getDismiss() noexcept { return dismiss_; }
    juce::TextButton& getApply() noexcept { return apply_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override { applyColours(); }
    void parentHierarchyChanged() override { applyColours(); }
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void applyColours();
    void amountChanged();
    /** The words beside the slider, and whether there is anything to apply. */
    void followAmount();

    std::unique_ptr<juce::Slider> amount_;
    std::unique_ptr<CardSegmentedSwitch> hear_;
    juce::TextButton dismiss_{"Dismiss"}, apply_{"Apply"};
    juce::String amountText_;
    juce::Rectangle<int> labelArea_, valueArea_, iconArea_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQSuggestBar)
};

} // namespace synth::ui
