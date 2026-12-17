#include "EditVersionViews.h"
#include "CardActionRow.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/ButtonStyles.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

namespace {

// The same measure as AIChatComponent::computeWrappedTextHeight, so an editor wraps where the bubble's text does.
int wrappedTextHeight(const juce::Font& font, const juce::String& text, int width) {
    if (text.isEmpty())
        return (int)std::ceil(font.getHeight());
    juce::GlyphArrangement ga;
    ga.addJustifiedText(font, text, 0.0f, 0.0f, (float)juce::jmax(20, width), juce::Justification::left);
    return juce::jmax((int)std::ceil(font.getHeight()), (int)std::ceil(ga.getBoundingBox(0, -1, true).getHeight())) + 2;
}

} // namespace

// Concern: the views of editing a sent message inside its user bubble: the pencil in the corner, the version switcher,
// the in-place editor and the question about the work done after the message.

namespace {
constexpr int kVersionGap = 4;
constexpr int kIndentX = 6;
constexpr int kIndentY = 4;
juce::Font versionTitleFont() { return juce::Font(13.0f, juce::Font::bold); }
juce::Font versionBodyFont() { return juce::Font(12.0f); }
juce::Font noteFont() { return juce::Font(11.0f); }
juce::Font messageFont() { return juce::Label().getFont(); }
} // namespace

EditField::EditField() {
    setComponentID("aiEditField");
    setMultiLine(true, true);
    setReturnKeyStartsNewLine(false);
    setScrollbarsShown(false);
    setIndents(kIndentX, kIndentY);
    setTitle("Edit message");
    setTooltip("Edit this message: Return sends it again, Shift+Return adds a line, Esc cancels");
    setFont(messageFont());
}

bool EditField::keyPressed(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (key.isKeyCode(juce::KeyPress::returnKey) && mods.isShiftDown() && !mods.isCommandDown() && !mods.isAltDown()) {
        insertTextAtCaret("\n");
        return true;
    }
    return juce::TextEditor::keyPressed(key);
}

// ---------------------------------------------------------------------------------------------------------------

void EditQuestionCard::Rows::set(const std::vector<EditQuestionRow>& rows) {
    rows_ = rows;
    repaint();
}

void EditQuestionCard::Rows::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    int y = 0;
    for (const auto& row : rows_) {
        auto line = juce::Rectangle<int>(0, y, getWidth(), kRowHeight);
        y += kRowHeight;
        const juce::Font bold(12.0f, juce::Font::bold);
        const int whoWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(bold, row.who)) + 8;
        g.setFont(bold);
        g.setColour(colours.textPrimary);
        g.drawText(row.who, line.removeFromLeft(whoWidth), juce::Justification::centredLeft, true);
        g.setFont(versionBodyFont());
        g.setColour(colours.textMuted);
        g.drawText(row.what, line, juce::Justification::centredLeft, true);
    }
}

EditQuestionCard::EditQuestionCard() {
    setComponentID("aiEditQuestion");
    setTitle("You did more after this message");
    for (auto* text : {&title_, &dim_}) {
        addAndMakeVisible(*text);
        text->setTabStop(false);
    }
    title_.setMessage("You did more after this message", versionTitleFont(), juce::Colours::white);
    dimText_ = "Ask below keeps it all. Go back saves it as version 1.";
    dim_.setMessage(dimText_, versionBodyFont(), juce::Colours::white);
    addAndMakeVisible(rows_);
    rows_.setInterceptsMouseClicks(false, false);

    addAndMakeVisible(goBack_);
    goBack_.setComponentID("aiEditGoBack");
    goBack_.setButtonText("Go back and redo");
    goBack_.setTitle("Go back and redo");
    goBack_.setTooltip("Put the project back as it was before this message, keep the old wording and what came after "
                       "as version 1, and send the new wording");
    goBack_.onClick = [this] {
        if (onGoBack)
            onGoBack();
    };
    addAndMakeVisible(askBelow_);
    askBelow_.setComponentID("aiEditAskBelow");
    askBelow_.setButtonText("Ask below");
    askBelow_.setTitle("Ask below");
    askBelow_.setTooltip("Keep everything as it is and send the new wording as a new message below");
    askBelow_.onClick = [this] {
        if (onAskBelow)
            onAskBelow();
    };
    fade_.onFrame = [this] {
        if (onLayoutChanged)
            onLayoutChanged();
    };
    fade_.onHidden = [this] {
        if (auto done = std::move(closed_))
            done();
    };
    setVisible(false);
}

