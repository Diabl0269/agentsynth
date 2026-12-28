#pragma once

// FormulaField.h -- the text field a formula is typed in: one line to start with, as many as the formula needs up to
// kMaxLines (or setMaxLines), then it scrolls. Return is the owner's (onReturnKey) and never starts a line; a pasted
// line break is a space. The owner asks for idealHeight() after a change and glides the field to it.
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
    /** How much of the printed "f(x)" before the text shows, 0 (none, as built) to 1; it takes its room from the text.
     */
    void setPrefix(float shown);
    /** The height the text needs at the field's width: a whole number of lines, one to the most it may have. */
    int idealHeight();
    /** The height of `lines` lines, whatever the text. */
    int heightOf(int lines) const;
    void setMaxLines(int lines) { maxLines_ = lines; }

    /** Keys the owner wants although a text field uses them (Cmd+Z): the field lets them go up to its parents. */
    std::function<bool(const juce::KeyPress&)> leavesToOwner;

    void resized() override;
    void paint(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override {
        return !(leavesToOwner && leavesToOwner(key)) && juce::TextEditor::keyPressed(key);
    }

private:
    int textLines() const;
    void applyBorder();
    void keepCaretInView();

    int maxLines_ = kMaxLines;
    float prefix_ = 0.0f;
    juce::Colour textColour_; // of the text in the field; transparent until the first setTextColour()

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormulaField)
};

/** The start of a formula, for a place with room for a name: a label, a caption, a tooltip. */
juce::String shortFormula(const juce::String& formula, int maxLength);

} // namespace synth::ui
