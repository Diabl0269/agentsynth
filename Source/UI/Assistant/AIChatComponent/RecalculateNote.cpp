#include "RecalculateNote.h"
#include "CardActionRow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/TextFit.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

// Concern: what the note about an edit made meanwhile looks like. When it shows and what Recalculate does live in
// AIChatComponentEditWatch.cpp.

namespace {
constexpr int kPadX = 10;
constexpr int kPadY = 8;
constexpr int kNoteGap = 6;
constexpr int kRow = synth::ui::cardactions::kButtonHeight;
constexpr int kDotsGap = 8;
constexpr int kEditorSlack = 2; // the text editor keeps 2 px free at its right edge
constexpr float kRadius = 8.0f;

juce::String& lastSaid() {
    static juce::String words;
    return words;
}
} // namespace

RecalculateNote::RecalculateNote() {
    setComponentID("recalculateNote");
    addAndMakeVisible(text_);
    text_.setTabStop(false);
    text_.setComponentID("recalculateNoteText");
    text_.setAccessible(false); // the note's own title says it
    addChildComponent(button_);
    button_.setComponentID("recalculateButton");
    button_.setTitle("Recalculate");
    button_.setTooltip("Ask the same thing again with the project as it is now");
    button_.onClick = [this] {
        // onClick can be invoked on a button that is hidden (a test, a script), so the guard is here.
        if (offers() && onRecalculate)
            onRecalculate();
    };
    addChildComponent(price_);
    price_.setComponentID("recalculatePrice");
    price_.setFont(juce::Font(11.0f));
    price_.setBorderSize(juce::BorderSize<int>(0));
    price_.setMinimumHorizontalScale(1.0f);
    addChildComponent(dots_);
}

RecalculateNote::~RecalculateNote() { dots_.stopPulse(updater_); }

juce::Font RecalculateNote::font() const {
    return kind_ == Kind::unusable ? juce::Font(12.0f, juce::Font::bold) : juce::Font(12.0f);
}

void RecalculateNote::setContent(Kind kind, const juce::String& line, const juce::String& price,
                                 const juce::String& priceTooltip) {
    kind_ = kind;
    line_ = line;
    text_.setMessage(line, font(), text_.findColour(juce::TextEditor::textColourId));
    setTitle(line);
    button_.setVisible(offers());
    button_.setWantsKeyboardFocus(offers());
    button_.setDescription(price);
    price_.setVisible(offers() && price.isNotEmpty());
    price_.setText(price, juce::dontSendNotification);
    price_.setTitle(price);
    price_.setTooltip(priceTooltip);
    const bool working = kind == Kind::recalculating;
    dots_.setVisible(working);
    if (working)
        dots_.startPulse(updater_);
    else
        dots_.stopPulse(updater_);
    resized();
    repaint();
}

void RecalculateNote::setColours(const synth::theme::Colors& c) {
    fill_ = c.surface;
    border_ = kind_ == Kind::unusable ? c.warning.withAlpha(0.6f) : c.border;
    text_.setTextColour(kind_ == Kind::waiting || kind_ == Kind::recalculating ? c.textMuted : c.textPrimary);
    price_.setColour(juce::Label::textColourId, c.textMuted);
    button_.setColour(juce::TextButton::buttonColourId, c.accent);
    button_.setColour(juce::TextButton::textColourOffId, synth::theme::readableTextOn(c.accent, c.textPrimary));
    repaint();
}

void RecalculateNote::announce(const juce::String& text) {
    lastSaid() = text;
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

juce::String RecalculateNote::lastAnnouncementForTest() { return lastSaid(); }

int RecalculateNote::slideFor(float progress) {
    return synth::ui::prefersReducedMotion() ? 0 : juce::roundToInt((1.0f - progress) * (float)kSlide);
}

int RecalculateNote::textHeight(int width) const {
    const int dots = kind_ == Kind::recalculating ? dots_.getWidth() + kDotsGap : 0;
    return synth::ui::wrappedTextHeight(font(), line_, juce::jmax(40, width - 2 * kPadX - dots - kEditorSlack));
}

int RecalculateNote::heightFor(int width) const {
    return 2 * kPadY + textHeight(width) + (offers() ? kNoteGap + kRow : 0);
}

void RecalculateNote::resized() {
    auto b = getLocalBounds().reduced(kPadX, kPadY);
    auto top = b.removeFromTop(textHeight(getWidth()));
    if (kind_ == Kind::recalculating) {
        dots_.setTopLeftPosition(top.getX(), top.getY() + (top.getHeight() - dots_.getHeight()) / 2);
        top.removeFromLeft(dots_.getWidth() + kDotsGap);
    }
    text_.setBounds(top);
    b.removeFromTop(kNoteGap);
    auto row = b.withHeight(kRow);
    button_.setBounds(row.removeFromLeft(synth::ui::cardactions::fitWidth(button_, 10, 64)));
    row.removeFromLeft(kNoteGap + 2);
    price_.setBounds(row);
}

void RecalculateNote::paint(juce::Graphics& g) {
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(fill_);
    g.fillRoundedRectangle(box, kRadius);
    g.setColour(border_);
    g.drawRoundedRectangle(box, kRadius, 1.0f);
}

std::unique_ptr<juce::AccessibilityHandler> RecalculateNote::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

} // namespace synth