void EditQuestionCard::setRows(const std::vector<EditQuestionRow>& rows) {
    rows_.set(rows);
    juce::String spoken = title_.getText();
    for (const auto& row : rows)
        spoken << ". " << row.who << " " << row.what;
    setDescription(spoken + ". " + dimText_);
}

void EditQuestionCard::setGoBackEnabled(bool enabled, const juce::String& reason) {
    goBack_.setEnabled(enabled);
    if (!enabled && reason.isNotEmpty())
        goBack_.setTooltip(reason);
}

void EditQuestionCard::applyColours(const juce::Component& themed) {
    const auto& c = synth::theme::themeOf(themed).colors;
    title_.setTextColour(c.textPrimary);
    dim_.setTextColour(c.textMuted);
    synth::theme::applyOutlinedStyle(goBack_, c);
    askBelow_.setColour(juce::TextButton::buttonColourId, c.accent);
    askBelow_.setColour(juce::TextButton::textColourOffId, synth::theme::readableTextOn(c.accent, c.textPrimary));
}

int EditQuestionCard::heightFor(int width) const {
    const int textWidth = juce::jmax(40, width - 2);
    return 18 + rows_.height() + kVersionGap + wrappedTextHeight(versionBodyFont(), dimText_, textWidth) + kVersionGap +
           synth::ui::cardactions::kRowHeight;
}

void EditQuestionCard::focusAskBelow() {
    if (isShowing())
        askBelow_.grabKeyboardFocus();
}

void EditQuestionCard::reveal() { fade_.setShown(true); }
void EditQuestionCard::snapShown() { fade_.snapTo(true); }

void EditQuestionCard::closeAnimated(std::function<void()> done) {
    closed_ = done;
    fade_.setShown(false);
    if (!fade_.isFading())
        if (auto d = std::move(closed_))
            d();
}

void EditQuestionCard::resized() {
    auto b = getLocalBounds();
    const int textWidth = juce::jmax(40, b.getWidth() - 2);
    title_.setBounds(b.removeFromTop(18));
    rows_.setBounds(b.removeFromTop(rows_.height()));
    b.removeFromTop(kVersionGap);
    dim_.setBounds(b.removeFromTop(wrappedTextHeight(versionBodyFont(), dimText_, textWidth)));
    b.removeFromTop(kVersionGap);
    using synth::ui::cardactions::fitWidth;
    synth::ui::cardactions::Row row;
    row.middle = &goBack_;
    row.middleWidth = fitWidth(goBack_, 10);
    row.primary = &askBelow_;
    row.primaryWidth = fitWidth(askBelow_, 10, 64);
    synth::ui::cardactions::layout(b.removeFromTop(synth::ui::cardactions::kRowHeight), row);
}

bool EditQuestionCard::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::escapeKey) {
        if (onCancel)
            onCancel();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey) && !key.getModifiers().isAnyModifierKeyDown()) {
        if (onAskBelow)
            onAskBelow();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------

bool VersionSwitcher::ArrowKeys::keyPressed(const juce::KeyPress& key, juce::Component*) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (key.isKeyCode(juce::KeyPress::leftKey)) {
        step(-1);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::rightKey)) {
        step(+1);
        return true;
    }
    return false;
}

