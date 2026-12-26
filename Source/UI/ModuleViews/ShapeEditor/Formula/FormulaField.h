#pragma once

// FormulaField.h -- the text field a formula is typed in: one line to start with, as many as the formula needs up to
// kMaxLines, then it scrolls. Return is the owner's (onReturnKey) and never starts a line; a pasted line break is a
// space. The owner asks for idealHeight() after a change and glides the field to it.
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class FormulaField final : public juce::TextEditor {
public:
    static constexpr int kMaxLines = 6;
    static constexpr int kOneLineHeight = 24;

    FormulaField();

    /** Use these two, not setText() and getText(): a long formula lies in the field with line breaks of its own. */
    void setFormula(const juce::String& formula);
    juce::String getFormula() const;

    void setTextFont(const juce::Font& font);
    void setTextColour(juce::Colour colour);
    /** The height the text needs at the field's width: a whole number of lines, one to kMaxLines. */
    int idealHeight();

    void resized() override;

private:
    int textLines() const;
    void keepCaretInView();

    juce::Colour textColour_; // of the text in the field; transparent until the first setTextColour()

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormulaField)
};

/** The start of a formula, for a place with room for a name: a label, a caption, a tooltip. */
juce::String shortFormula(const juce::String& formula, int maxLength);

} // namespace synth::ui
