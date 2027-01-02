#pragma once

#include "ChipRemoveKeys.h"
#include "ReplyQuoteStrip.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <limits>
#include <memory>
#include <vector>

namespace synth::ui {
class FadeOutPicture;
}

namespace synth {

/**
 * One group of chips above the request box: the replies to quoted words, or the selection that goes with the next
 * message. Each chip is a glyph and its words, with an x at the right end; Backspace or Delete on a chip or its x
 * removes it (ChipRemoveKeys). The group is the follow-up chip's style and the reply quote strip's height; it fades in
 * over 160 ms while its chips slide down 8 px (the fade alone under Reduce Motion). The chat flows every group's chips
 * together over at most two rows, more for the chips that always show (ChatChipFlow), and tells each where its chips go
 * (setLayout).
 *
 * Once the row is on show nothing lands in one frame, and no chip passes over another: a chip that leaves (removed,
 * counted into "+n", or bound for the other row) fades out as a picture, then the chips that stay in their row glide,
 * then the arriving chips fade in. A chip whose words change glides to its new width while the words cross-fade
 * (ChipWordsButton). Under Reduce Motion nothing glides, it only fades; Animations Off is instant.
 */
class ChatChipRow : public juce::Component {
public:
    static constexpr int kHeight = ReplyQuoteStrip::kHeight;
    static constexpr int kGap = ReplyQuoteStrip::kGap;
    static constexpr int kChipGap = 4; // between chips, and between their rows
    /** The least room a cut chip keeps for its words, and the chip that gives it (the insets hold glyph and x). */
    static constexpr int kMinLabelWidth = 72;
    static constexpr int kMinChipWidth = kMinLabelWidth + 2 * (kHeight - 4);
    static constexpr int kMoreWidth = 28; // the "+n" count past the chips that fit

    /** How a chip looks: the follow-up chip's style, a pin (accent tint, filled pin glyph) or the live selection
     *  (dashed outline, the row's glyph). A selected chip that becomes pinned fills in place. */
    enum class Style { plain, pinned, selected };

    /** What sets one row apart: its ids, names and glyph. */
    struct Look {
        juce::String rowId, rowTitle, chipId, removeId, moreId, removeTitle;
        std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> glyph;
        bool riseFromBelow = false; // arriving chips slide up into place, else down
    };
    /** What a chip shows: its words, its screen-reader name and its tooltip; a `badge` above 0 is a number drawn as a
     *  round accent token where the row's glyph would be. `shortText` is the words without their type prefix ("Filter,
     *  Reverb" for "Selected: Filter, Reverb"; empty: the same as `text`): a chip that has to be cut shows these, so
     *  what is left of a narrow chip is its content. */
    struct Entry {
        juce::String text, title, tooltip;
        int badge = 0;
        juce::String shortText;
        bool always = false; // never counted into "+n"
        /** Which thing the chip is, so it is carried over when its words change (empty: matched by its words). */
        juce::String key = {};
        /** The keys of the things the chip names: a selected chip turns into the pinned one holding all of its. */
        juce::StringArray itemKeys = {};
        Style style = Style::plain;
        /** A glyph of the chip's own, in place of the row's (and of a pinned chip's pin). */
        std::function<void(juce::Graphics&, juce::Rectangle<float>, const synth::theme::Colors&)> mark = {};
        int items = 1;      ///< how many things "+n" counts it as
        bool opens = false; ///< a press opens a list of its things (a chevron says so)
        bool early = false; ///< counted into "+n" before any other chip, and drawn before "+n"
    };

    explicit ChatChipRow(Look look);
    ~ChatChipRow() override;

    /** A chip that opens a list was pressed. */
    std::function<void(int)> onOpen;
    /** "+n" was pressed; set it to make "+n" a button the keys reach. */
    std::function<void()> onMore;
    /** A chip's x was pressed, or Backspace or Delete reached the chip or its x. */
    std::function<void(int)> onRemove;
    /** The chip at the index is lit (hovered or keyed onto), or -1 when none is. */
    std::function<void(int)> onLit;
    /** The slot's height changes (a fade frame): lay the chat out again. */
    std::function<void()> onLayoutChanged;

