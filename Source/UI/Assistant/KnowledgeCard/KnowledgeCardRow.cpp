#include "UI/Assistant/KnowledgeCard/KnowledgeCardRow.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReadingFocusOrder.h"
#include "UI/Layout/TextFit.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <utility>

namespace synth::ui {

using knowledge::Note;
using knowledge::Reach;
using knowledge::Source;

namespace {
constexpr int kSidePad = 10;
constexpr int kSwitchGap = 10;
constexpr int kButtonSize = 24;
constexpr int kSwitchTop = 12; // the switch and the buttons stay at the top however tall the row grows
constexpr int kLineOneTop = 6;
constexpr int kMinTextHeight = 18;
constexpr int kBadgeGap = 4;
constexpr int kDisplayBottom = 4;
constexpr int kEditorTop = 4;
constexpr int kEditGap = 6;
constexpr int kChipHeight = 18;
constexpr int kEditBottom = 4;
constexpr int kChipWidth = 84;
constexpr int kSaveWidth = 48;
constexpr int kSaveHeight = 24;
constexpr int kCounterWidth = 40;
constexpr int kButtonsWidth = kButtonSize * 2 + 2;
constexpr int kTextRightGap = 6;
constexpr float kTextFontSize = 13.0f;
constexpr float kHintFontSize = 11.0f;
constexpr float kWhyFontSize = 11.5f;
constexpr int kWhyLineHeight = 14;
constexpr float kDimAlpha = 0.5f;
constexpr float kTextInset = 10.0f; // the label's own left and right border

int textWidthFor(int rowWidth) {
    return rowWidth - 2 * kSidePad - SwitchGlide::kWidth - kSwitchGap - kButtonsWidth - kTextRightGap;
}
int editorWidthFor(int rowWidth) { return rowWidth - 2 * kSidePad - SwitchGlide::kWidth - kSwitchGap - kSaveWidth - 6; }
int textBlockHeight(int lines) { return juce::jmax(kMinTextHeight, lines * NoteTextEditor::lineHeight() + 2); }
int whyBlockHeight(int lines) { return lines == 0 ? 0 : lines * kWhyLineHeight + 2; }
// The slack keeps a wrapped text from being measured shorter than it is drawn. A text the label draws on one line needs
// none: with it, a line that only just fits would leave an empty line under it.
int labelLines(const juce::Font& font, const juce::String& text, int rowWidth) {
    const float width = (float)textWidthFor(rowWidth) - kTextInset;
    if (!text.containsChar('\n') && juce::GlyphArrangement::getStringWidth(font, text) <= width - 1.0f)
        return 1;
    return wrappedLineCount(font, text, width - 4.0f);
}
int uncappedWhyLines(const juce::String& why, int rowWidth) {
    return why.isEmpty() ? 0 : labelLines(synth::theme::AppLookAndFeel::uiFont(kWhyFontSize), why, rowWidth);
}
int uncappedLines(const juce::String& text, int rowWidth) {
    return labelLines(synth::theme::AppLookAndFeel::uiFont(kTextFontSize), text, rowWidth);
}

BadgeKind sourceKind(Source s) {
    switch (s) {
    case Source::Learned:
        return BadgeKind::Learned;
    case Source::Imported:
        return BadgeKind::Imported;
    case Source::FromYou:
        break;
    }
    return BadgeKind::FromYou;
}

BadgeKind reachKind(Reach r) { return r == Reach::Everywhere ? BadgeKind::Everywhere : BadgeKind::ThisSong; }
const char* reachWord(Reach r) { return r == Reach::Everywhere ? "Everywhere" : "This song"; }

} // namespace

// ---- KnowledgeGlyphButton ----------------------------------------------------------------------------------------

KnowledgeGlyphButton::KnowledgeGlyphButton(Painter painter)
    : juce::Button({})
    , painter_(painter) {
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

void KnowledgeGlyphButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    auto box = getLocalBounds().toFloat().reduced(1.0f);
    if (highlighted || down) {
        g.setColour(colours.textPrimary.withAlpha(down ? 0.16f : 0.09f));
        g.fillRoundedRectangle(box, 5.0f);
    }
    painter_(g, box.reduced(5.0f), highlighted ? colours.textPrimary : colours.textMuted, 1.0f);
}

// ---- KnowledgeCardRow --------------------------------------------------------------------------------------------

KnowledgeCardRow::KnowledgeCardRow(KnowledgeStore& store, const juce::String& noteId)
    : store_(store)
    , noteId_(noteId)
    , editButton_(&paintPencilGlyph)
    , deleteButton_(&paintCrossGlyph)
    , displayFade_(
          std::vector<juce::Component*>{&text_, &why_, &reachBadge_, &sourceBadge_, &editButton_, &deleteButton_})
    , editFade_(std::vector<juce::Component*>{&editor_, &reachChip_, &saveButton_, &hint_})
    , counterFade_(std::initializer_list<juce::Component*>{&counter_}) {
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    setComponentID("knowledgeRow:" + noteId);
    height_.onFrame = [this] {
        if (onHeightFrame)
            onHeightFrame(*this);
    };

    addAndMakeVisible(switch_);
    switch_.setIsTabStop(false);
    switch_.setComponentID("knowledgeRowSwitch");
    switch_.onClick = [this] { store_.setNoteEnabled(noteId_, switch_.getToggleState()); };

    text_.setInterceptsMouseClicks(false, false);
    text_.setFont(synth::theme::AppLookAndFeel::uiFont(kTextFontSize));
    text_.setMinimumHorizontalScale(1.0f);
    text_.setJustificationType(juce::Justification::topLeft);
    text_.setComponentID("knowledgeRowText");
    addAndMakeVisible(text_);
    why_.setInterceptsMouseClicks(false, false);
    why_.setFont(synth::theme::AppLookAndFeel::uiFont(kWhyFontSize));
    why_.setMinimumHorizontalScale(1.0f);
    why_.setJustificationType(juce::Justification::topLeft);
    why_.setBorderSize(juce::BorderSize<int>(0, text_.getBorderSize().getLeft(), 0, text_.getBorderSize().getRight()));
    why_.setComponentID("knowledgeRowWhy");
    addAndMakeVisible(why_);
    addAndMakeVisible(reachBadge_);
    addAndMakeVisible(sourceBadge_);
    reachBadge_.setInterceptsMouseClicks(false, false);
    sourceBadge_.setInterceptsMouseClicks(false, false);

    editButton_.setComponentID("knowledgeRowEdit");
    editButton_.setTooltip("Edit this note (Enter)");
    editButton_.onClick = [this] { beginEdit(); };
    addAndMakeVisible(editButton_);
    deleteButton_.setComponentID("knowledgeRowDelete");
    deleteButton_.setTooltip("Remove this note (Delete). Undo brings it back.");
    deleteButton_.onClick = [this] { store_.removeNote(noteId_); };
    addAndMakeVisible(deleteButton_);

    // Several lines: Enter is a new line, Cmd+Enter saves, Esc keeps the old text (NoteTextEditor).
    editor_.setComponentID("knowledgeRowEditor");
    editor_.setTitle("Note text");
    editor_.setTooltip("The note, up to 120 characters. Enter is a new line, " + NoteTextEditor::saveHint() + ".");
    editor_.onSave = [this] { saveEdit(); };
    editor_.onEscapeKey = [this] { endEdit(false); };
    editor_.onTextChange = [this] { editorTextChanged(); };
    addChildComponent(editor_);

    reachChip_.setComponentID("knowledgeRowReach");
    reachChip_.setClickingTogglesState(false);
    reachChip_.setTooltip("Where this note applies: every song, or only this one");
    reachChip_.onClick = [this] {
        editReach_ = editReach_ == Reach::Everywhere ? Reach::ThisSong : Reach::Everywhere;
        reachChip_.setButtonText(reachWord(editReach_));
        reachChip_.setTitle(juce::String("Applies to: ") + reachWord(editReach_));
    };
    addChildComponent(reachChip_);
    saveButton_.setButtonText("Save");
    saveButton_.setTitle("Save note");
    saveButton_.setTooltip("Save the note (" + NoteTextEditor::saveKeyText() + ")");
    saveButton_.setComponentID("knowledgeRowSave");
    saveButton_.onClick = [this] { saveEdit(); };
    addChildComponent(saveButton_);
    for (auto* b : {&reachChip_, &saveButton_}) {
        b->setWantsKeyboardFocus(true);
        b->setMouseClickGrabsKeyboardFocus(false);
    }
    // Reading order: the field, Save beside it, then the reach under it.
    setReadingFocusOrder({&editor_, &saveButton_, &reachChip_});

    hint_.setComponentID("knowledgeRowHint");
    hint_.setText(NoteTextEditor::saveHint(), juce::dontSendNotification);
    hint_.setFont(synth::theme::AppLookAndFeel::uiFont(kHintFontSize));
    hint_.setMinimumHorizontalScale(0.8f);
    hint_.setInterceptsMouseClicks(false, false);
    addChildComponent(hint_);
    counter_.setComponentID("knowledgeRowCounter");
    counter_.setFont(synth::theme::AppLookAndFeel::uiFont(kHintFontSize));
    counter_.setJustificationType(juce::Justification::centredRight);
    counter_.setInterceptsMouseClicks(false, false);
    addChildComponent(counter_);

    editFade_.snapTo(false);
    displayFade_.snapTo(true);
    counterFade_.snapTo(false);
    applyTheme();
}

KnowledgeCardRow::~KnowledgeCardRow() = default;

void KnowledgeCardRow::applyTheme() {
    const auto& c = synth::theme::themeOf(*this).colors;
    text_.setColour(juce::Label::textColourId, c.textPrimary);
    text_.setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    hint_.setColour(juce::Label::textColourId, c.textMuted);
    why_.setColour(juce::Label::textColourId, c.textMuted);
    editor_.setColour(juce::TextEditor::textColourId, c.textPrimary);
    editor_.setColour(juce::TextEditor::backgroundColourId, c.bg1);
    editor_.setColour(juce::TextEditor::outlineColourId, c.border);
    editor_.setColour(juce::TextEditor::focusedOutlineColourId, c.accent);
    editor_.setColour(juce::CaretComponent::caretColourId, c.accent);
    refreshCounter();
}

void KnowledgeCardRow::parentHierarchyChanged() { applyTheme(); }
void KnowledgeCardRow::lookAndFeelChanged() { applyTheme(); }

void KnowledgeCardRow::bind(const Note& note, bool animate) {
    shown_ = note;
    noteId_ = note.id;
    text_.setText(note.text, juce::dontSendNotification);
    why_.setText(note.why, juce::dontSendNotification);
    reachBadge_.setKind(reachKind(note.reach));
    sourceBadge_.setKind(sourceKind(note.source));
    switch_.setOn(note.enabled, animate);
    dimmed_ = !note.enabled;
    const juce::String reachName = reachWord(note.reach);
    const juce::String sourceName = juce::String(badgeText(sourceKind(note.source))).toLowerCase();
    const juce::String state = note.enabled ? "on" : "off";
    setTitle("Note: " + note.text.replace("\n", ", ") + ". " + reachName + ", " + sourceName + ", " + state);
    setDescription((note.why.isNotEmpty() ? "Why: " + note.why + ". " : juce::String()) + "Space switches it " +
                   juce::String(note.enabled ? "off" : "on") + ", Enter edits it, Delete removes it.");
    switch_.setTitle("Use this note");
    switch_.setTooltip("Switch this note on or off (Space)");
    editButton_.setTitle("Edit note");
    deleteButton_.setTitle("Remove note");
    setTooltip(wholeTextTooltip());
    if (!editing_) {
        editReach_ = note.reach;
        reachChip_.setButtonText(reachWord(note.reach));
    }
    if (width_ > 0)
        retarget(animate);
    repaint();
}

int KnowledgeCardRow::displayLines() const {
    return juce::jlimit(1, kMaxDisplayLines, uncappedLines(shown_.text, width_));
}

int KnowledgeCardRow::whyLines() const { return juce::jmin(kMaxWhyLines, uncappedWhyLines(shown_.why, width_)); }

int KnowledgeCardRow::displayHeight() const {
    return kLineOneTop + textBlockHeight(displayLines()) + whyBlockHeight(whyLines()) + kBadgeGap + kBadgeHeight +
           kDisplayBottom;
}

// The whole note, or the whole reason, when the row cannot show every line of it.
juce::String KnowledgeCardRow::wholeTextTooltip() const {
    juce::StringArray parts;
    if (uncappedLines(shown_.text, width_) > kMaxDisplayLines)
        parts.add(shown_.text);
    if (uncappedWhyLines(shown_.why, width_) > kMaxWhyLines)
        parts.add(shown_.why);
    return parts.joinIntoString("\n");
}

int KnowledgeCardRow::editHeight() const {
    const int lines = NoteTextEditor::linesFor(editor_.getText(), editorWidthFor(width_));
    return kEditorTop + NoteTextEditor::heightForLines(lines) + kEditGap + kChipHeight + kEditBottom;
}

// Where the row is heading: the height its text needs (one to three lines), or its editor's (one to four lines).
void KnowledgeCardRow::retarget(bool animate) {
    const int target = editing_ ? editHeight() : displayHeight();
    if (animate)
        height_.glideTo(target);
    else
        height_.snapTo(target);
}

void KnowledgeCardRow::layoutAt(int width, bool animate) {
    const bool first = width_ == 0;
    if (width == width_ && !first)
        return;
    width_ = width;
    setTooltip(wholeTextTooltip());
    retarget(animate && !first);
}

void KnowledgeCardRow::layoutDisplay(juce::Rectangle<int> content, int textHeight) {
    auto buttons = content.removeFromRight(kButtonsWidth);
    deleteButton_.setBounds(buttons.removeFromRight(kButtonSize).getX(), kSwitchTop, kButtonSize, kButtonSize);
    buttons.removeFromRight(2);
    editButton_.setBounds(buttons.getX(), kSwitchTop, kButtonSize, kButtonSize);
    content.removeFromRight(kTextRightGap);
    text_.setBounds(content.getX(), kLineOneTop, content.getWidth(), textHeight);
    const int whyHeight = whyBlockHeight(whyLines());
    why_.setBounds(content.getX(), text_.getBottom(), content.getWidth(), whyHeight);
    const int badgeTop = kLineOneTop + textHeight + whyHeight + kBadgeGap;
    int x = content.getX();
    reachBadge_.setBounds(x, badgeTop, badgeWidth(reachBadge_.getKind()), kBadgeHeight);
    x = reachBadge_.getRight() + 6;
    sourceBadge_.setBounds(x, badgeTop, badgeWidth(sourceBadge_.getKind()), kBadgeHeight);
}

void KnowledgeCardRow::resized() {
    auto area = getLocalBounds().reduced(kSidePad, 0);
    switch_.setBounds(area.getX(), kSwitchTop, SwitchGlide::kWidth, kButtonSize);
    area.removeFromLeft(SwitchGlide::kWidth + kSwitchGap);
    layoutDisplay(area, textBlockHeight(displayLines()));

    // The editor takes the height the row has left once the reach line is under it, so it grows and shrinks with the
    // row's glide.
    const int chrome = kEditorTop + kEditGap + kChipHeight + kEditBottom;
    const int editorHeight =
        juce::jlimit(NoteTextEditor::heightForLines(1), NoteTextEditor::heightForLines(NoteTextEditor::kMaxLines),
                     getHeight() - chrome);
    saveButton_.setBounds(area.getRight() - kSaveWidth, kEditorTop, kSaveWidth, kSaveHeight);
    editor_.setBounds(area.getX(), kEditorTop, area.getWidth() - kSaveWidth - 6, editorHeight);
    const int lineTwo = kEditorTop + editorHeight + kEditGap;
    reachChip_.setBounds(area.getX(), lineTwo, kChipWidth, kChipHeight);
    counter_.setBounds(area.getRight() - kCounterWidth, lineTwo, kCounterWidth, kChipHeight);
    const int hintX = reachChip_.getRight() + 8;
    hint_.setBounds(hintX, lineTwo, counter_.getX() - 4 - hintX, kChipHeight);
}

void KnowledgeCardRow::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    if (isMouseOver(true) && !editing_) {
        g.setColour(c.textPrimary.withAlpha(0.05f));
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2.0f, 1.0f), 6.0f);
    }
    g.setColour(c.border.withAlpha(0.45f));
    g.drawHorizontalLine(getHeight() - 1, 12.0f, (float)getWidth() - 12.0f);
}

