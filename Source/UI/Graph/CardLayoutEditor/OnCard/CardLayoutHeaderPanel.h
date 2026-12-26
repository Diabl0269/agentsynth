#pragma once

// The on-card editor's Header panel for a folded macro's face: the icon before the name, the title's size, what stands
// between the port names and the card's colour. It holds no face of its own: a pick goes out through a callback and the
// editor hands back the header the card has. Tab walks the rows, Left/Right pick, Escape closes.
// docs/macros/custom-module-design.md#the-header.

#include "MacroFaceHeader.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class CardLayoutHeaderPanel final
    : public juce::Component
    , public PopoverContent
    , public AppUndoAware
    , private juce::Timer {
public:
    CardLayoutHeaderPanel();

    /** Shows `header`; "My knobs" and "Live wave" are greyed, with the reason under them, while they have nothing to
     *  show. */
    void setChoices(const MacroFaceHeader& header, bool knobsAvailable, bool waveAvailable);

    std::function<void(const MacroFaceHeader& wanted)> onChange;
    std::function<void()> onColour;
    std::function<void()> onRequestClose;

    void appUndoneOrRedone() override {} // the editor hands the restored header back itself

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;
    void visibilityChanged() override;

    CardSegmentedSwitch& getIconSwitch() noexcept { return icon_; }
    CardSegmentedSwitch& getTitleSwitch() noexcept { return title_; }
    CardSegmentedSwitch& getBetweenSwitch() noexcept { return between_; }
    juce::TextButton& getColourButton() noexcept { return colour_; }
    juce::String getHintText() const { return hint_.isVisible() ? hint_.getText() : juce::String(); }

private:
    int arrange(int width);
    void changed();
    void timerCallback() override;
    bool focusIsInside() const;
    void awaitFocus();

    juce::Label iconCaption_{{}, "Icon"};
    juce::Label titleCaption_{{}, "Title"};
    juce::Label betweenCaption_{{}, "Between ports"};
    juce::Label hint_;
    CardSegmentedSwitch icon_{"Icon", {"None", "Wave", "Bolt", "Star"}};
    CardSegmentedSwitch title_{"Title", {"Small", "Normal", "Large"}};
    CardSegmentedSwitch between_{"Between ports", {"Empty", "My knobs", "Live wave"}};
    juce::TextButton colour_{"Colour..."};
    int focusTries_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CardLayoutHeaderPanel)
};

} // namespace synth::ui
