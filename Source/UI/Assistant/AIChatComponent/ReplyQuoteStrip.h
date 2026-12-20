#pragma once

#include "ChipRemoveKeys.h"
#include "UI/Layout/FadeVisibility.h"
#include "WordReplyButtons.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth {

/**
 * The line above the request box while a reply is being written: one chip "Replying to <card title>" with an x at its
 * right end that stops replying. It is the follow-up chip's own style, one line, and fades in over 160 ms while its
 * chip slides down 8 px (the fade alone under Reduce Motion); the chat reserves slotHeight() for it, so the rows around
 * it follow.
 */
class ReplyQuoteStrip : public juce::Component {
public:
    static constexpr int kHeight = 24;
    static constexpr int kGap = 4; ///< Clear space between the strip and the request box.
    static constexpr int kSlide = 8;

    ReplyQuoteStrip();
    ~ReplyQuoteStrip() override;

    /** The x was pressed. */
    std::function<void()> onClose;
    /** Backspace or Delete reached the x (ChipRemoveKeys); unset, it closes as the x does. */
    std::function<void()> onRemoveKey;
    /** The slot's height changes (a fade frame): lay the chat out again. */
    std::function<void()> onLayoutChanged;

    /** Shows the strip for the card titled `cardTitle`; showing again for another card swaps the text with no fade. */
    void show(const juce::String& cardTitle);
    /** Fades the strip out; its slot closes with it. */
    void hide();
    bool isShown() const { return fade_.isShown(); }

    /** The chip's text, "Replying to <title>". */
    juce::String text() const { return text_; }
    /** The height the chat reserves for the strip and its gap now: 0 hidden, the full height shown, between mid-fade.
     */
    int slotHeight() const;
    /** The width the chip and its x need for the text it shows. */
    int preferredWidth() const;
    juce::Component& chip() { return chip_; }
    juce::Button& closeButton() { return *close_; }

    void resized() override;
    void lookAndFeelChanged() override { applyColours(); }
    void parentHierarchyChanged() override { applyColours(); }

private:
    void applyColours();

    juce::TextButton chip_;
    juce::String text_;  // the whole quote; the chip shows it cut to fit
    juce::String title_; // the card's title: what the chip shows when "Replying to <title>" has to be cut
    std::unique_ptr<juce::Button> close_;
    ChipRemoveKeys removeKeys_{[this] {
        if (onRemoveKey)
            onRemoveKey();
        else if (onClose)
            onClose();
    }};
    synth::ui::FadeVisibility fade_{this};
};

} // namespace synth