void KnowledgeCardRow::paintOverChildren(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    if (dimmed_ && !editing_) {
        auto content = getLocalBounds().withTrimmedLeft(kSidePad + SwitchGlide::kWidth + 6);
        g.setColour(c.surface.withAlpha(1.0f - kDimAlpha));
        g.fillRect(content);
    }
    paintFocusRing(g, getLocalBounds().toFloat().reduced(1.5f, 1.0f), *this, 6.0f);
}

void KnowledgeCardRow::focusGained(FocusChangeType) {
    if (onFocused)
        onFocused(*this);
    repaint();
}

void KnowledgeCardRow::focusLost(FocusChangeType) { repaint(); }

// The count under the editor: it appears from kCounterFrom characters, and goes warm at the limit.
void KnowledgeCardRow::refreshCounter() {
    const auto& c = synth::theme::themeOf(*this).colors;
    const int length = editor_.getText().length();
    counter_.setText(juce::String(length) + "/" + juce::String(knowledge::kMaxNoteChars), juce::dontSendNotification);
    counter_.setTitle(juce::String(length) + " of " + juce::String(knowledge::kMaxNoteChars) + " characters");
    counter_.setColour(juce::Label::textColourId, length >= knowledge::kMaxNoteChars ? c.warning : c.textMuted);
    counterFade_.setShown(editing_ && length >= NoteTextEditor::kCounterFrom);
}

