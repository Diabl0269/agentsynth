#pragma once

#include "AIChatComponent.h"
#include "AIChatComponentCardReply.h"
#include "ChatChipFlow.h"
#include "ChatChipRow.h"
#include "WordReplyBox.h"
#include "WordReplyContext.h"
#include "WordReplyViews.h"

namespace synth {

/**
 * Replying to highlighted words (docs/ai/chat-component.md#reply-on-words): the box that opens beside the words, the
 * chips above the request field, the marks over the quoted words and what a request carries. Every anchor is a message
 * id (MessageData::id) with a character range, never an index: a notice erased between two messages shifts every
 * index after it. Routing reads only the user's own words (the replies and the request field); the block of quotes
 * (WordReplyContext.h) is added when the text goes to the model and never before.
 */
struct AIChatComponent::WordReplies {
    explicit WordReplies(AIChatComponent& owner);
    ~WordReplies();

    /** Opens the box for the words `range` of message `id` (or for chip `editIndex`, to change its reply). Nothing for
     *  a range with no words or a message that is gone. */
    void openBox(std::int64_t id, juce::Range<int> range, int editIndex = -1);
    bool boxOpen() const noexcept { return boxOpen_; }
    /** Closes the box; false when none was open. */
    bool closeBox();
    /** The box on screen, or null. */
    WordReplyBox* box() const { return content_.getComponent(); }

    /** Adds a reply as a chip and marks its words; `editIndex` replaces that chip instead. */
    void add(wordreply::Item item, int editIndex = -1);
    void remove(int index);
    /** A new or restored chat: no chips, no marks, nothing in flight. */
    void clear();
    int chipCount() const { return (int)chips_.size(); }
    const wordreply::Item& chipAt(int index) const { return chips_[(size_t)index]; }
    bool hasChips() const { return !chips_.empty(); }

    /** Sends one reply alone, now, as a message of its own; the other chips stay. False when a request is out. */
    bool sendAlone(const wordreply::Item& item, int editIndex = -1);
    /** Takes the chips for the message about to go with `field`: they leave the row and the marks go. Returns what
     *  routing reads: the replies, then `field`. */
    juce::String armChips(const juce::String& field);
    /** Puts back what an earlier message carried (Try again, a sign-in that went through); null for none. */
    void arm(const std::shared_ptr<const wordreply::Sent>& sent);
    /** The armed replies become the ones the request now going out carries. */
    void beginRequest();
    /** What the request in flight carries, for a notice to keep; null for no replies. */
    std::shared_ptr<const wordreply::Sent> snapshot() const;
    /** The words the user bubble holds: only what was typed when replies go with it, else `routing`. */
    juce::String bubbleText(const juce::String& routing) const;
    /** Marks `m` (the user message just added) with the replies it carries. */
    void stamp(AIChatComponent::MessageData& m) const;
    /** The text that goes to the model for the request in flight: any card block, then the quotes, then the words. */
    juce::String modelText(const juce::String& routing);
    const juce::String& lastModelText() const noexcept { return lastModel_; }

    /** The word reply views of the bubble for `m`. */
    WordReplyHooks hooksFor(const AIChatComponent::MessageData& m);
    /** The marks on message `id`'s text now. */
    std::vector<WordMark> marksFor(std::int64_t id) const;
    void refreshMarks();

    /** The height the chat reserves above the request box for the card quote and the chips, and placing them. */
    /** The height the chat reserves above the request box for the quote and every chip, laid out `width` wide: one or
     *  two rows, eased from one to the other. */
    int slotHeight(int width);
    void placeRow(juce::Rectangle<int> area);

    /** Test mode: what the box, the chips and the marks show. */
    juce::String boxQuote() const { return box() != nullptr ? box()->quote() : juce::String(); }
    juce::String litQuote() const;
    juce::String chipTexts() const;
    /** The chat's messages (tests). */
    auto& messagesForTesting() { return chat.messages; }
    int markedCount() const { return (int)chips_.size(); }

    AIChatComponent& chat;
    std::unique_ptr<ChatChipRow> chipRow;

private:
    chipflow::Plan flow(int width) const;
    void easeRows(int rows);
    float extraRows_ = 0.0f; // rows past the first, as drawn now
    float rowsTarget_ = 0.0f;
    synth::ui::AnimationDriver rowsAnim_;
    struct Lit {
        std::int64_t id = 0;
        juce::Range<int> range;
        juce::String quote;
    };
    void syncRow();
    void boxGone(unsigned generation);
    void setSentLit(const wordreply::Item& item, bool lit, std::int64_t inMessage);
    juce::Rectangle<int> areaOf(std::int64_t id, juce::Range<int> range);
    Lit locate(const wordreply::Item& item, std::int64_t inMessage) const;

    std::vector<wordreply::Item> chips_;
    wordreply::Sent armed_;
    wordreply::Sent current_;
    juce::Component::SafePointer<WordReplyBox> content_;
    bool boxOpen_ = false;
    unsigned boxGeneration_ = 0;
    Lit boxFor_;
    int hoveredChip_ = -1;
    Lit sentLit_;
    juce::String lastModel_;
};

} // namespace synth