    /** Shows exactly these chips; none fades the row out. The same count changes the words in place (no chip is
     *  rebuilt, so the keys stay where they are); setLayout then fits them and starts their cross-fade. */
    void setEntries(const std::vector<Entry>& entries);
    int count() const { return (int)chips_.size(); }
    bool isShown() const { return fade_.isShown(); }
    /** The height the chat reserves for the row and its gap now: 0 hidden, the full height shown, between mid-fade. */
    int slotHeight() const;
    /** The width each chip needs to show its whole words. */
    std::vector<int> chipWidths(int rowWidth = std::numeric_limits<int>::max()) const;
    /** Which chips always show (Entry::always). */
    std::vector<bool> chipsAlwaysShown() const;
    /** Which chips give way first (Entry::early), and how many lead the row. */
    std::vector<bool> chipsEarly() const;
    int leadingEarly() const;
    /** How many things chip `index` stands for (Entry::items). */
    int itemsOf(int index) const;
    /** What a new layout sets in motion. The rows share one line, so they all play the sum of their changes. */
    struct Change {
        bool leaves = false, moves = false, arrives = false;
        Change& operator|=(const Change& o) {
            leaves = leaves || o.leaves;
            moves = moves || o.moves;
            arrives = arrives || o.arrives;
            return *this;
        }
    };
    /** Where the chips go, in this component's coordinates: one rectangle per chip (empty: not drawn), and the "+n"
     *  count's place with the number it shows (0: none). Follow with play() on every row. */
    Change setLayout(std::vector<juce::Rectangle<int>> chips, juce::Rectangle<int> more, int hidden);
    /** Runs this row's part of `all`; nothing for a row whose layout did not change. */
    void play(const Change& all);
    /** How many pictures of leaving chips are still fading. */
    int leavingCount() const;
    /** How many chips are drawn (the rest show as "+n"). */
    int shownCount() const;
    /** Puts the keys on chip `index`, else on the next thing drawn after it (a chip or "+n"); false when none. */
    bool focusChip(int index);
    /** The words of every chip, whole, joined by " | " (test mode). */
    juce::String texts() const;

    juce::Button& chip(int index);
    juce::Button& removeButton(int index);
    juce::Button& moreButton();
    /** The pointer entering (true) or leaving (false) the chip, as a mouse move would report it. */
    void hoverForTesting(int index, bool over);

    /** Puts a running change (chips moving, then arriving) at `progress` of its whole length; no VBlank in a test. */
    void stepChangeForTesting(float progress);

    void resized() override;
    void lookAndFeelChanged() override { applyColours(); }
    void parentHierarchyChanged() override { applyColours(); }
    /** The keys leaving an x for somewhere outside the row must unlight its chip too. */
    void focusOfChildComponentChanged(FocusChangeType) override { relight(); }

private:
    class ChipButton;
    class MoreButton;
    struct Chip;
    std::vector<juce::Component*> walk() const;
    void step(const juce::Component& from, int by);
    void applyColours();
    void applyColours(Chip& chip);
    static bool sameChip(const Chip& chip, const Entry& entry);
    void relight();
    void dropChips();
    void apply(Chip& chip, const Entry& entry);
    int naturalWidth(const Chip& chip, const juce::String& words) const;
    juce::String labelFor(Chip& chip, int width) const;
    bool canMove() const;
    bool leave(juce::Component& source);
    float phase(double start, double length) const;
    float moved() const { return phase(leadMs_, moveMs_); }
    float arrived() const { return phase(leadMs_ + moveMs_, arriveMs_); }
    void land();

    Look look_;
    juce::Rectangle<int> morePlace_;
    int hidden_ = 0;
    std::vector<std::unique_ptr<Chip>> chips_;
    std::unique_ptr<MoreButton> more_;
    synth::ui::FadeVisibility fade_{this};
    std::unique_ptr<synth::ui::FadeVisibility> moreFade_;
    std::vector<std::unique_ptr<synth::ui::FadeOutPicture>> leaving_;
    float change_ = 1.0f; // the part of the running change that has passed: leaving, then moves, then arrivals
    double leadMs_ = 0.0, moveMs_ = 0.0, arriveMs_ = 0.0;
    bool dirty_ = false;     // a layout that play() has not run yet
    bool left_ = false;      // setEntries pictured a chip that the next layout has not reported
    bool moreWaits_ = false; // "+n" took a new place and fades in with the arrivals
    juce::VBlankAnimatorUpdater updater_{this};
    synth::ui::AnimationDriver changeAnim_;
    int lit_ = -1;
};

} // namespace synth