void KnowledgeCardRow::editorTextChanged() {
    saveButton_.setEnabled(knowledge::cleanNoteText(editor_.getText()).isNotEmpty());
    refreshCounter();
    retarget(true); // the row grows (or shrinks) with the lines, to four, then the editor scrolls
}

void KnowledgeCardRow::beginEdit() {
    if (editing_)
        return;
    editing_ = true;
    editReach_ = shown_.reach;
    reachChip_.setButtonText(reachWord(editReach_));
    reachChip_.setTitle(juce::String("Applies to: ") + reachWord(editReach_));
    editor_.setText(shown_.text, juce::dontSendNotification);
    saveButton_.setEnabled(knowledge::cleanNoteText(shown_.text).isNotEmpty());
    displayFade_.setShown(false);
    editFade_.setShown(true);
    refreshCounter();
    retarget(true);
    editor_.grabKeyboardFocus();
    editor_.moveCaretToEnd();
    repaint();
}

// Save writes the text and the reach as one change; a note left unchanged records nothing.
void KnowledgeCardRow::saveEdit() {
    if (!editing_)
        return;
    const auto clean = knowledge::cleanNoteText(editor_.getText());
    if (clean.isEmpty())
        return;
    const bool changed = clean != shown_.text || editReach_ != shown_.reach;
    endEdit(false);
    if (changed)
        store_.editNote(noteId_, clean, editReach_);
}

void KnowledgeCardRow::endEdit(bool save) {
    if (!editing_)
        return;
    if (save) {
        saveEdit();
        return;
    }
    editing_ = false;
    editFade_.setShown(false);
    displayFade_.setShown(true);
    counterFade_.setShown(false);
    retarget(true);
    grabKeyboardFocus();
    repaint();
}

bool KnowledgeCardRow::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown() || key.getModifiers().isAltDown())
        return false;
    if (key == juce::KeyPress::escapeKey) {
        if (editing_) {
            endEdit(false);
            return true;
        }
        if (onCloseCard)
            onCloseCard();
        return true;
    }
    if (editing_)
        return false;
    if (key == juce::KeyPress::spaceKey) {
        store_.setNoteEnabled(noteId_, !shown_.enabled);
        return true;
    }
    if (key == juce::KeyPress::returnKey) {
        beginEdit();
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
        store_.removeNote(noteId_);
        return true;
    }
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey) {
        if (onStep)
            onStep(*this, key == juce::KeyPress::upKey ? -1 : 1);
        return true;
    }
    return false;
}

} // namespace synth::ui
