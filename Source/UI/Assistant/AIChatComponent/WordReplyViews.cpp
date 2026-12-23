#include "WordReplyViews.h"
#include "UI/Assistant/ChatPalette.h"

namespace synth {

// Concern: the two views a word reply leaves in the chat's messages -- the marks over the quoted words and the quotes
// above a sent reply -- and how they look.

namespace {
constexpr float kWash = 0.16f;
constexpr float kWashLit = 0.38f;
constexpr float kUnderline = 0.7f;

juce::Font quoteFont() { return juce::Font(juce::FontOptions(11.0f, juce::Font::italic)); }
juce::Font replyFont() { return juce::Font(juce::FontOptions(13.0f)); }

juce::String quoted(const juce::String& words) { return "\"" + wordreply::oneLine(words) + "\""; }

juce::TextLayout layoutReply(const wordreply::Item& item, int width, juce::Colour colour) {
    juce::AttributedString text;
    text.append(item.reply, replyFont(), colour);
    text.setWordWrap(juce::AttributedString::byWord);
    juce::TextLayout layout;
    layout.createLayout(text, (float)juce::jmax(1, width));
    return layout;
}
} // namespace

WordMarkOverlay::WordMarkOverlay(SelectableChatText& text, std::function<std::vector<WordMark>()> marks)
    : text_(text)
    , marks_(std::move(marks)) {
    setInterceptsMouseClicks(false, false);
    setComponentID("chatWordMarks");
}

void WordMarkOverlay::paint(juce::Graphics& g) {
    if (!marks_)
        return;
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    const int length = text_.getTotalNumChars();
    for (const auto& mark : marks_()) {
        const auto range = mark.range.getIntersectionWith({0, length});
        if (range.isEmpty())
            continue;
        const auto rects = text_.getTextBounds(range);
        for (const auto& r : rects) {
            const auto box = r.toFloat().translated((float)text_.getX(), (float)text_.getY());
            g.setColour(accent.withAlpha(mark.lit ? kWashLit : kWash));
            g.fillRoundedRectangle(box, 2.0f);
            g.setColour(accent.withAlpha(mark.lit ? 1.0f : kUnderline));
            g.fillRect(box.getX(), box.getBottom() - (mark.lit ? 2.0f : 1.0f), box.getWidth(), mark.lit ? 2.0f : 1.0f);
        }
    }
}

WordReplySentList::WordReplySentList(std::vector<wordreply::Item> items,
                                     std::function<void(const wordreply::Item&, bool)> onHover)
    : items_(std::move(items))
    , onHover_(std::move(onHover)) {
    setComponentID("chatSentWordReplies");
    setTitle("Replies to quoted words");
    juce::StringArray lines;
    for (const auto& item : items_)
        lines.add(quoted(item.quote) + ": " + item.reply);
    setDescription(lines.joinIntoString("; "));
}

int WordReplySentList::replyHeight(const wordreply::Item& item, int width) const {
    return juce::jmax(16, (int)std::ceil(layoutReply(item, width, juce::Colours::white).getHeight()));
}

int WordReplySentList::heightFor(int width) const {
    int height = 0;
    for (const auto& item : items_)
        height += kQuoteHeight + replyHeight(item, width) + kGap;
    return juce::jmax(0, height - kGap);
}

std::vector<juce::Rectangle<int>> WordReplySentList::quoteRows() const {
    std::vector<juce::Rectangle<int>> rows;
    int y = 0;
    for (const auto& item : items_) {
        rows.emplace_back(0, y, getWidth(), kQuoteHeight);
        y += kQuoteHeight + replyHeight(item, getWidth()) + kGap;
    }
    return rows;
}

int WordReplySentList::quoteAt(juce::Point<int> p) const {
    const auto rows = quoteRows();
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].contains(p))
            return (int)i;
    return -1;
}

void WordReplySentList::setHovered(int index) {
    if (index == hovered_)
        return;
    const int before = hovered_;
    hovered_ = index;
    if (onHover_) {
        if (before >= 0)
            onHover_(items_[(size_t)before], false);
        if (index >= 0)
            onHover_(items_[(size_t)index], true);
    }
    repaint();
}

void WordReplySentList::paint(juce::Graphics& g) {
    const auto palette = synth::ui::chatPaletteFor(*this);
    const auto& colours = synth::theme::themeOf(*this).colors;
    const auto rows = quoteRows();
    for (size_t i = 0; i < items_.size(); ++i) {
        const bool lit = (int)i == hovered_;
        g.setColour(lit ? colours.accent : palette.mutedText);
        g.setFont(quoteFont());
        g.drawText(quoted(items_[i].quote), rows[i].withTrimmedLeft(2), juce::Justification::centredLeft, true);
        auto layout = layoutReply(items_[i], getWidth(), colours.textPrimary);
        layout.draw(g, juce::Rectangle<float>(0.0f, (float)rows[i].getBottom(), (float)getWidth(),
                                              (float)replyHeight(items_[i], getWidth())));
    }
}

} // namespace synth
