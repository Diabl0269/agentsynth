#include "UI/Assistant/KnowledgeCard/NoteTextEditor.h"
#include "AI/KnowledgeNote.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kFontSize = 13.0f;
constexpr float kWrapSlack = 4.0f; // keeps the measure from wrapping later than the editor does
} // namespace

int wrappedLineCount(const juce::Font& font, const juce::String& text, float wrapWidth) {
    const float lineHeight = font.getHeight();
    int lines = 0;
    for (const auto& paragraph : juce::StringArray::fromLines(text.replace("\r", ""))) {
        if (wrapWidth < 40.0f) { // not laid out yet: one line per paragraph
            ++lines;
            continue;
        }
        juce::GlyphArrangement glyphs;
        glyphs.addJustifiedText(font, paragraph, 0.0f, 0.0f, wrapWidth, juce::Justification::left);
        lines += juce::jmax(1, juce::roundToInt(glyphs.getBoundingBox(0, -1, true).getHeight() / lineHeight));
    }
    if (text.endsWithChar('\n'))
        ++lines; // fromLines drops the empty line after a trailing newline
    return juce::jmax(1, lines);
}

NoteTextEditor::NoteTextEditor() {
    setMultiLine(true, true);
    setReturnKeyStartsNewLine(true);
    setTabKeyUsedAsCharacter(false);
    setScrollbarsShown(true);
    setBorder(juce::BorderSize<int>(1));
    setIndents(5, 3);
    setFont(synth::theme::AppLookAndFeel::uiFont(kFontSize));
    setInputRestrictions(knowledge::kMaxNoteChars);
    setPopupMenuEnabled(true);
}

int NoteTextEditor::lineHeight() { return (int)std::ceil(synth::theme::AppLookAndFeel::uiFont(kFontSize).getHeight()); }

int NoteTextEditor::heightForLines(int lines) {
    return juce::jlimit(1, kMaxLines, lines) * lineHeight() + kVerticalPad;
}

juce::String NoteTextEditor::saveKeyText() {
    return hint::formatKeyCapTextForPlatform(
        juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0));
}

juce::String NoteTextEditor::saveHint() { return saveKeyText() + " to save, Esc to cancel"; }

int NoteTextEditor::linesFor(const juce::String& text, int width) {
    return wrappedLineCount(synth::theme::AppLookAndFeel::uiFont(kFontSize), text,
                            (float)(width - kHorizontalPad) - kWrapSlack);
}

// One rule for every note field: Cmd/Ctrl+Enter saves, Enter (with or without Shift) is a new line.
bool NoteTextEditor::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::returnKey)) {
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() || mods.isCtrlDown()) {
            if (onSave)
                onSave();
            return true;
        }
        if (!isReadOnly())
            insertTextAtCaret("\n");
        return true;
    }
    return juce::TextEditor::keyPressed(key);
}

} // namespace synth::ui
