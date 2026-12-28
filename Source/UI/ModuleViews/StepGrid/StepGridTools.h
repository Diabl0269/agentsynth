#pragma once

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class HearNotes; // UI/Layout/HearNotes.h

/**
 * The pattern tools row above the step grid: Randomize, shift left and right, Reverse, Double, move up and down a scale
 * note, Fit to scale, in 24 px chips, centred as one group with the Hear notes toggle first. Each button is a Tab stop
 * with a focus ring; Space or Enter acts. The row only reports which tool was pressed (onTool) and shows which are
 * enabled; the grid applies them.
 * docs/modules/sequencer-design.md#pattern-tools.
 */
class StepGridTools : public juce::Component {
public:
    static constexpr int kRowHeight = 28;
    static constexpr int kButtonHeight = 24;

    enum class Tool { Randomize, ShiftLeft, ShiftRight, Reverse, Double, Up, Down, FitToScale };
    static constexpr int kToolCount = 8;

    StepGridTools();
    ~StepGridTools() override;

    /** The "Hear notes while editing" toggle, first in the centred group and in the Tab order. */
    HearNotes& getHearNotes() noexcept { return *hearNotes_; }
    void setHearNotesSettings(juce::ApplicationProperties* settings);

    juce::Button& getButton(Tool tool) noexcept;
    const juce::Button& getButton(Tool tool) const noexcept;
    /** The words a button's tooltip and accessibility name say. */
    static juce::String tooltipFor(Tool tool);

    /** One tool on its own, in the row's look, for a card with a row of its own; the owner sets onClick. */
    static std::unique_ptr<juce::Button> makeButton(Tool tool);
    /** The width a button of makeButton() asks for. */
    static int buttonWidth(const juce::Button& button);

    /** Double is off when the pattern cannot double; Fit to scale is off when it would change nothing. */
    void setAvailability(bool canDouble, bool canFit);

    /** A tool button was pressed (click, Space or Enter). */
    std::function<void(Tool tool)> onTool;

    void resized() override;

private:
    class ToolButton;
    std::unique_ptr<HearNotes> hearNotes_;
    std::array<std::unique_ptr<ToolButton>, kToolCount> buttons_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StepGridTools)
};

} // namespace synth::ui
