#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/**
 * A row of toggle chips, one per lane of a stepped editor (the sequencer's step grid, later the drum machine's).
 * Several chips are on at once. The row is ONE Tab stop: Left/Right move the focused chip, going round at the ends,
 * Home/End jump to the ends, Return toggles it (Space stays the song's play key) and Down/Escape leave through onLeave.
 * Every chip is also a toggle button of its own to a screen reader and the mouse, named "<Lane> lane" with the tooltip
 * "Show the <Lane> lane". docs/layout/lane-chips.md.
 */
class LaneChipRow
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kHeight = 22;

    LaneChipRow();

    /** Replaces the chips; `labels` are the lane names ("Pitch"). Every chip starts hidden-state off. */
    void setLanes(const juce::StringArray& labels);
    int getNumChips() const noexcept { return chips_.size(); }
    juce::ToggleButton* getChip(int index) const { return chips_[index]; }

    /** Sets a chip's state without notifying. */
    void setShown(int index, bool shown);
    bool isShown(int index) const;
    /** The chip the arrow keys are on (ringed while the row has focus): the one last moved to, or its nearest
     *  neighbour once that one is hidden or disabled; -1 when no chip can be reached. */
    int getFocusedChip() const;

    /** Fired when the user toggles a chip (click, Space or an accessibility press). */
    std::function<void(int index, bool shown)> onToggle;
    /** Down and Escape on the row: the owner takes the keyboard back. Unset, the keys bubble on. */
    std::function<void()> onLeave;

    void resized() override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void toggled(int index);
    bool isReachable(int index) const;
    void moveTo(int index);

    juce::OwnedArray<juce::ToggleButton> chips_;
    int focused_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LaneChipRow)
};

} // namespace synth::ui
