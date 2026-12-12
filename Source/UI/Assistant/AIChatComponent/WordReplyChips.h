#pragma once

#include "ReplyQuoteStrip.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/IconButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

/**
 * The replies added to the next message, as chips on one line above the request box: a note glyph and the reply, cut
 * with an ellipsis, with an x at the right end. Pressing a chip opens its reply to edit, hovering or keying onto it
 * lights its quoted words in the chat. The row is the follow-up chip's style and the reply quote strip's height; it
 * fades in over 160 ms while its chips slide down 8 px (the fade alone under Reduce Motion). The chat reserves
 * slotHeight() for it beside the quote strip.
 */
class WordReplyChips : public juce::Component {
public:
    static constexpr int kHeight = ReplyQuoteStrip::kHeight;
    static constexpr int kGap = ReplyQuoteStrip::kGap;
    static constexpr int kChipGap = 4;
    static constexpr int kMinChipWidth = 56;

    /** What a chip shows: the quoted words (for its tooltip and name) and the reply it holds. */
    struct Entry {
        juce::String quote;
        juce::String reply;
    };

    WordReplyChips();
    ~WordReplyChips() override;

    /** A chip was pressed: open its reply. */
    std::function<void(int)> onOpen;
    /** A chip's x was pressed. */
    std::function<void(int)> onRemove;
    /** The chip at the index is lit (hovered or keyed onto), or -1 when none is. */
    std::function<void(int)> onLit;
    /** The slot's height changes (a fade frame): lay the chat out again. */
    std::function<void()> onLayoutChanged;

    /** Shows exactly these chips; none fades the row out. */
    void setEntries(const std::vector<Entry>& entries);
    int count() const { return (int)chips_.size(); }
    bool isShown() const { return fade_.isShown(); }
    /** The height the chat reserves for the row and its gap now: 0 hidden, the full height shown, between mid-fade. */
    int slotHeight() const;
    /** The width every chip needs at its smallest, for the chat to leave room for. */
    int minWidth() const;
    /** How many chips are drawn at this width (the rest show as "+n"). */
    int shownCount() const;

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

    std::vector<std::unique_ptr<Chip>> chips_;
    juce::Label more_;
    synth::ui::FadeVisibility fade_{this};
    int lit_ = -1;
};

} // namespace synth
