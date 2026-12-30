#pragma once

// GroovePanel: the piano roll's Groove panel: one of three modes (Swing, Timing drift, Clip feel), what the mode goes
// by, an Amount, the Preview sound switch, and Cancel / Apply. Deliberately dumb: it holds no document. The roll hands
// it the choices, hears every change through onChanged (to draw and play where the notes would land) and does the edit
// itself on onApply. Popover content (UI/Layout/PopupHost.h): it grows out of the Groove chip, Escape and a click away
// close it without changing anything, and Return applies.
// docs/timeline/piano-roll.md#groove-swing-timing-drift-and-another-clips-feel

#include "UI/Layout/PopoverContent.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

class CardSegmentedSwitch;
class FadeVisibility;
class PreviewSoundRow;

enum class GrooveMode { Swing, Drift, Feel };

/** What the panel is set to: a mode at a time, each mode keeping its own amount. */
struct GrooveChoice {
    GrooveMode mode = GrooveMode::Swing;
    std::array<int, 3> amounts{40, 25, 100}; // percent, by mode
    int source = 0;                          // index into GrooveOffer::sources

    int amount() const { return amounts[(std::size_t)mode]; }
    bool operator==(const GrooveChoice&) const = default;
};

/** What the clip has to offer when the panel opens. */
struct GrooveOffer {
    struct Source {
        juce::String label;       // "Keys: Shuffle"
        juce::String description; // "Notes snap to its 1/8T triplet grid"
    };
    juce::String grid; // "1/8", the roll's Snap
    std::vector<Source> sources;
    bool sound = true;         // the Preview sound switch
    juce::String silentReason; // why nothing would be heard; empty when it would
};

class GroovePanel final
    : public juce::Component
    , public PopoverContent
    , public AppUndoAware {
public:
    static constexpr int kWidth = 280;

    GroovePanel(GrooveOffer offer, GrooveChoice choice);
    ~GroovePanel() override;

    const GrooveChoice& choice() const noexcept { return choice_; }
    void setMode(GrooveMode mode);
    void setAmountPercent(int percent);
    void setSource(int index);

    /** After every change of the choice. */
    std::function<void(const GrooveChoice&)> onChanged;
    /** Apply or Return: the roll makes the edit last offered. */
    std::function<void()> onApply;
    std::function<void(bool on)> onSoundChanged;
    /** Called once, as soon as the panel starts to close, whichever way (after onApply). */
    std::function<void()> onLeaving;
    /** Closes the popover with the keyboard back on the roll; false when the roll is gone, and the panel then closes
     * its own window. */
    std::function<bool()> onClose;

    void apply();
    void cancel();

    CardSegmentedSwitch& modeSwitchForTest() noexcept { return *modes_; }
    juce::Button& applyButtonForTest() noexcept { return applyButton_; }
    juce::Button& cancelButtonForTest() noexcept { return cancelButton_; }
    juce::ComboBox& sourceBoxForTest() noexcept { return sourceBox_; }
    juce::Slider& amountSliderForTest() noexcept { return *amountSlider_; }
    PreviewSoundRow& soundRowForTest() noexcept { return *soundRow_; }
    juce::String summaryTextForTest() const { return summaries_[shownSummary_].getText(); }

    bool growsFromOpener() const override { return true; }
    void onPopoverLeaving() override { leave(); }
    void appAboutToUndoOrRedo() override { leave(); }
    void appUndoneOrRedone() override { cancel(); }
    bool keyPressed(const juce::KeyPress& key) override;
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void initTabs();
    void initRows();
    void initButtons();
    void showMode(double amountDrawnAt);
    juce::String summary() const;
    juce::String amountTooltip() const;
    void changed();
    void leave();

    GrooveOffer offer_;
    GrooveChoice choice_;
    juce::Label title_, gridLabel_, gridValue_, fromLabel_, amountLabel_;
    std::array<juce::Label, 2> summaries_; // the one shown, and the one fading out
    std::size_t shownSummary_ = 0;
    std::unique_ptr<CardSegmentedSwitch> modes_;
    juce::ComboBox sourceBox_;
    std::unique_ptr<juce::Slider> amountSlider_; // a FineDragSlider
    std::unique_ptr<PreviewSoundRow> soundRow_;
    juce::TextButton cancelButton_{"Cancel"}, applyButton_{"Apply"};
    std::unique_ptr<FadeVisibility> gridFade_, fromFade_;
    std::array<std::unique_ptr<FadeVisibility>, 2> summaryFades_;
    bool left_ = false;
};

} // namespace synth::ui
