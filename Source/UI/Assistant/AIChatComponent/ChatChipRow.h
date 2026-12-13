#pragma once

#include "ChipRemoveKeys.h"
#include "ReplyQuoteStrip.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

/**
 * A row of chips on one line above the request box: the replies to quoted words and the selection that goes with the
 * next message. Each chip is a glyph and its words, cut with an ellipsis, with an x at the right end; Backspace or
 * Delete on a chip or its x removes it (ChipRemoveKeys). The row is the follow-up chip's style and the reply quote
 * strip's height; it fades in over 160 ms while its chips slide down 8 px (the fade alone under Reduce Motion). The
 * chat reserves slotHeight() for it beside the quote strip and gives each row its share of the line.
 */
class ChatChipRow : public juce::Component {
public:
    static constexpr int kHeight = ReplyQuoteStrip::kHeight;
    static constexpr int kGap = ReplyQuoteStrip::kGap;
    static constexpr int kChipGap = 4;
    static constexpr int kMinChipWidth = 60; // room for the two insets and an ellipsis
    static constexpr int kMoreWidth = 28;    // the "+n" count past the chips that fit

    /** What sets one row apart: its ids, names and glyph. */
    struct Look {
        juce::String rowId, rowTitle, chipId, removeId, moreId, removeTitle;
        std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> glyph;
    };
    /** What a chip shows: its words, its screen-reader name and its tooltip. */
    struct Entry {
        juce::String text, title, tooltip;
    };

    explicit ChatChipRow(Look look);
    ~ChatChipRow() override;

    /** A chip was pressed. */
    std::function<void(int)> onOpen;
    /** A chip's x was pressed, or Backspace or Delete reached the chip or its x. */
    std::function<void(int)> onRemove;
    /** The chip at the index is lit (hovered or keyed onto), or -1 when none is. */
    std::function<void(int)> onLit;
    /** The slot's height changes (a fade frame): lay the chat out again. */
    std::function<void()> onLayoutChanged;

    /** Shows exactly these chips; none fades the row out. The same count changes the words in place (no chip is
     *  rebuilt, so the keys stay where they are). */
    void setEntries(const std::vector<Entry>& entries);
    int count() const { return (int)chips_.size(); }
    bool isShown() const { return fade_.isShown(); }
    /** The height the chat reserves for the row and its gap now: 0 hidden, the full height shown, between mid-fade. */
    int slotHeight() const;
    /** The narrowest the row can be: one chip at its smallest and the "+n" count, for the chat to leave room for. */
    int minWidth() const;
    /** The width the chips need to show their whole words. */
    int preferredWidth() const;
    /** How many chips are drawn at this width (the rest show as "+n"). */
    int shownCount() const;
    /** Puts the keys on chip `index` when it is drawn; false when there is none. */
    bool focusChip(int index);
    /** The words of every chip, whole, joined by " | " (test mode). */
    juce::String texts() const;

    juce::Button& chip(int index);
    juce::Button& removeButton(int index);
    /** The pointer entering (true) or leaving (false) the chip, as a mouse move would report it. */
    void hoverForTesting(int index, bool over);

    void resized() override;
    void lookAndFeelChanged() override { applyColours(); }
    void parentHierarchyChanged() override { applyColours(); }

private:
    class ChipButton;
    struct Chip;
    void applyColours();
    void relight();
    void dropChips();
    void apply(Chip& chip, const Entry& entry);
    int naturalWidth(const Chip& chip) const;

    Look look_;
    std::vector<std::unique_ptr<Chip>> chips_;
    juce::Label more_;
    synth::ui::FadeVisibility fade_{this};
    int lit_ = -1;
};

} // namespace synth
