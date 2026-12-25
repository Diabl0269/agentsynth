#pragma once

#include "SelectableChatText.h"
#include "WordReplyContext.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

/** One run of quoted words in a message's text, in characters of that text; `lit` while its chip or its sent quote is
 *  hovered or has the keys. */
struct WordMark {
    juce::Range<int> range;
    bool lit = false;
};

/** What a message bubble asks of the chat for its word replies; each is empty for a message without them. */
struct WordReplyHooks {
    std::function<void(juce::Range<int>)> onReplyTo;                ///< Words of this bubble's text were chosen.
    std::function<std::vector<WordMark>()> marks;                   ///< The marks on this bubble's text now.
    std::function<void(const wordreply::Item&, bool)> onQuoteHover; ///< A sent quote is hovered (true) or left.
};

/** What a message bubble offers the chat's word reply handling (the bubble inherits it). */
struct WordReplyTarget {
    virtual ~WordReplyTarget() = default;
    virtual std::int64_t wordMessageId() const = 0;
    /** Repaints the marks of this bubble's text. */
    virtual void refreshWordMarks() = 0;
    /** The bubble's text view, or null. */
    virtual SelectableChatText* wordText() = 0;
    /** The sent quotes of a user bubble, or null. */
    virtual juce::Component* wordSentList() = 0;
};

/**
 * Draws the marks over a message's text: a soft accent wash and an underline under each marked run, stronger while
 * lit. It sits above the text view, takes no mouse and asks its owner for the marks at every paint, so a rebuilt bubble
 * needs nothing handed over.
 */
class WordMarkOverlay : public juce::Component {
public:
    WordMarkOverlay(SelectableChatText& text, std::function<std::vector<WordMark>()> marks);
    void paint(juce::Graphics& g) override;

private:
    SelectableChatText& text_;
    std::function<std::vector<WordMark>()> marks_;
};

/**
 * The replies a sent message carries, above its own words: each quoted passage in the muted colour in double quotes
 * with its reply under it. Hovering a quote lights those words in the message they came from.
 */
class WordReplySentList : public juce::Component {
public:
    WordReplySentList(std::vector<wordreply::Item> items, std::function<void(const wordreply::Item&, bool)> onHover);

    /** The height this list needs at `width`. */
    int heightFor(int width) const;
    const std::vector<wordreply::Item>& items() const { return items_; }
    /** The pointer entering (index) or leaving (-1) a quote, as a mouse move would report it. */
    void hoverForTesting(int index) { setHovered(index); }
    /** The quote rows' bounds in this component, in order. */
    std::vector<juce::Rectangle<int>> quoteRows() const;

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override { setHovered(quoteAt(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setHovered(-1); }

private:
    static constexpr int kQuoteHeight = 16;
    static constexpr int kGap = 6;
    int replyHeight(const wordreply::Item& item, int width) const;
    int quoteAt(juce::Point<int> p) const;
    void setHovered(int index);

    std::vector<wordreply::Item> items_;
    std::function<void(const wordreply::Item&, bool)> onHover_;
    int hovered_ = -1;
};

} // namespace synth
