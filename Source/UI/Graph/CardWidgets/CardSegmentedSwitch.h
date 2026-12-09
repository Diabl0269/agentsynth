#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/**
 * A choice shown as a row of joined segments, one per value (the ADSR MS|BPM switch's look). One Tab
 * stop: Left/Right (or Up/Down) move the selection, Home/End jump to the ends. To a screen reader it
 * is a group named after the parameter holding one radio button per value. A right click is left to
 * the card's mouse listener. docs/layout/module-card.md#faders-switches-and-steppers.
 */
class CardSegmentedSwitch
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    /** `name` is the parameter's display name; `values` one segment each, left to right. */
    CardSegmentedSwitch(const juce::String& name, const juce::StringArray& values);

    /** Fired with the new index when the user picks a segment (click, key or accessibility press). */
    std::function<void(int index)> onChange;

    /** Asked with a local point: true lets a press there pass through to the parent (a cable dot sitting on a
     *  segment). Empty: every point on the switch is its own. */
    std::function<bool(juce::Point<int> local)> declinesPress;

    bool hitTest(int x, int y) override;

    int getSelectedIndex() const noexcept { return selected_; }
    /** Out-of-range indices are ignored. */
    void setSelectedIndex(int index, juce::NotificationType notification);
    /** Default true: arrows and Home/End move the selection. False for a switch that changes the view (a mode,
     *  not a value): the arrows are left to the bar of controls it sits in, and Return picks the next
     *  segment (the last wraps to the first). */
    void setArrowsSelect(bool arrowsSelect) noexcept { arrowsSelect_ = arrowsSelect; }
    bool getArrowsSelect() const noexcept { return arrowsSelect_; }
    int getNumSegments() const noexcept { return segments_.size(); }
    juce::Button* getSegment(int index) const { return segments_[index]; }

    /** Keeps every label at least `px` from its segment's left edge (room for a parked cable's dot); 0 keeps the
     *  usual padding, which gives way in a strip too narrow for its words. A label that still does not fit is cut
     *  with an ellipsis. */
    void setLabelClearLeft(int px);
    int getLabelClearLeft() const noexcept { return labelClearLeft_; }

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int segmentAt(juce::Point<int> local) const;
    void fitLabelPadding();

    juce::OwnedArray<juce::TextButton> segments_;
    int selected_ = -1;
    int labelClearLeft_ = 0;
    bool tight_ = false; ///< Too narrow to pad its words: the focus ring moves out over the border.
    bool arrowsSelect_ = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CardSegmentedSwitch)
};

} // namespace synth::ui
