#pragma once

// The small panel "Quantise amount" in the piano roll's Functions menu opens: the grid it uses, how far the notes move
// to it, the Preview sound switch, and Cancel / Apply. Deliberately dumb, like GroovePanel: the roll draws and plays
// the preview from onChanged and makes the edit on onApply, as one undo step. Popover content (UI/Layout/PopupHost.h):
// it grows out of the Functions chip, Escape and a click away close it without changing anything, and Return applies.

#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class PreviewSoundRow;

class QuantiseAmountPanel final
    : public juce::Component
    , public PopoverContent
    , public AppUndoAware {
public:
    static constexpr int kWidth = 280;

    /** `grid` is the step's name, "1/8"; `sound` the Preview sound switch; `silentReason` why nothing would be heard,
     *  empty when it would. */
    QuantiseAmountPanel(const juce::String& grid, int amountPercent, bool sound = true,
                        const juce::String& silentReason = {});
    ~QuantiseAmountPanel() override;

    int amountPercent() const;
    void setAmountPercent(int percent);

    std::function<void(int amountPercent)> onChanged;
    /** Apply was pressed (or Return); the panel closes itself afterwards. */
    std::function<void(int amountPercent)> onApply;
    std::function<void(bool on)> onSoundChanged;
    /** Called once, as soon as the panel starts to close, whichever way (after onApply). */
    std::function<void()> onLeaving;
    /** Closes the popover with the keyboard back on the roll; false when the roll is gone, and the panel then closes
     * its own window. */
    std::function<bool()> onClose;

    void apply();
    void cancel();

    juce::Button& applyButtonForTest() noexcept { return applyButton_; }
    juce::Button& cancelButtonForTest() noexcept { return cancelButton_; }
    juce::Slider& amountSliderForTest() noexcept { return *amountSlider_; }
    juce::String gridTextForTest() const { return gridLabel_.getText(); }
    PreviewSoundRow& soundRowForTest() noexcept { return *soundRow_; }

    bool growsFromOpener() const override { return true; }
    void onPopoverLeaving() override { leave(); }
    void appAboutToUndoOrRedo() override { leave(); }
    void appUndoneOrRedone() override { cancel(); }
    bool keyPressed(const juce::KeyPress& key) override;
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void leave();

    juce::Label title_, gridLabel_;
    std::unique_ptr<juce::Slider> amountSlider_; // a FineDragSlider
    std::unique_ptr<PreviewSoundRow> soundRow_;
    juce::TextButton cancelButton_{"Cancel"}, applyButton_{"Apply"};
    bool left_ = false;
};

} // namespace synth::ui
