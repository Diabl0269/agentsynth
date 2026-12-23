#pragma once

#include "UI/Layout/IconButton.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

/**
 * The Reply button in the top-right corner of an AI result card. It is always laid out and a Tab stop, and it shows
 * (fades in) while the card is hovered or has the keys inside it; at rest it is clear and takes no clicks. The card
 * keeps kTitleReserve free to the right of its title, so the button never covers it. The owner (a message bubble)
 * forwards focus changes of its children to refresh().
 */
class CardReplyCorner : private juce::MouseListener {
public:
    static constexpr int kSize = 24;
    static constexpr int kInset = 4;
    static constexpr int kTitleReserve = kSize + kInset;

    /** `bubble` holds the button and the card; `onPress` runs on a press. */
    CardReplyCorner(juce::Component& bubble, juce::Component& card, std::function<void()> onPress);
    ~CardReplyCorner() override;

    /** Puts the button in the card's top-right corner; call after the card is laid out. */
    void place();
    /** Reads the pointer and the keyboard focus again and shows or hides the button to match. */
    void refresh();
    bool isRevealed() const noexcept { return revealed_; }
    juce::Button& button() { return button_; }

private:
    void mouseEnter(const juce::MouseEvent&) override { refresh(); }
    void mouseMove(const juce::MouseEvent&) override { refresh(); }
    void mouseExit(const juce::MouseEvent&) override { refresh(); }
    bool pointerOverCard() const;
    void setRevealed(bool revealed);

    juce::Component& bubble_;
    juce::Component& card_;
    synth::ui::IconButton button_{"Reply to this card", synth::theme::Glyph::Reply,
                                  synth::ui::IconButton::Style::Framed};
    juce::VBlankAnimatorUpdater updater_{&button_};
    synth::ui::AnimationDriver anim_;
    bool revealed_ = false;
};

/** "On top of: <card title>" at the top of an answer: the title is a link that shows the card; hovering it lights that
 *  card (`onHover`), pressing it scrolls the chat to the card (`onPress`). */
class OnTopOfRow : public juce::Component {
public:
    static constexpr int kHeight = 18;

    OnTopOfRow(const juce::String& cardTitle, std::function<void(bool)> onHover, std::function<void()> onPress);

    synth::ui::TextLinkButton& link() { return link_; }
    /** The pointer entering (true) or leaving (false) the link, as a mouse move would report it. */
    void hoverForTesting(bool over) { watch_.onHover(over); }
    void resized() override;

private:
    struct HoverWatch : juce::MouseListener {
        std::function<void(bool)> onHover;
        void mouseEnter(const juce::MouseEvent&) override { onHover(true); }
        void mouseExit(const juce::MouseEvent&) override { onHover(false); }
    };
    juce::Label label_;
    synth::ui::TextLinkButton link_;
    HoverWatch watch_;
};

/** The dim first line of a user bubble that was sent as a reply: the reply glyph and the card's title. */
class ReplyQuoteLine : public juce::Component {
public:
    static constexpr int kHeight = 18;

    explicit ReplyQuoteLine(const juce::String& cardTitle);
    void paint(juce::Graphics& g) override;

private:
    juce::String title_;
};

} // namespace synth
