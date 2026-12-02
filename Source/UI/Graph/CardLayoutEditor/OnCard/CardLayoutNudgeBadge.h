#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/**
 * The small badge beside a lane control that is nudged inside its cell in Edit Layout ("+7 / -5 px"). A double-click on
 * it asks for the control to go back to its slot (`onReset`); the keyboard path is Shift+Alt+0, so the badge itself is
 * not an accessible control. docs/layout/module-card-layout.md#lane-presentation.
 */
class CardLayoutNudgeBadge final
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kHeight = 16;

    CardLayoutNudgeBadge();

    /** "+7 / -5 px": the offset across then down, a zero as "0". */
    static juce::String describe(juce::Point<int> nudge);
    /** The width the current text needs. */
    int preferredWidth() const;

    /** Shows `nudge`; the caller places the badge. */
    void setNudge(juce::Point<int> nudge);
    const juce::String& getText() const noexcept { return text_; }

    std::function<void()> onReset;

    void paint(juce::Graphics&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    juce::String text_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CardLayoutNudgeBadge)
};

} // namespace synth::ui
