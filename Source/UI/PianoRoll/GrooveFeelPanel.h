#pragma once

// The small panel the piano roll's Groove menu opens for "Feel of another clip": which clip to copy from, a line saying
// what that copy will do, an Amount, and Cancel / Apply. Deliberately dumb: it holds no document. The roll hands it the
// choices, hears every change through onChanged (to draw the dashed ghosts of where the notes will land) and does the
// edit itself on onApply, as one undo step. It is popover content (UI/Layout/PopupHost.h): it grows out of the Groove
// chip, Escape and a click away close it without changing anything, and Return applies.

#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

class GrooveFeelPanel final
    : public juce::Component
    , public PopoverContent {
public:
    struct Source {
        juce::String label;       // "Keys: Shuffle"
        juce::String description; // "Off-beats on a 1/8 grid land up to 17% of a step late"
    };

    static constexpr int kWidth = 248;
    static constexpr int kHeight = 152;
    static constexpr int kDefaultAmountPercent = 100;

    GrooveFeelPanel(std::vector<Source> sources, int selected, int amountPercent);
    ~GrooveFeelPanel() override;

    /** The chosen source (index into the list given at construction) and amount, 0 to 100. */
    int selectedSource() const;
    int amountPercent() const;

    void setSelectedSource(int index);
    void setAmountPercent(int percent);

    /** Called after every change of source or amount, and once on opening. */
    std::function<void(int source, int amountPercent)> onChanged;
    /** Apply was pressed (or Return): the roll makes the edit; the panel closes itself afterwards. */
    std::function<void(int source, int amountPercent)> onApply;
    /** The panel is going away, whichever way it was closed (the roll clears its ghosts). */
    std::function<void()> onClosed;

    void apply();
    void cancel();

    juce::Button& applyButtonForTest() noexcept { return applyButton_; }
    juce::Button& cancelButtonForTest() noexcept { return cancelButton_; }
    juce::ComboBox& sourceBoxForTest() noexcept { return sourceBox_; }
    juce::Slider& amountSliderForTest() noexcept { return *amountSlider_; }
    juce::String summaryTextForTest() const { return summary_.getText(); }

    bool growsFromOpener() const override { return true; }
    bool keyPressed(const juce::KeyPress& key) override;
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void changed();

    std::vector<Source> sources_;
    juce::Label title_, fromLabel_, summary_, amountLabel_;
    juce::ComboBox sourceBox_;
    std::unique_ptr<juce::Slider> amountSlider_; // a FineDragSlider (kept out of this header's reach)
    juce::TextButton cancelButton_{"Cancel"}, applyButton_{"Apply"};
    bool settled_ = false; // no onChanged while the controls are being filled in
};

} // namespace synth::ui