VersionSwitcher::VersionSwitcher(int count, int shown, std::function<void(int)> onStep, bool enabled) {
    setComponentID("aiVersionSwitcher");
    setInterceptsMouseClicks(false, true);
    const auto where = juce::String(shown + 1) + " / " + juce::String(count);
    setTitle("Version " + juce::String(shown + 1) + " of " + juce::String(count));
    prev_.setComponentID("aiVersionPrev");
    prev_.setTitle("Previous version");
    prev_.setTooltip("Show the previous version of this message (Left)");
    next_.setComponentID("aiVersionNext");
    next_.setTitle("Next version");
    next_.setTooltip("Show the next version of this message (Right)");
    for (auto* arrow : {&prev_, &next_}) {
        arrow->setWantsKeyboardFocus(true);
        addAndMakeVisible(*arrow);
        arrow->addKeyListener(&keys_);
    }
    prev_.setEnabled(enabled && shown > 0);
    next_.setEnabled(enabled && shown + 1 < count);
    keys_.step = [this, onStep](int delta) {
        if ((delta < 0 ? prev_ : next_).isEnabled())
            onStep(delta);
    };
    prev_.onClick = [onStep] { onStep(-1); };
    next_.onClick = [onStep] { onStep(+1); };
    label_.setComponentID("aiVersionLabel");
    label_.setText(where, juce::dontSendNotification);
    label_.setFont(noteFont());
    label_.setJustificationType(juce::Justification::centred);
    label_.setMinimumHorizontalScale(1.0f);
    label_.setBorderSize(juce::BorderSize<int>(0));
    label_.setInterceptsMouseClicks(false, false);
    label_.setTitle(getTitle());
    addAndMakeVisible(label_);
    applyColours(*this);
}

void VersionSwitcher::applyColours(const juce::Component& themed) {
    label_.setColour(juce::Label::textColourId, synth::ui::chatPaletteFor(themed).mutedText);
}

int VersionSwitcher::idealWidth() const {
    return kArrowWidth * 2 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(noteFont(), label_.getText())) + 8;
}

void VersionSwitcher::resized() {
    auto b = getLocalBounds();
    prev_.setBounds(b.removeFromLeft(kArrowWidth));
    next_.setBounds(b.removeFromRight(kArrowWidth));
    label_.setBounds(b);
}

// ---------------------------------------------------------------------------------------------------------------

VersionSwapFade::VersionSwapFade(juce::Image was)
    : was_(std::move(was)) {
    setComponentID("aiVersionSwapFade");
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
}

void VersionSwapFade::start() {
    setVisible(true);
    out_.setShown(false);
}

// ---------------------------------------------------------------------------------------------------------------

UserEditViews::UserEditViews(juce::Component& bubble, EditBubbleSpec spec)
    : bubble_(bubble)
    , spec_(std::move(spec)) {
    pencil_.setComponentID("aiEditPencil");
    pencil_.setTitle("Edit message");
    pencil_.setTooltip(spec_.enabled ? "Edit this message (Up in an empty field edits your last one)"
                                     : spec_.disabledReason);
    pencil_.setWantsKeyboardFocus(true);
    pencil_.setEnabled(spec_.enabled && !spec_.editing);
    pencil_.onClick = [this] {
        if (spec_.onPencil)
            spec_.onPencil();
    };
    pencil_.setAlpha(0.0f);
    pencil_.setInterceptsMouseClicks(false, false);
    bubble_.addAndMakeVisible(pencil_);
    bubble_.addMouseListener(this, true);

    if (spec_.versionCount > 1) {
        switcher_ = std::make_unique<VersionSwitcher>(spec_.versionCount, spec_.shown, spec_.onStep, spec_.enabled);
        bubble_.addAndMakeVisible(*switcher_);
    }
    note_.setComponentID("aiVersionNote");
    note_.setText("Project unchanged: this version's project copy is from an earlier session",
                  juce::dontSendNotification);
    note_.setFont(noteFont());
    note_.setMinimumHorizontalScale(1.0f);
    note_.setBorderSize(juce::BorderSize<int>(0));
    note_.setJustificationType(juce::Justification::topRight);
    note_.setInterceptsMouseClicks(false, false);
    note_.setColour(juce::Label::textColourId, synth::ui::chatPaletteFor(bubble_).mutedText);
    note_.setVisible(spec_.projectNote);
    bubble_.addChildComponent(note_);

    field_.setText(spec_.draft, juce::dontSendNotification);
    field_.moveCaretToEnd();
    field_.onTextChange = [this] {
        if (spec_.onDraft)
            spec_.onDraft(field_.getText());
        layoutChanged();
    };
    field_.onReturnKey = [this] {
        if (spec_.onSubmit)
            spec_.onSubmit(field_.getText());
    };
    field_.onEscapeKey = [this] {
        if (spec_.onCancel)
            spec_.onCancel();
    };
    field_.setVisible(spec_.editing);
    bubble_.addChildComponent(field_);

    question_.setRows(spec_.rows);
    question_.setGoBackEnabled(spec_.goBackEnabled, spec_.goBackReason);
    question_.applyColours(bubble_);
    question_.onLayoutChanged = [this] { layoutChanged(); };
    question_.onAskBelow = spec_.onAskBelow;
    question_.onGoBack = spec_.onGoBack;
    question_.onCancel = [this] {
        question_.closeAnimated([this] {
            if (spec_.onCancel)
                spec_.onCancel();
        });
    };
    bubble_.addChildComponent(question_);
    if (spec_.asking && !spec_.askFresh)
        question_.snapShown();
}

