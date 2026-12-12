#include "WordReplyChips.h"
#include "CardActionRow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "WordReplyButtons.h"
#include "WordReplyContext.h"

namespace synth {

// Concern: the reply chips' look, their one-line fit and their motion. The chat decides which replies exist.

namespace {
constexpr int kTextPad = 8;
constexpr int kGlyphInset = 22; // the note glyph's room at the chip's left end
constexpr float kGlyphSize = 12.0f;
} // namespace

/** A chip that says when the pointer or the keys are on it, and draws its note glyph. */
class WordReplyChips::ChipButton : public juce::TextButton {
public:
    std::function<void()> onTouchChanged;
    bool touched() const { return over_ || hasKeyboardFocus(false); }
    void setOver(bool over) {
        over_ = over;
        if (onTouchChanged)
            onTouchChanged();
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        juce::TextButton::paintButton(g, highlighted, down);
        const auto& colours = synth::theme::themeOf(*this).colors;
        paintWordReplyNote(g, {6.0f, (static_cast<float>(getHeight()) - kGlyphSize) * 0.5f, kGlyphSize, kGlyphSize},
                           colours.textPrimary);
    }

private:
    void mouseEnter(const juce::MouseEvent& e) override {
        juce::TextButton::mouseEnter(e);
        setOver(true);
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::TextButton::mouseExit(e);
        setOver(false);
    }
    void focusGained(FocusChangeType t) override {
        juce::TextButton::focusGained(t);
        if (onTouchChanged)
            onTouchChanged();
    }
    void focusLost(FocusChangeType t) override {
        juce::TextButton::focusLost(t);
        if (onTouchChanged)
            onTouchChanged();
    }
    bool over_ = false;
};

struct WordReplyChips::Chip {
    ChipButton button;
    juce::String full; // the whole reply; the button shows it cut to fit
    std::unique_ptr<juce::Button> close = makeWordReplyButton(WordReplyButtonKind::Remove);
    bool closeOver = false;
    bool touched() const { return button.touched() || closeOver || close->hasKeyboardFocus(false); }
};

WordReplyChips::WordReplyChips() {
    setComponentID("aiWordReplies");
    setTitle("Replies to quoted words");
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setInterceptsMouseClicks(false, true);
    more_.setComponentID("aiWordRepliesMore");
    more_.setJustificationType(juce::Justification::centredLeft);
    more_.setInterceptsMouseClicks(false, false);
    addChildComponent(more_);
    fade_.onFrame = [this] {
        resized();
        if (onLayoutChanged)
            onLayoutChanged();
    };
    setVisible(false);
}

WordReplyChips::~WordReplyChips() = default;

void WordReplyChips::setEntries(const std::vector<Entry>& entries) {
    const bool wasShown = isShown();
    chips_.clear();
    lit_ = -1;
    for (size_t i = 0; i < entries.size(); ++i) {
        auto chip = std::make_unique<Chip>();
        const int index = (int)i;
        const auto text = wordreply::oneLine(entries[i].reply);
        chip->button.setComponentID("aiWordReplyChip");
        chip->full = text;
        chip->button.setButtonText(text);
        chip->button.setTitle("Reply on " + wordreply::oneLine(entries[i].quote));
        chip->button.setTooltip("\"" + wordreply::oneLine(entries[i].quote) + "\": " + text + " (Return edits it)");
        chip->button.setClickingTogglesState(false);
        chip->button.setWantsKeyboardFocus(true);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty, kGlyphInset - 4);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetRightProperty, kHeight - 4);
        chip->button.onClick = [this, index] {
            if (onOpen)
                onOpen(index);
        };
        chip->button.onTouchChanged = [this] { relight(); };
        chip->close->setComponentID("aiWordReplyRemove");
        chip->close->setTitle("Remove this reply");
        chip->close->setTooltip("Remove this reply");
        chip->close->setWantsKeyboardFocus(true);
        chip->close->onClick = [this, index] {
            if (onRemove)
                onRemove(index);
        };
        auto* raw = chip.get();
        chip->close->onStateChange = [this, raw] {
            raw->closeOver = raw->close->isOver();
            relight();
        };
        addAndMakeVisible(chip->button);
        addAndMakeVisible(*chip->close);
        chips_.push_back(std::move(chip));
    }
    applyColours();
    resized();
    if (chips_.empty())
        fade_.setShown(false);
    else if (!wasShown)
        fade_.setShown(true);
    if (onLayoutChanged)
        onLayoutChanged();
}

