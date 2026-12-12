#pragma once

#include "AIChatComponent.h"
#include "CardReplyContext.h"
#include "ReplyQuoteStrip.h"

namespace synth {

/** What a message bubble asks of the chat for its reply views; each is empty for a message without them. */
struct CardReplyHooks {
    std::function<void()> onReply;           ///< Reply was pressed on this bubble's card.
    std::function<void(bool)> onTargetHover; ///< The "On top of" link is hovered (true) or left (false).
    std::function<void()> onTargetClick;     ///< The "On top of" link was pressed.
};

/** What a message bubble offers the chat's reply handling (the bubble inherits it). */
struct CardReplyTarget {
    virtual ~CardReplyTarget() = default;
    virtual std::int64_t replyMessageId() const = 0;
    virtual void setCardLit(bool lit) = 0;
    /** The y of the card's top edge in the bubble's own coordinates. */
    virtual int cardHeadY() const = 0;
    /** Reads the pointer and the keyboard focus again for the corner Reply button (what a mouse move does). */
    virtual void refreshReply() = 0;
    /** The corner Reply button, or null; its clear/shown state is `replyRevealed()`. */
    virtual juce::Button* replyButton() const = 0;
    virtual bool replyRevealed() const = 0;
    /** The quote line of a user bubble, or the "On top of" row of an answer; null for neither. */
    virtual juce::Component* replyTopRow() const = 0;
    /** The card the bubble shows, or null. */
    virtual juce::Component* replyCard() const = 0;
};

/**
 * Replying on an AI card (docs/ai/chat-component.md#reply-on-a-card): the quote above the request field, the card it
 * names, and what the request carries. Every anchor is a message id (MessageData::id), never an index: a notice
 * erased between two messages shifts every index after it. Routing reads only the user's own words; the context block
 * (CardReplyContext.h) is added when the text goes to the model and never before.
 */
struct AIChatComponent::CardReply {
    explicit CardReply(AIChatComponent& owner);
    ~CardReply();

    /** Whether `m` is a card a reply can be asked on top of (an edit plan, a waiting or built song). */
    static bool isTarget(const MessageData& m);
    /** What `m`'s card calls itself: "Edit plan · 2 changes", or the song's name. */
    static juce::String titleOf(const MessageData& m);
    /** The card's title and one line of what it holds, for the context block. */
    static cardreply::Quote quoteOf(const MessageData& m);

    /** The index of the message with `id` in the chat, or -1. */
    int indexOf(std::int64_t id) const;

    /** Starts replying to the card of message `id` (replacing a quote already showing) and puts the keys in the box. */
    void begin(std::int64_t id);
    /** Drops the quote; false when none was showing. */
    bool drop();
    /** A new or restored chat: no quote, no anchor, nothing lit. */
    void clear();
    std::int64_t quoted() const noexcept { return quoteId; }

    /** The next request is asked on top of message `id` (0 for none, or when it is gone). */
    void setAnchor(std::int64_t id);
    std::int64_t anchorId() const noexcept { return anchor; }
    /** The text that goes to the model for `userText`: the context block of the anchored card first, when there is one.
     */
    juce::String modelText(const juce::String& userText);
    /** The index of the anchored song plan when it is still waiting to be built, else -1. */
    int anchoredWaitingPlan() const;
    /** Marks `m` (a user message or its answer) as asked on top of the anchor. */
    void stamp(MessageData& m) const;

    /** The reply views of the bubble for `m`. */
    CardReplyHooks hooksFor(const MessageData& m);
    bool isLit(std::int64_t id) const noexcept { return id != 0 && (id == quoteId || id == hoverLit); }
    /** Lights the quoted card and the card an "On top of" link is over. */
    void syncLit();
    /** Scrolls the chat so the head of message `id`'s card is in view. */
    void showCard(std::int64_t id);

    /** The height the chat reserves above the request box for the quote strip, and putting the strip there. */
    int slotHeight() const { return strip->slotHeight(); }
    void placeStrip(juce::Rectangle<int> area) { strip->setBounds(area); }

    /** The id and quote title of the message at `index` (tests). */
    std::int64_t idAt(size_t index) const { return chat.messages[index].id; }
    juce::String replyTitleAt(size_t index) const { return chat.messages[index].replyTitle; }
    /** The bubble of message `id`, or null. */
    CardReplyTarget* targetFor(std::int64_t id) const;

    /** Test mode: the quote showing, the card lit and the text the last request carried to the model. */
    juce::String quoteText() const { return strip->isShown() ? strip->text() : juce::String(); }
    juce::String litTitle() const;
    const juce::String& lastModelText() const noexcept { return lastModel; }

    AIChatComponent& chat;
    std::unique_ptr<ReplyQuoteStrip> strip;

private:
    std::int64_t quoteId = 0;
    std::int64_t anchor = 0;
    std::int64_t hoverLit = 0;
    juce::String lastModel;
};

} // namespace synth
