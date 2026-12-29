#include "WordReplyBox.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "WordReplyButtons.h"
#include "WordReplyContext.h"

namespace synth {

// Concern: the reply box's own controls and keys. The chat decides what adding and sending do.

namespace {
constexpr int kPad = 8;
constexpr int kQuoteHeight = 18;
constexpr int kBoxRowHeight = 28;
constexpr int kButton = 28;
} // namespace

/** The reply field: Cmd+C with nothing selected copies the quoted words. */
class WordReplyBox::ReplyField : public juce::TextEditor {
public:
    explicit ReplyField(const juce::String& quote)
        : quote_(quote) {}
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0) && getHighlightedRegion().isEmpty()) {
            juce::SystemClipboard::copyTextToClipboard(quote_);
            return true;
        }
        return juce::TextEditor::keyPressed(key);
    }

private:
    juce::String quote_;
};

WordReplyBox::WordReplyBox(const juce::String& quote, const juce::String& reply)
    : quote_(quote)
    , fieldHolder_(std::make_unique<ReplyField>(quote))
    , field_(*fieldHolder_)
    , add_(makeWordReplyButton(WordReplyButtonKind::Add))
    , send_(makeWordReplyButton(WordReplyButtonKind::Send)) {
    setComponentID("aiWordReplyBox");
    setTitle("Reply to highlighted words");
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setSize(kWidth, kHeight);

    quoteLabel_.setComponentID("aiWordReplyBoxQuote");
    quoteLabel_.setText("\"" + wordreply::oneLine(quote) + "\"", juce::dontSendNotification);
    quoteLabel_.setFont(juce::Font(juce::FontOptions(12.0f, juce::Font::italic)));
    quoteLabel_.setMinimumHorizontalScale(1.0f);
    quoteLabel_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
    quoteLabel_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(quoteLabel_);

    field_.setComponentID("aiWordReplyBoxField");
    field_.setMultiLine(false);
    field_.setReturnKeyStartsNewLine(false);
    field_.setTextToShowWhenEmpty("Reply to this...", synth::theme::themeOf(*this).colors.textMuted);
    field_.setTitle("Reply to the highlighted words");
    field_.setTooltip("Type your reply (Return sends it now)");
    field_.setText(reply, juce::dontSendNotification);
    field_.onReturnKey = [this] {
        if (field_.getText().trim().isNotEmpty() && onSend)
            onSend(field_.getText().trim());
    };
    field_.onTextChange = [this] { refreshEnabled(); };
    addAndMakeVisible(field_);

    add_->setComponentID("aiWordReplyAdd");
    add_->setTitle("Add to message");
    add_->setTooltip("Add to message: keep this reply and write more");
    add_->onClick = [this] {
        if (field_.getText().trim().isNotEmpty() && onAdd)
            onAdd(field_.getText().trim());
    };
    addAndMakeVisible(*add_);

    send_->setComponentID("aiWordReplySend");
    send_->setTitle("Send now");
    send_->setTooltip("Send now (Return)");
    send_->onClick = [this] { field_.onReturnKey(); };
    addAndMakeVisible(*send_);
    refreshEnabled();
}

juce::Button& WordReplyBox::addButton() { return *add_; }
juce::Button& WordReplyBox::sendButton() { return *send_; }

WordReplyBox::~WordReplyBox() {
    if (onGone)
        onGone();
}

void WordReplyBox::refreshEnabled() {
    const bool any = field_.getText().trim().isNotEmpty();
    add_->setEnabled(any);
    send_->setEnabled(any);
}

void WordReplyBox::resized() {
    auto b = getLocalBounds().reduced(kPad);
    quoteLabel_.setBounds(b.removeFromTop(kQuoteHeight));
    b.removeFromTop(4);
    auto row = b.removeFromTop(kBoxRowHeight);
    send_->setBounds(row.removeFromRight(kButton));
    row.removeFromRight(4);
    add_->setBounds(row.removeFromRight(kButton));
    row.removeFromRight(6);
    field_.setBounds(row);
}

void WordReplyBox::lookAndFeelChanged() {
    const auto muted = synth::theme::themeOf(*this).colors.textMuted;
    quoteLabel_.setColour(juce::Label::textColourId, muted);
    field_.setTextToShowWhenEmpty("Reply to this...", muted);
}

void WordReplyBox::parentHierarchyChanged() {
    // Opened in its own window: the keys go straight to the field, so the reply can be typed at once.
    if (getParentComponent() != nullptr && isShowing())
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<WordReplyBox>(this)] {
            if (safe != nullptr && safe->isShowing())
                safe->field_.grabKeyboardFocus();
        });
}

} // namespace synth
