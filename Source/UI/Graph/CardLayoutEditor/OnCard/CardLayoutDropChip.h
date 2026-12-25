#pragma once

#include "TestMode/TestModeStateSource.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/**
 * The accent pill that names where a dragged control would land ("Motion lane", "Stages"). A child of the on-card
 * editor kept in front of its outlines, so nothing paints over the words; it takes no mouse and is not an accessible
 * control (the move itself is announced). docs/layout/edit-layout-drop-target.md.
 */
class CardLayoutDropChip final
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    static constexpr int kHeight = 16;

    CardLayoutDropChip();

    void setText(const juce::String& text);
    const juce::String& getText() const noexcept { return text_; }
    /** The width the current text needs. */
    int preferredWidth() const;
    /** The spot for a chip nearest `preferred`, inside `area`, that touches nothing in `taken`; `preferred` held inside
     *  `area` when there is none. */
    static juce::Rectangle<int> clearSpot(juce::Rectangle<int> preferred, juce::Rectangle<int> area,
                                          const std::vector<juce::Rectangle<int>>& taken);
    /** Test mode's record of whether the placed chip covers a control's value or caption. */
    void setCoversControl(bool covers) noexcept { coversControl_ = covers; }

    void paint(juce::Graphics&) override;
    void addTestModeState(juce::DynamicObject& into) const override;

private:
    juce::String text_;
    bool coversControl_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CardLayoutDropChip)
};

} // namespace synth::ui
