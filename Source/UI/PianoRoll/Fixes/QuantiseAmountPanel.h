#pragma once

// The small panel "Quantise amount" in the piano roll's Functions menu opens: the grid it uses, how far the notes move
// to it, and Cancel / Apply. Deliberately dumb, like GrooveFeelPanel: the roll draws the dashed preview from onChanged
// and makes the edit on onApply, as one undo step. Popover content (UI/Layout/PopupHost.h): it grows out of the
// Functions chip, Escape and a click away close it without changing anything, and Return applies.

#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class QuantiseAmountPanel final
    : public juce::Component
    , public PopoverContent {
public:
    static constexpr int kWidth = 248;
    static constexpr int kHeight = 94;

    /** `grid` is the step's name, "1/8". */
    QuantiseAmountPanel(const juce::String& grid, int amountPercent);
    ~QuantiseAmountPanel() override;

    int amountPercent() const;
    void setAmountPercent(int percent);

    std::function<void(int amountPercent)> onChanged;
    /** Apply was pressed (or Return); the panel closes itself afterwards. */
    std::function<void(int amountPercent)> onApply;
    /** The panel is going away, whichever way it was closed. */
    std::function<void()> onClosed;

    void apply();
    void cancel();

    juce::Button& applyButtonForTest() noexcept { return applyButton_; }
    juce::Button& cancelButtonForTest() noexcept { return cancelButton_; }
    juce::Slider& amountSliderForTest() noexcept { return *amountSlider_; }
    juce::String gridTextForTest() const { return gridLabel_.getText(); }

    bool growsFromOpener() const override { return true; }
    bool keyPressed(const juce::KeyPress& key) override;
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::Label title_, gridLabel_;
    std::unique_ptr<juce::Slider> amountSlider_; // a FineDragSlider
    juce::TextButton cancelButton_{"Cancel"}, applyButton_{"Apply"};
};

} // namespace synth::ui
