#include "FormulaField.h"

namespace synth::ui {

namespace {

// The editor lays out a whole paragraph again on every key: 36,000 characters in one take 40 ms, in paragraphs of this
// size half a millisecond.
constexpr int kParagraph = 500;

bool mayBreakAfter(juce::juce_wchar c) { return c == '+' || c == '-' || c == '*' || c == '/' || c == ',' || c == '('; }

// Breaks only follow an operator, where a formula has a natural place for one and no number or name is cut. Every other
// line break and tab becomes a space, so all breaks in the field are these, and getFormula() can take them out again.
juce::String laidOut(const juce::String& text) {
    juce::String out;
    out.preallocateBytes(text.getNumBytesAsUTF8() + (size_t)(text.length() / kParagraph) + 8);
    juce::juce_wchar previous = 0;
    int inParagraph = 0;
    for (auto at = text.getCharPointer(); !at.isEmpty();) {
        auto c = at.getAndAdvance();
        if (c == '\r' && *at == '\n')
            continue;
        if (c == '\r' || c == '\n' || c == '\t') {
            if (mayBreakAfter(previous))
                continue; // a break of ours that was copied, or as good as one
            c = ' ';
        }
        out << juce::String::charToString(c);
        previous = c;
        if (++inParagraph >= kParagraph && mayBreakAfter(c) && !at.isEmpty()) {
            out << "\n";
            inParagraph = 0;
        }
    }
    return out;
}

struct PasteFilter final : juce::TextEditor::InputFilter {
    juce::String filterNewText(juce::TextEditor&, const juce::String& text) override { return laidOut(text); }
};

} // namespace

FormulaField::FormulaField() {
    setMultiLine(true, true);
    setReturnKeyStartsNewLine(false);
    setTabKeyUsedAsCharacter(false);
    setScrollbarsShown(false);
    setInputFilter(new PasteFilter(), true);
}

void FormulaField::setFormula(const juce::String& formula) { setText(laidOut(formula), false); }

juce::String FormulaField::getFormula() const { return getText().removeCharacters("\n"); }

void FormulaField::setTextFont(const juce::Font& font) {
    if (font == getFont())
        return; // it lays the whole text out again
    applyFontToAllText(font);
    // The room above and below is border, not indent: text that scrolls keeps it at both ends.
    const int room = juce::jmax(1, (kOneLineHeight - (int)std::ceil(font.getHeight())) / 2);
    setBorder({room, 1, room, 3});
    setIndents(7, 0);
}

// Not findColour(): that already answers with a new theme's colour while the text still has the old one.
void FormulaField::setTextColour(juce::Colour colour) {
    if (colour == textColour_)
        return; // it lays the whole text out again
    textColour_ = colour;
    applyColourToAllText(colour);
}

int FormulaField::textLines() const {
    const auto first = getCaretRectangleForCharIndex(0);
    const auto last = getCaretRectangleForCharIndex(getTotalNumChars());
    return 1 + juce::roundToInt((float)(last.getY() - first.getY()) / (float)juce::jmax(1, first.getHeight()));
}

void FormulaField::resized() {
    TextEditor::resized();
    keepCaretInView();
}

// The editor scrolls to the caret when it moves, but not when a new height or the bar moves the lines under it.
void FormulaField::keepCaretInView() {
    const auto caret = getCaretRectangle();
    const int above = getBorder().getTop() - caret.getY();
    const int below = caret.getBottom() - (getHeight() - getBorder().getBottom());
    const int by = below > 0 ? below : juce::jmin(0, -above);
    if (by == 0)
        return;
    for (auto* child : getChildren())
        if (auto* view = dynamic_cast<juce::Viewport*>(child))
            view->setViewPosition(view->getViewPosition().translated(0, by));
}

// The bar is there only for more lines than the field shows. It narrows the text, so with it there is never less to
// scroll, and the height cannot flip between two values.
int FormulaField::idealHeight() {
    const int lines = textLines();
    if (const bool bar = lines > kMaxLines; bar != areScrollbarsShown()) {
        setScrollbarsShown(bar);
        keepCaretInView();
    }
    return kOneLineHeight + (juce::jlimit(1, kMaxLines, lines) - 1) * getCaretRectangleForCharIndex(0).getHeight();
}

juce::String shortFormula(const juce::String& formula, int maxLength) {
    return formula.length() > maxLength ? formula.substring(0, maxLength - 3) + "..." : formula;
}

} // namespace synth::ui
