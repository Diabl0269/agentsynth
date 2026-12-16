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
 * One group of chips above the request box: the replies to quoted words, or the selection that goes with the next
 * message. Each chip is a glyph and its words, with an x at the right end; Backspace or Delete on a chip or its x
 * removes it (ChipRemoveKeys). The group is the follow-up chip's style and the reply quote strip's height; it fades in
 * over 160 ms while its chips slide down 8 px (the fade alone under Reduce Motion). The chat flows every group's chips
 * together over at most two rows (ChatChipFlow) and tells each where its chips go (setLayout).
 *
 * Once the row is on show, a chip added to it fades in with the same slide, a chip the flow moves or re-sizes glides
 * there, and the "+n" count fades: nothing lands in one frame (160 ms, 80 ms under Reduce Motion, none when Off).
 */
class ChatChipRow : public juce::Component {
public:
    static constexpr int kHeight = ReplyQuoteStrip::kHeight;
    static constexpr int kGap = ReplyQuoteStrip::kGap;
    static constexpr int kChipGap = 4; // between chips, and between their two rows
    /** The least room a cut chip keeps for its words, and the chip that gives it (the insets hold glyph and x). */
    static constexpr int kMinLabelWidth = 72;
    static constexpr int kMinChipWidth = kMinLabelWidth + 2 * (kHeight - 4);
    static constexpr int kMoreWidth = 28; // the "+n" count past the chips that fit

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
    /** The width each chip needs to show its whole words. */
    std::vector<int> chipWidths() const;
    /** Where the chips go, in this component's coordinates: one rectangle per chip (empty: not drawn), and the "+n"
     *  count's place with the number it shows (0: none). */
    void setLayout(std::vector<juce::Rectangle<int>> chips, juce::Rectangle<int> more, int hidden);
    /** How many chips are drawn (the rest show as "+n"). */
    int shownCount() const;
    /** Puts the keys on chip `index` when it is drawn; false when there is none. */
    bool focusChip(int index);
    /** The words of every chip, whole, joined by " | " (test mode). */
    juce::String texts() const;

    juce::Button& chip(int index);
    juce::Button& removeButton(int index);
    /** The pointer entering (true) or leaving (false) the chip, as a mouse move would report it. */
    void hoverForTesting(int index, bool over);

    /** Puts a running change (a chip arriving or moving) at `progress` from 0 to 1; no VBlank reaches a test. */
    void stepChangeForTesting(float progress);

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
    void startChange();

    Look look_;
    juce::Rectangle<int> morePlace_;
    int hidden_ = 0;
    std::vector<std::unique_ptr<Chip>> chips_;
    juce::Label more_;
    synth::ui::FadeVisibility fade_{this};
    synth::ui::FadeVisibility moreFade_{&more_};
    float change_ = 1.0f; // how far chips that arrived or moved have got
    juce::VBlankAnimatorUpdater updater_{this};
    synth::ui::AnimationDriver changeAnim_;
    int lit_ = -1;
};

} // namespace synth
