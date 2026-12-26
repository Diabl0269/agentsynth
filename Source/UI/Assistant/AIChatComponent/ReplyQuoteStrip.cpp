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

ReplyQuoteStrip::~ReplyQuoteStrip() {
    changeAnim_.stop(updater_);
    close_->removeKeyListener(&removeKeys_);
}

void ReplyQuoteStrip::show(const juce::String& cardTitle) {
    const juce::String text = "Replying to " + cardTitle;
    const bool wasShown = isShown();
    text_ = text;
    title_ = cardTitle;
    chip_.setTooltip(text + ": your next message builds on this card");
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
    const int width = juce::jlimit(0, juce::jmax(0, preferredWidth()), room_ > 0 ? room_ : getWidth());
    if (const auto label = labelFor(width); width != toWidth_ || label != chip_.getButtonText())
        changeTo(width, label);
    chip_.setBounds(0, -slide, chipWidth(), kHeight);
    chip_.setWordsProgress(change_);
    close_->setBounds(chipRemoveBounds(chip_.getBounds()));
}

juce::String ReplyQuoteStrip::labelFor(int width) {
    const int room = synth::theme::AppLookAndFeel::textButtonLabelArea(chip_, width).getWidth();
    const auto label = synth::ui::cardactions::fitText(chip_, text_, room);
    return label != text_ && title_.isNotEmpty()
               ? synth::ui::cardactions::fitText(chip_, title_, room) // cut: the card's name, not "Replying to ..."
               : label;
}

void ReplyQuoteStrip::place(juce::Rectangle<int> area) {
    room_ = area.getWidth();
    resized(); // settles where the chip is heading, so the bounds below hold it on the way there
    setBounds(area.withWidth(juce::jmax(area.getWidth(), chipWidth())));
}

// The strip's own fade covers its first appearance; after that the chip has to move by itself.
void ReplyQuoteStrip::changeTo(int width, const juce::String& label) {
    fromWidth_ = synth::ui::prefersReducedMotion() ? width : chipWidth();
    toWidth_ = width;
    chip_.changeWords(label, width);
    changeAnim_.stop(updater_);
    const double ms = synth::ui::motionMs(synth::ui::FadeVisibility::kFadeInMs, synth::ui::FadeVisibility::kReducedMs);
    if (ms <= 0.0 || fade_.progress() < 1.0f || !synth::ui::FadeVisibility::canAnimateIn(getParentComponent())) {
        change_ = 1.0f;
        return;
    }
    change_ = 0.0f;
    changeAnim_.start(
        updater_, ms, synth::ui::easeOutCubic,
        [this](float t) {
            change_ = t;
            resized();
        },
        [this] { land(); });
}

void ReplyQuoteStrip::land() {
    change_ = 1.0f;
    resized();
    if (onLayoutChanged)
        onLayoutChanged(); // a chip that shrank gives its room back
}

void ReplyQuoteStrip::stepChangeForTesting(float progress) {
    changeAnim_.stop(updater_);
    change_ = progress;
    if (progress >= 1.0f)
        land();
    else
        resized();
}

void ReplyQuoteStrip::applyColours() { synth::theme::applyChipStyle(chip_, synth::theme::themeOf(*this).colors); }

} // namespace synth