juce::Button& WordReplyChips::chip(int index) { return chips_[(size_t)index]->button; }

juce::Button& WordReplyChips::removeButton(int index) { return *chips_[(size_t)index]->close; }

int WordReplyChips::slotHeight() const {
    if (!isVisible())
        return 0;
    return juce::jmax(1, juce::roundToInt(static_cast<float>(kHeight + kGap) * fade_.progress()));
}

int WordReplyChips::minWidth() const {
    return chips_.empty() ? 0 : (int)chips_.size() * kMinChipWidth + ((int)chips_.size() - 1) * kChipGap;
}

int WordReplyChips::shownCount() const {
    int shown = 0;
    for (const auto& chip : chips_)
        shown += chip->button.isVisible() ? 1 : 0;
    return shown;
}

void WordReplyChips::hoverForTesting(int index, bool over) {
    if (index >= 0 && index < count())
        chips_[(size_t)index]->button.setOver(over);
}

void WordReplyChips::relight() {
    int now = -1;
    for (size_t i = 0; i < chips_.size() && now < 0; ++i)
        if (chips_[i]->touched())
            now = (int)i;
    if (now == lit_)
        return;
    lit_ = now;
    if (onLit)
        onLit(now);
}

void WordReplyChips::resized() {
    // One line, every chip the same height. Each chip is as wide as its words need; when the line is too short they
    // share it equally down to kMinChipWidth, and a chip that still cannot fit is left out and counted in "+n".
    const int slide = synth::ui::prefersReducedMotion()
                          ? 0
                          : juce::roundToInt(static_cast<float>(ReplyQuoteStrip::kSlide) * (1.0f - fade_.progress()));
    const int n = (int)chips_.size();
    const int fit = juce::jmax(0, (getWidth() + kChipGap) / (kMinChipWidth + kChipGap));
    const int shown = juce::jmin(n, juce::jmax(n > 0 ? 1 : 0, n > fit ? juce::jmax(0, fit - 1) : fit));
    const int moreWidth = shown < n ? 28 : 0;
    const int room = juce::jmax(0, getWidth() - moreWidth - (shown > 0 ? (shown - 1) * kChipGap : 0));
    std::vector<int> wide((size_t)shown);
    int total = 0;
    for (int i = 0; i < shown; ++i) {
        wide[(size_t)i] =
            synth::ui::cardactions::fitWidth(chips_[(size_t)i]->button, chips_[(size_t)i]->full, kTextPad, 40) +
            kGlyphInset + kHeight - kTextPad;
        total += wide[(size_t)i];
    }
    // Chips that fit are left at their own width; otherwise the longest give way first.
    for (int guard = 0; total > room && guard < 4096; ++guard) {
        int widest = 0;
        for (int i = 1; i < shown; ++i)
            if (wide[(size_t)i] > wide[(size_t)widest])
                widest = i;
        if (shown == 0 || wide[(size_t)widest] <= kMinChipWidth)
            break;
        --wide[(size_t)widest];
        --total;
    }
    int x = 0;
    for (int i = 0; i < n; ++i) {
        auto& chip = *chips_[(size_t)i];
        const bool drawn = i < shown;
        chip.button.setVisible(drawn);
        chip.close->setVisible(drawn);
        if (!drawn)
            continue;
        const int w = juce::jmin(wide[(size_t)i], juce::jmax(0, getWidth() - x));
        chip.button.setBounds(x, -slide, w, kHeight);
        chip.close->setBounds(x + w - kHeight, -slide, kHeight, kHeight);
        chip.button.setButtonText(synth::ui::cardactions::fitText(
            chip.button, chip.full, synth::theme::AppLookAndFeel::textButtonLabelArea(chip.button).getWidth()));
        x += w + kChipGap;
    }
    more_.setVisible(shown < n);
    more_.setText("+" + juce::String(n - shown), juce::dontSendNotification);
    more_.setBounds(x, -slide, juce::jmax(0, getWidth() - x), kHeight);
}

void WordReplyChips::applyColours() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto& chip : chips_)
        synth::ui::cardactions::applyChipStyle(chip->button, colours);
    more_.setColour(juce::Label::textColourId, colours.textMuted);
}

} // namespace synth
