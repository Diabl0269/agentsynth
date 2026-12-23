#pragma once

// NoteTextEditor.h -- the text field a Knowledge note is written and edited in (the row's editor and the card's Add
// field). It takes several lines: Enter (or Shift+Enter) starts a new line, Cmd+Enter (Ctrl+Enter on other systems)
// saves through `onSave`, Esc goes to `onEscapeKey` and Tab moves the focus on (it never types a tab). The text is cut
// at the note limit, a new line counting as one character. The owner asks `idealHeight()` for the height the text
// needs, one to kMaxLines lines (more scroll inside), and glides its own bounds to it. docs/ai/knowledge.md.
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** How many lines `text` takes when wrapped to `wrapWidth` pixels in `font` (a new line starts one; at least 1). */
int wrappedLineCount(const juce::Font& font, const juce::String& text, float wrapWidth);

class NoteTextEditor final : public juce::TextEditor {
public:
    static constexpr int kMaxLines = 4;       // the editor grows to this many lines, then scrolls inside
    static constexpr int kVerticalPad = 8;    // border and indent above and below the lines
    static constexpr int kHorizontalPad = 14; // border, indent and the scroll bar the wrap width gives up
    static constexpr int kCounterFrom = 100;  // the live count shows from this many characters

    NoteTextEditor();

    /** Cmd+Enter / Ctrl+Enter. */
    std::function<void()> onSave;

    /** The height of one line of the note text, whole pixels (the same in every note field). */
    static int lineHeight();
    /** The height of an editor showing `lines` lines (1 to kMaxLines). */
    static int heightForLines(int lines);
    /** The key the hint names for saving: "Cmd+Enter" in the platform's own glyphs ("<cmd><enter>" on a Mac). */
    static juce::String saveKeyText();
    /** "<save key> to save, Esc to cancel". */
    static juce::String saveHint();

    /** Wrapped lines `text` takes in an editor `width` pixels wide. */
    static int linesFor(const juce::String& text, int width);
    /** Wrapped lines the text takes at the editor's current width. */
    int lineCount() const { return linesFor(getText(), getWidth()); }
    /** The height the text needs now: heightForLines(lineCount()). */
    int idealHeight() const { return heightForLines(lineCount()); }

    bool keyPressed(const juce::KeyPress& key) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoteTextEditor)
};

} // namespace synth::ui
