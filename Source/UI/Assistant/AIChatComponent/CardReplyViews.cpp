#include "CardReplyViews.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"

namespace synth {

// Concern: the small views of replying on a card that sit inside a message bubble: the corner Reply button with its
// hover and focus reveal, the "On top of" link on an answer, and the quote line of a user bubble.

CardReplyCorner::CardReplyCorner(juce::Component& bubble, juce::Component& card, std::function<void()> onPress)
    : bubble_(bubble)
    , card_(card) {
    button_.setComponentID("aiCardReply");
    button_.setTitle("Reply to this card");
    button_.setTooltip("Reply: ask on top of this card");
    button_.setWantsKeyboardFocus(true);
    button_.onClick = std::move(onPress);
    button_.setAlpha(0.0f);
    button_.setInterceptsMouseClicks(false, false);
    bubble_.addAndMakeVisible(button_);
    card_.addMouseListener(this, true);
    button_.addMouseListener(this, false);
}

CardReplyCorner::~CardReplyCorner() {
    anim_.stop();
    card_.removeMouseListener(this);
    button_.removeMouseListener(this);
}

void CardReplyCorner::place() {
    const auto card = card_.getBounds();
    button_.setBounds(card.getRight() - kInset - kSize, card.getY() + kInset, kSize, kSize);
    button_.toFront(false);
}

// The pointer reads through PointerState (test mode's synthetic pointer), and only counts inside the viewport, so a
// card scrolled half under the title bar is not hovered through it.
bool CardReplyCorner::pointerOverCard() const {
    if (!bubble_.isVisible() || !card_.isVisible())
        return false;
    if (auto* viewport = bubble_.findParentComponentOfClass<juce::Viewport>();
        viewport != nullptr && !viewport->getLocalBounds().contains(synth::ui::pointerIn(*viewport)))
        return false;
    return card_.getBounds().contains(synth::ui::pointerIn(bubble_));
}

void CardReplyCorner::refresh() {
    const bool keys = card_.hasKeyboardFocus(true) || button_.hasKeyboardFocus(false);
    setRevealed(keys || pointerOverCard());
}

void CardReplyCorner::setRevealed(bool revealed) {
    if (revealed == revealed_)
        return;
    revealed_ = revealed;
    button_.setInterceptsMouseClicks(revealed, revealed);
    const float from = button_.getAlpha();
    const float to = revealed ? 1.0f : 0.0f;
    if (!synth::ui::FadeVisibility::canAnimateIn(&bubble_)) {
        anim_.stop();
        button_.setAlpha(to);
        return;
    }
    anim_.start(
        updater_, synth::ui::motionMs(revealed ? 160.0 : 110.0, 80.0), [](float t) { return t; },
        [this, from, to](float t) { button_.setAlpha(from + (to - from) * t); }, [this, to] { button_.setAlpha(to); });
}

OnTopOfRow::OnTopOfRow(const juce::String& cardTitle, std::function<void(bool)> onHover, std::function<void()> onPress)
    : link_(cardTitle, juce::Justification::centredLeft, synth::ui::TextLinkRole::Link) {
    setComponentID("aiOnTopOf");
    setInterceptsMouseClicks(false, true);
    label_.setText("On top of:", juce::dontSendNotification);
    label_.setFont(juce::Font(juce::FontOptions(synth::ui::kTextLinkFontHeight)));
    label_.setBorderSize(juce::BorderSize<int>(0));
    label_.setMinimumHorizontalScale(1.0f);
    label_.setInterceptsMouseClicks(false, false);
    label_.setColour(juce::Label::textColourId, synth::ui::chatPaletteFor(*this).mutedText);
    addAndMakeVisible(label_);

    link_.setComponentID("aiOnTopOfLink");
    link_.setTitle("Show the card this builds on");
    link_.setDescription(cardTitle);
    link_.setTooltip("Show the card this builds on");
    link_.setWantsKeyboardFocus(true);
    link_.onClick = std::move(onPress);
    watch_.onHover = std::move(onHover);
    link_.addMouseListener(&watch_, false);
    addAndMakeVisible(link_);
}

void OnTopOfRow::resized() {
    auto b = getLocalBounds();
    const int labelWidth =
        juce::roundToInt(juce::GlyphArrangement::getStringWidth(label_.getFont(), label_.getText())) + 4;
    label_.setBounds(b.removeFromLeft(labelWidth));
    link_.setBounds(b.removeFromLeft(juce::jmin(b.getWidth(), link_.getIdealWidth())));
}

ReplyQuoteLine::ReplyQuoteLine(const juce::String& cardTitle)
    : title_(cardTitle) {
    setComponentID("aiReplyQuoteLine");
    setInterceptsMouseClicks(false, false);
    setTitle("In reply to " + cardTitle);
}

void ReplyQuoteLine::paint(juce::Graphics& g) {
    constexpr int kGlyph = 12;
    const auto colour = synth::ui::chatPaletteFor(*this).mutedText;
    auto b = getLocalBounds();
    synth::theme::paintGlyph(g, synth::theme::Glyph::Reply, b.removeFromLeft(kGlyph).toFloat(), colour);
    b.removeFromLeft(4);
    g.setColour(colour);
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawFittedText(title_, b, juce::Justification::centredLeft, 1);
}

} // namespace synth
