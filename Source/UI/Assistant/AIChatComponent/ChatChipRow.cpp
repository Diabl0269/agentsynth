#include "ChatChipRow.h"
#include "CardActionRow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "WordReplyButtons.h"

namespace synth {

// Concern: the chips' look, their one-line fit, their keys and their motion. The chat decides which chips exist.

namespace {
constexpr int kTextPad = 8;
constexpr int kGlyphInset = 22; // the glyph's room at the chip's left end
constexpr float kGlyphSize = 12.0f;
} // namespace

/** A chip that says when the pointer or the keys are on it, and draws its row's glyph. */
class ChatChipRow::ChipButton : public juce::TextButton {
public:
    std::function<void()> onTouchChanged;
    std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> glyph;
    bool touched() const { return over_ || hasKeyboardFocus(false); }
    void setOver(bool over) {
        over_ = over;
        if (onTouchChanged)
            onTouchChanged();
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        juce::TextButton::paintButton(g, highlighted, down);
        if (glyph)
            glyph(g, {6.0f, (static_cast<float>(getHeight()) - kGlyphSize) * 0.5f, kGlyphSize, kGlyphSize},
                  synth::theme::themeOf(*this).colors.textPrimary);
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

struct ChatChipRow::Chip {
    explicit Chip(std::function<void()> remove)
        : keys(std::move(remove)) {}
    ChipButton button;
    juce::String full; // the whole words; the button shows them cut to fit
    std::unique_ptr<juce::Button> close = makeWordReplyButton(WordReplyButtonKind::Remove);
    ChipRemoveKeys keys;
    bool closeOver = false;
    bool touched() const { return button.touched() || closeOver || close->hasKeyboardFocus(false); }
};

ChatChipRow::ChatChipRow(Look look)
    : look_(std::move(look)) {
    setComponentID(look_.rowId);
    setTitle(look_.rowTitle);
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setInterceptsMouseClicks(false, true);
    more_.setComponentID(look_.moreId);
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

ChatChipRow::~ChatChipRow() { dropChips(); }

void ChatChipRow::dropChips() {
    // Deleting the chip that holds the keys hands them to a sibling, whose focus and hover callbacks walk chips_: take
    // the chips out of chips_ and quiet them first, so nothing walks a chip that is being destroyed.
    auto old = std::move(chips_);
    chips_.clear();
    lit_ = -1;
    for (auto& chip : old) {
        chip->button.removeKeyListener(&chip->keys);
        chip->close->removeKeyListener(&chip->keys);
        chip->button.onTouchChanged = nullptr;
        chip->close->onStateChange = nullptr;
    }
    old.clear();
}

void ChatChipRow::apply(Chip& chip, const Entry& entry) {
    chip.full = entry.text;
    chip.button.setButtonText(entry.text);
    chip.button.setTitle(entry.title);
    chip.button.setTooltip(entry.tooltip);
}

void ChatChipRow::setEntries(const std::vector<Entry>& entries) {
    const bool wasShown = isShown();
    if (entries.size() == chips_.size() && !chips_.empty()) {
        // The same chips with other words (a selection that changed): change them in place, so a chip holding the keys
        // keeps them and nothing fades.
        for (size_t i = 0; i < entries.size(); ++i)
            apply(*chips_[i], entries[i]);
        resized();
        return;
    }
    dropChips();
    for (size_t i = 0; i < entries.size(); ++i) {
        const int index = (int)i;
        auto chip = std::make_unique<Chip>([this, index] {
            if (onRemove)
                onRemove(index);
        });
        chip->button.setComponentID(look_.chipId);
        apply(*chip, entries[i]);
        chip->button.glyph = look_.glyph;
        chip->button.setClickingTogglesState(false);
        chip->button.setWantsKeyboardFocus(true);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty,
                                         look_.glyph ? kGlyphInset - 4 : kTextPad);
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetRightProperty, kHeight - 4);
        chip->button.onClick = [this, index] {
            if (onOpen)
                onOpen(index);
        };
        chip->button.onTouchChanged = [this] { relight(); };
        chip->button.addKeyListener(&chip->keys);
        chip->close->setComponentID(look_.removeId);
        chip->close->setTitle(look_.removeTitle);
        chip->close->setTooltip(look_.removeTitle);
        chip->close->setWantsKeyboardFocus(true);
        chip->close->addKeyListener(&chip->keys);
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

juce::Button& ChatChipRow::chip(int index) { return chips_[(size_t)index]->button; }

juce::Button& ChatChipRow::removeButton(int index) { return *chips_[(size_t)index]->close; }

int ChatChipRow::slotHeight() const {
    if (!isVisible())
        return 0;
    return juce::jmax(1, juce::roundToInt(static_cast<float>(kHeight + kGap) * fade_.progress()));
}

int ChatChipRow::minWidth() const {
    // The narrowest the row can show itself at: one chip at its narrowest and the "+n" count for the rest. Less than
    // that and a chip would be cut below its narrowest (to an empty "..."), so the chat never gives the row less.
    if (chips_.empty())
        return 0;
    return kMinChipWidth + (chips_.size() > 1 ? kChipGap + kMoreWidth : 0);
}

int ChatChipRow::naturalWidth(const Chip& chip) const {
    return synth::ui::cardactions::fitWidth(chip.button, chip.full, kTextPad, 40) +
           (look_.glyph ? kGlyphInset : kTextPad) + kHeight - kTextPad;
}

int ChatChipRow::preferredWidth() const {
    int total = 0;
    for (const auto& chip : chips_)
        total += naturalWidth(*chip);
    return chips_.empty() ? 0 : total + ((int)chips_.size() - 1) * kChipGap;
}

int ChatChipRow::shownCount() const {
    int shown = 0;
    for (const auto& chip : chips_)
        shown += chip->button.isVisible() ? 1 : 0;
    return shown;
}

bool ChatChipRow::focusChip(int index) {
    if (index < 0 || index >= count() || !chips_[(size_t)index]->button.isVisible())
        return false;
    chips_[(size_t)index]->button.grabKeyboardFocus();
    return true;
}

juce::String ChatChipRow::texts() const {
    juce::StringArray all;
    for (const auto& chip : chips_)
        all.add(chip->full);
    return all.joinIntoString(" | ");
}

void ChatChipRow::hoverForTesting(int index, bool over) {
    if (index >= 0 && index < count())
        chips_[(size_t)index]->button.setOver(over);
}

void ChatChipRow::relight() {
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

void ChatChipRow::resized() {
    // One line, every chip the same height. Each chip is as wide as its words need; when the line is too short they
    // share it equally down to kMinChipWidth, and a chip that still cannot fit is left out and counted in "+n".
    const int slide = synth::ui::prefersReducedMotion()
                          ? 0
                          : juce::roundToInt(static_cast<float>(ReplyQuoteStrip::kSlide) * (1.0f - fade_.progress()));
    const int n = (int)chips_.size();
    const int fit = juce::jmax(0, (getWidth() + kChipGap) / (kMinChipWidth + kChipGap));
    const int shown = juce::jmin(n, juce::jmax(n > 0 ? 1 : 0, n > fit ? juce::jmax(0, fit - 1) : fit));
    const int moreWidth = shown < n ? kMoreWidth : 0;
    const int room = juce::jmax(0, getWidth() - moreWidth - (shown > 0 ? (shown - 1) * kChipGap : 0));
    std::vector<int> wide((size_t)shown);
    int total = 0;
    for (int i = 0; i < shown; ++i) {
        wide[(size_t)i] = naturalWidth(*chips_[(size_t)i]);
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

void ChatChipRow::applyColours() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto& chip : chips_)
        synth::ui::cardactions::applyChipStyle(chip->button, colours);
    more_.setColour(juce::Label::textColourId, colours.textMuted);
}

} // namespace synth
