#include "Suggested.h"

#include "UI/Theme/ReadableText.h"

namespace synth::ui {

namespace {
constexpr float kInkAccentShare = 0.55f;
constexpr float kDotRing = 1.5f;
constexpr int kRowSidePad = 14;
constexpr int kCountSlot = 34; // the dot, a gap and up to three digits

class SuggestedMenuRow final : public juce::PopupMenu::CustomComponent {
public:
    explicit SuggestedMenuRow(SuggestedRow row)
        : juce::PopupMenu::CustomComponent(true)
        , row_(std::move(row)) {
        setInterceptsMouseClicks(false, false);
    }
    ~SuggestedMenuRow() override {
        if (hot_ && row_.hot)
            row_.hot(false);
    }

    void getIdealSize(int& width, int& height) override {
        getLookAndFeel().getIdealPopupMenuItemSize(row_.text, false, -1, width, height);
        width += kCountSlot;
    }

    // The menu repaints a row when its highlight comes or goes, by pointer and by arrow key alike.
    void paint(juce::Graphics& g) override {
        const bool highlighted = isItemHighlighted() && row_.enabled;
        // juce insets a custom row by the menu's border; painting over it lines the text up with native rows.
        const auto area = getLocalBounds().expanded(getLookAndFeel().getPopupMenuBorderSize(), 0);
        getLookAndFeel().drawPopupMenuItem(g, area, false, row_.enabled, highlighted, row_.ticked, false, row_.text, {},
                                           nullptr, nullptr);
        if (row_.count > 0 || row_.suggested)
            paintCount(g);
        if (highlighted != hot_) {
            hot_ = highlighted;
            if (row_.hot)
                row_.hot(hot_);
        }
    }

private:
    void paintCount(juce::Graphics& g) const {
        const auto& c = synth::theme::themeOf(*this).colors;
        auto slot = getLocalBounds().withTrimmedRight(kRowSidePad).removeFromRight(kCountSlot - kRowSidePad + 10);
        g.setColour(c.accent);
        g.fillEllipse(juce::Rectangle<float>(kSuggestedDotSize, kSuggestedDotSize)
                          .withPosition((float)slot.getX(), (float)slot.getCentreY() - kSuggestedDotSize * 0.5f));
        if (row_.count == 0)
            return;
        g.setColour(c.textPrimary);
        g.setFont(juce::Font(juce::FontOptions(13.0f)));
        g.drawText(juce::String(row_.count), slot, juce::Justification::centredRight, false);
    }

    SuggestedRow row_;
    bool hot_ = false;
};
} // namespace

juce::Colour suggestedInk(const synth::theme::Theme& theme, juce::Colour fill, juce::Colour plain, float amount) {
    const auto lit = synth::theme::nudgeToReadable(
        theme.colors.textPrimary.interpolatedWith(theme.colors.accent, kInkAccentShare), {fill});
    return plain.interpolatedWith(lit, juce::jlimit(0.0f, 1.0f, amount));
}

void paintSuggestedDot(juce::Graphics& g, juce::Rectangle<float> chip, const synth::theme::Theme& theme, float amount,
                       bool on, juce::Colour ink) {
    if (amount <= 0.0f || chip.isEmpty())
        return;
    const auto dot = juce::Rectangle<float>(kSuggestedDotSize, kSuggestedDotSize)
                         .withPosition(chip.getRight() + 2.0f - kSuggestedDotSize, chip.getY() - 2.0f);
    g.setColour(theme.colors.surface.withMultipliedAlpha(amount));
    g.fillEllipse(dot.expanded(kDotRing));
    g.setColour((on ? ink : theme.colors.accent).withMultipliedAlpha(amount));
    g.fillEllipse(dot);
}

void addSuggestedMenuRow(juce::PopupMenu& menu, int itemId, SuggestedRow row, std::function<void()> action) {
    juce::PopupMenu::Item item;
    item.itemID = itemId;
    item.isEnabled = row.enabled;
    item.text = row.count > 0
                    ? row.text + ", suggested, " + juce::String(row.count) + (row.count == 1 ? " note" : " notes")
                    : row.text + (row.suggested ? ", suggested" : "");
    item.isTicked = row.ticked;
    item.action = std::move(action);
    item.customComponent = new SuggestedMenuRow(std::move(row));
    menu.addItem(std::move(item));
}

} // namespace synth::ui
