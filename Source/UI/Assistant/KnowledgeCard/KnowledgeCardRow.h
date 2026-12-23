#pragma once

// KnowledgeCardRow.h -- one note of the Knowledge card: its switch, the note's words (up to three lines), the reason it
// rests on when it has one (muted, up to two lines), a reach badge and a source badge, a pencil and a cross. Pencil or
// Enter turns the row into a multi-line editor with a reach choice and Save (the display and the editor cross-fade
// while the row's height glides to the editor's, and grows with the text). Cmd+Enter saves, Enter is a new line, Esc
// keeps the old text. The row is the keyboard stop; the switch and the two buttons are for the pointer.
// docs/ai/knowledge.md.
#include "AI/KnowledgeStore.h"
#include "UI/Assistant/KnowledgeCard/HeightGlide.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeSwitch.h"
#include "UI/Assistant/KnowledgeCard/NoteTextEditor.h"
#include "UI/Chrome/Badge/Badge.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/** A small round-cornered icon button that draws one shared glyph (ActionGlyphs) and is not a Tab stop. */
class KnowledgeGlyphButton final : public juce::Button {
public:
    using Painter = void (*)(juce::Graphics&, juce::Rectangle<float>, juce::Colour, float);
    explicit KnowledgeGlyphButton(Painter painter);
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Painter painter_;
};

class KnowledgeCardRow final
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    /** The row height at rest of a one-line note with no reason (a taller note, or an open editor, glides to its own).
     */
    static constexpr int kHeight = 48;
    static constexpr int kMaxDisplayLines = 3;
    static constexpr int kMaxWhyLines = 2;

    KnowledgeCardRow(KnowledgeStore& store, const juce::String& noteId);
    ~KnowledgeCardRow() override;

    /** Shows `note`; `animate` false lands the switch at once (the row now shows another note, or first bind). */
    void bind(const knowledge::Note& note, bool animate);
    const juce::String& noteId() const noexcept { return noteId_; }

    /** The card gives the row its width before it sets its bounds: the row works out how tall its text (or its editor)
     *  needs it at that width, and glides there (`animate`; the first layout lands at once). */
    void layoutAt(int width, bool animate);
    /** The height the row has now (mid-glide a value between two heights) and the one it is heading for. */
    int currentHeight() const noexcept { return height_.value(); }
    int targetHeight() const noexcept { return height_.target(); }
    /** Set by the card: the height moved a step, so the rows below must move too. */
    std::function<void(KnowledgeCardRow&)> onHeightFrame;

    /** Enters or leaves the editor. Leaving with `save` writes the text and the reach as one change. */
    void beginEdit();
    void endEdit(bool save);
    bool isEditing() const noexcept { return editing_; }

    /** Set by the card: Up/Down (+1/-1), Escape (close the card), and a row taking or leaving the keyboard focus. */
    std::function<void(const KnowledgeCardRow&, int direction)> onStep;
    std::function<void()> onCloseCard;
    std::function<void(KnowledgeCardRow&)> onFocused;

    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType type) override;
    void focusLost(FocusChangeType type) override;
    void parentHierarchyChanged() override;
    void lookAndFeelChanged() override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }

    // ---- Test seams ----
    KnowledgeSwitch& switchForTest() noexcept { return switch_; }
    juce::Button& editButtonForTest() noexcept { return editButton_; }
    juce::Button& deleteButtonForTest() noexcept { return deleteButton_; }
    juce::Button& saveButtonForTest() noexcept { return saveButton_; }
    juce::Button& reachChipForTest() noexcept { return reachChip_; }
    NoteTextEditor& editorForTest() noexcept { return editor_; }
    const juce::Label& textLabelForTest() const noexcept { return text_; }
    const juce::Label& whyLabelForTest() const noexcept { return why_; }
    const juce::Label& hintLabelForTest() const noexcept { return hint_; }
    const juce::Label& counterLabelForTest() const noexcept { return counter_; }
    bool isCounterShownForTest() const { return counterFade_.isShown(); }
    BadgeKind reachBadgeKindForTest() const noexcept { return reachBadge_.getKind(); }
    BadgeKind sourceBadgeKindForTest() const noexcept { return sourceBadge_.getKind(); }
    bool isDimmedForTest() const noexcept { return dimmed_; }
    juce::Component& displayForTest() noexcept { return text_; }
    bool isDisplayShownForTest() const { return displayFade_.isShown(); }
    bool isEditorShownForTest() const { return editFade_.isShown(); }
    /** Lands the height glide (an off-screen row gets no frames). */
    void finishHeightForTest() { height_.finishForTest(); }
    /** Where the switch, the badges and the buttons sit, for the layout checks. */
    juce::Rectangle<int> textAreaForTest() const { return text_.getBounds(); }
    int displayLinesForTest() const { return displayLines(); }

private:
    void applyTheme();
    void saveEdit();
    void layoutDisplay(juce::Rectangle<int> content, int textHeight);
    void retarget(bool animate);
    int displayLines() const;
    int whyLines() const;
    int displayHeight() const;
    juce::String wholeTextTooltip() const;
    int editHeight() const;
    void editorTextChanged();
    void refreshCounter();

    KnowledgeStore& store_;
    juce::String noteId_;
    KnowledgeSwitch switch_;
    juce::Label text_;
    juce::Label why_;
    Badge reachBadge_{BadgeKind::Everywhere};
    Badge sourceBadge_{BadgeKind::FromYou};
    KnowledgeGlyphButton editButton_;
    KnowledgeGlyphButton deleteButton_;
    NoteTextEditor editor_;
    juce::TextButton reachChip_;
    juce::TextButton saveButton_;
    juce::Label hint_;
    juce::Label counter_;
    FadeVisibility displayFade_;
    FadeVisibility editFade_;
    FadeVisibility counterFade_;
    HeightGlide height_{*this};
    int width_ = 0; // what the card last gave layoutAt
    bool editing_ = false;
    bool dimmed_ = false;
    knowledge::Reach editReach_ = knowledge::Reach::Everywhere;
    knowledge::Note shown_;
};

} // namespace synth::ui
