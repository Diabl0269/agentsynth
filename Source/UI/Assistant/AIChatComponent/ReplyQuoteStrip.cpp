#include "ReplyQuoteStrip.h"
#include "CardActionRow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"

namespace synth {

// Concern: the reply quote strip's own look and motion. The chat decides when it shows and what it says.

ReplyQuoteStrip::ReplyQuoteStrip()
    : close_(makeWordReplyButton(WordReplyButtonKind::Remove)) {
    setComponentID("aiReplyQuote");
    setTitle("Replying to a card");
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setInterceptsMouseClicks(false, true);

    chip_.setComponentID("aiReplyQuoteChip");
    chip_.setClickingTogglesState(false);
    chip_.setInterceptsMouseClicks(false, false);
    chip_.setWantsKeyboardFocus(false);
    // No glyph on the left, so a small inset there leaves the words the same room on both sides.
    chip_.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty, 4);
    chip_.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetRightProperty, kHeight - 4);
    addAndMakeVisible(chip_);

    close_->setComponentID("aiReplyQuoteClose");
    close_->setTitle("Stop replying");
    close_->setTooltip("Stop replying to this card (Esc)");
    close_->setWantsKeyboardFocus(true);
    close_->addKeyListener(&removeKeys_);
    close_->onClick = [this] {
        if (onClose)
            onClose();
    };
    addAndMakeVisible(*close_);

    fade_.onFrame = [this] {
        resized();
        if (onLayoutChanged)
            onLayoutChanged();
    };
    setVisible(false);
}

ReplyQuoteStrip::~ReplyQuoteStrip() { close_->removeKeyListener(&removeKeys_); }

void ReplyQuoteStrip::show(const juce::String& cardTitle) {
    const juce::String text = "Replying to " + cardTitle;
    const bool wasShown = isShown();
    text_ = text;
    title_ = cardTitle;
    chip_.setTooltip(text + ": your next message builds on this card");
    chip_.setButtonText(text);
    chip_.setTitle(text);
    applyColours();
    resized();
    if (!wasShown)
        fade_.setShown(true);
    if (onLayoutChanged)
        onLayoutChanged();
}

void ReplyQuoteStrip::hide() {
    fade_.setShown(false);
    if (onLayoutChanged)
        onLayoutChanged();
}

int ReplyQuoteStrip::slotHeight() const {
    if (!isVisible())
        return 0;
    return juce::jmax(1, juce::roundToInt(static_cast<float>(kHeight + kGap) * fade_.progress()));
}

int ReplyQuoteStrip::preferredWidth() const {
    constexpr int kTextPad = 8;
    return synth::ui::cardactions::fitWidth(chip_, text_, kTextPad, 40) + kHeight;
}

void ReplyQuoteStrip::resized() {
    // The chip slides down into place while the strip fades in (the fade alone under Reduce Motion); the strip is cut
    // to its slot, so a chip still on its way is clipped, not drawn over the rows around it.
    const int slide = synth::ui::prefersReducedMotion()
                          ? 0
                          : juce::roundToInt(static_cast<float>(kSlide) * (1.0f - fade_.progress()));
    // One chip: the x sits inside its right end, and the chip's text is centred in what is left of it.
    const int chipWidth = juce::jmin(getWidth(), preferredWidth());
    chip_.setBounds(0, -slide, juce::jmax(0, chipWidth), kHeight);
    close_->setBounds(chipRemoveBounds(chip_.getBounds()));
    const int room = synth::theme::AppLookAndFeel::textButtonLabelArea(chip_).getWidth();
    auto label = synth::ui::cardactions::fitText(chip_, text_, room);
    if (label != text_ && title_.isNotEmpty())
        label = synth::ui::cardactions::fitText(chip_, title_, room); // cut: the card's name, not "Replying to ..."
    chip_.setButtonText(label);
}

void ReplyQuoteStrip::applyColours() { synth::theme::applyChipStyle(chip_, synth::theme::themeOf(*this).colors); }

} // namespace synth
