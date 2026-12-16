#include "ChatChipRow.h"
#include "CardActionRow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include "WordReplyButtons.h"

namespace synth {

// Concern: the chips' look, their keys and their motion. The chat decides which chips exist and where each goes.

namespace {
constexpr int kTextPad = 8;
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
    places_.clear();
    hidden_ = 0;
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
        chip->button.getProperties().set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty, kHeight - 4);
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
        chip->button.addAndMakeVisible(*chip->close); // a child of the chip: the x sits inside it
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

int ChatChipRow::naturalWidth(const Chip& chip) const {
    return synth::ui::cardactions::fitWidth(chip.button, chip.full, kTextPad, 40) + 2 * kHeight - kTextPad;
}

std::vector<int> ChatChipRow::chipWidths() const {
    std::vector<int> widths;
    for (const auto& chip : chips_)
        widths.push_back(naturalWidth(*chip));
    return widths;
}

void ChatChipRow::setLayout(std::vector<juce::Rectangle<int>> chips, juce::Rectangle<int> more, int hidden) {
    places_ = std::move(chips);
    morePlace_ = more;
    hidden_ = hidden;
    resized();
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
    const int slide = synth::ui::prefersReducedMotion()
                          ? 0
                          : juce::roundToInt(static_cast<float>(ReplyQuoteStrip::kSlide) * (1.0f - fade_.progress()));
    for (size_t i = 0; i < chips_.size(); ++i) {
        auto& chip = *chips_[i];
        const auto place = i < places_.size() ? places_[i] : juce::Rectangle<int>();
        const bool drawn = !place.isEmpty();
        chip.button.setVisible(drawn);
        chip.close->setVisible(drawn);
        if (!drawn)
            continue;
        chip.button.setBounds(place.translated(0, -slide));
        chip.close->setBounds(place.getWidth() - kHeight, 0, kHeight, kHeight);
        chip.button.setButtonText(synth::ui::cardactions::fitText(
            chip.button, chip.full, synth::theme::AppLookAndFeel::textButtonLabelArea(chip.button).getWidth()));
    }
    more_.setVisible(hidden_ > 0);
    more_.setText("+" + juce::String(hidden_), juce::dontSendNotification);
    more_.setBounds(morePlace_.translated(0, -slide));
}

void ChatChipRow::applyColours() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto& chip : chips_)
        synth::theme::applyChipStyle(chip->button, colours);
    more_.setColour(juce::Label::textColourId, colours.textMuted);
}

} // namespace synth