UserEditViews::~UserEditViews() {
    anim_.stop();
    bubble_.removeMouseListener(this);
}

bool UserEditViews::pointerOverBubble() const {
    if (!bubble_.isVisible())
        return false;
    if (auto* viewport = bubble_.findParentComponentOfClass<juce::Viewport>();
        viewport != nullptr && !viewport->getLocalBounds().contains(synth::ui::pointerIn(*viewport)))
        return false;
    return bubble_.getLocalBounds().contains(synth::ui::pointerIn(bubble_));
}

void UserEditViews::refresh() {
    const bool keys = pencil_.hasKeyboardFocus(false) || (switcher_ && switcher_->hasKeyboardFocus(true));
    setRevealed(!spec_.editing && (keys || pointerOverBubble()));
}

void UserEditViews::setRevealed(bool revealed) {
    if (revealed == revealed_)
        return;
    revealed_ = revealed;
    pencil_.setInterceptsMouseClicks(revealed, revealed);
    const float from = pencil_.getAlpha();
    const float to = revealed ? 1.0f : 0.0f;
    if (!synth::ui::FadeVisibility::canAnimateIn(&bubble_)) {
        anim_.stop();
        pencil_.setAlpha(to);
        return;
    }
    anim_.start(
        updater_, synth::ui::motionMs(revealed ? 160.0 : 110.0, 80.0), [](float t) { return t; },
        [this, from, to](float t) { pencil_.setAlpha(from + (to - from) * t); }, [this, to] { pencil_.setAlpha(to); });
}

void UserEditViews::placeHeader() {
    const int right = bubble_.getWidth() - 2 - kInset;
    pencil_.setBounds(right - kPencilSize, kInset, kPencilSize, kPencilSize);
    pencil_.toFront(false);
    if (switcher_) {
        const int w = switcher_->idealWidth();
        switcher_->setBounds(pencil_.getX() - kVersionGap - w, kInset + (kPencilSize - VersionSwitcher::kHeight) / 2, w,
                             VersionSwitcher::kHeight);
        switcher_->toFront(false);
    }
}

int UserEditViews::noteHeight(int width) const {
    return spec_.projectNote ? wrappedTextHeight(noteFont(), note_.getText(), width) + kVersionGap : 0;
}

int UserEditViews::editorHeight(int width) const {
    if (!spec_.editing)
        return 0;
    const int inner = juce::jmax(40, width - 2 * kIndentX - 4);
    return wrappedTextHeight(messageFont(), field_.getText(), inner) + 2 * kIndentY + 4;
}

int UserEditViews::questionHeight(int width) const {
    if (!spec_.asking)
        return 0;
    return juce::roundToInt((float)(question_.heightFor(width) + kVersionGap) * question_.shownAmount());
}

int UserEditViews::extraHeight(int width) const {
    return noteHeight(width) + editorHeight(width) + questionHeight(width);
}

void UserEditViews::placeNote(juce::Rectangle<int>& area) {
    const int h = noteHeight(area.getWidth());
    note_.setVisible(spec_.projectNote);
    if (h > 0)
        note_.setBounds(area.removeFromTop(h).withTrimmedBottom(kVersionGap));
}

void UserEditViews::placeEditor(juce::Rectangle<int>& area) {
    field_.setVisible(spec_.editing);
    if (spec_.editing)
        field_.setBounds(area.removeFromTop(editorHeight(area.getWidth())));
}

void UserEditViews::placeQuestion(juce::Rectangle<int>& area) {
    if (!spec_.asking)
        return;
    const int slot = questionHeight(area.getWidth());
    const int height = question_.heightFor(area.getWidth());
    auto room = area.removeFromBottom(slot);
    question_.setBounds(room.getX(), room.getY() + kVersionGap, room.getWidth(), height);
}

} // namespace synth
