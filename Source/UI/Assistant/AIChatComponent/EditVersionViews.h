#pragma once

#include "EditBubbleSpec.h"
#include "SelectableChatText.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

// Concern: the views of editing a sent message inside its user bubble: the pencil in the corner, the "n / m" switcher
// between its versions, the editor that takes the text's place, and the question that asks what to do with the work
// done after it (docs/ai/chat-component.md#edit-a-sent-message-with-versions).

/** The text of a message turned into an editor: Return sends, Shift+Return is a new line, Esc cancels. */
class EditField : public juce::TextEditor {
public:
    EditField();
    bool keyPressed(const juce::KeyPress& key) override;
};

/** "You did more after this message": the work after it, one row each, what each button does and the two buttons.
 *  Ask below is the primary and the first thing to hold the keys; Esc (or Cancel's role) goes back to editing. */
class EditQuestionCard : public juce::Component {
public:
    EditQuestionCard();

    std::function<void()> onAskBelow, onGoBack, onCancel, onLayoutChanged;

    void setRows(const std::vector<EditQuestionRow>& rows);
    void setGoBackEnabled(bool enabled, const juce::String& reason);
    void applyColours(const juce::Component& themed);
    int heightFor(int width) const;
    void focusAskBelow();
    /** Fades in (or lands at once off screen); `snap` shows it already there. */
    void reveal();
    void snapShown();
    /** Fades out, then calls `done`. */
    void closeAnimated(std::function<void()> done);
    /** How far it is shown, 0 to 1: what the bubble scales the room it holds by. */
    float shownAmount() const { return fade_.progress(); }
    bool isShownLogically() const { return fade_.isShown(); }

    juce::TextButton& goBackButton() { return goBack_; }
    juce::TextButton& askBelowButton() { return askBelow_; }
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Rows : public juce::Component {
    public:
        static constexpr int kRowHeight = 20;
        void set(const std::vector<EditQuestionRow>& rows);
        int height() const { return (int)rows_.size() * kRowHeight; }
        void paint(juce::Graphics& g) override;

    private:
        std::vector<EditQuestionRow> rows_;
    };

    SelectableChatText title_, dim_;
    Rows rows_;
    juce::TextButton goBack_, askBelow_;
    synth::ui::FadeVisibility fade_{this};
    std::function<void()> closed_;
    juce::String dimText_;
};

/** "‹ 2 / 3 ›": the arrows step between the versions (each a Tab stop; Left and Right step too), the label says where
 *  the reader is. */
class VersionSwitcher : public juce::Component {
public:
    static constexpr int kHeight = 20;
    static constexpr int kArrowWidth = 18;

    VersionSwitcher(int count, int shown, std::function<void(int)> onStep, bool enabled);

    int idealWidth() const;
    void resized() override;
    synth::ui::TextLinkButton& previous() { return prev_; }
    synth::ui::TextLinkButton& next() { return next_; }
    juce::Label& label() { return label_; }
    void applyColours(const juce::Component& themed);

private:
    struct ArrowKeys : juce::KeyListener {
        std::function<void(int)> step;
        bool keyPressed(const juce::KeyPress& key, juce::Component*) override;
    };
    synth::ui::TextLinkButton prev_{juce::String::fromUTF8("\xe2\x80\xb9"), juce::Justification::centred,
                                    synth::ui::TextLinkRole::Link};
    synth::ui::TextLinkButton next_{juce::String::fromUTF8("\xe2\x80\xba"), juce::Justification::centred,
                                    synth::ui::TextLinkRole::Link};
    juce::Label label_;
    ArrowKeys keys_;
};

/** A picture of the chat as it was, fading out over what replaced it (a version switch): a child of the message list,
 *  gone with the next redraw. Off screen, or with motion off, it lands at once. */
class VersionSwapFade : public juce::Component {
public:
    explicit VersionSwapFade(juce::Image was);
    void start();
    void paint(juce::Graphics& g) override { g.drawImage(was_, getLocalBounds().toFloat()); }

private:
    juce::Image was_;
    synth::ui::FadeVisibility out_{this};
};

/**
 * Everything a user bubble holds for editing, as children of the bubble: the pencil (clear until the bubble is hovered
 * or has the keys, then fades in; always laid out and a Tab stop), the version switcher and its note, the editor and
 * the question. The bubble gives it room through place*() and extraHeight(), and forwards focus changes to refresh().
 */
class UserEditViews : private juce::MouseListener {
public:
    static constexpr int kPencilSize = 24;
    static constexpr int kInset = 4;
    static constexpr int kGap = 4;

    UserEditViews(juce::Component& bubble, EditBubbleSpec spec);
    ~UserEditViews() override;

    /** Called when what the views need in height changes (a fade frame, a line more in the editor). */
    std::function<void()> onLayoutChanged;

    /** The pencil and the switcher in the bubble's top-right corner, over the role band. */
    void placeHeader();
    /** The dim "project unchanged" line, the editor and the question take their room off `area`, top, top, bottom. */
    void placeNote(juce::Rectangle<int>& area);
    void placeEditor(juce::Rectangle<int>& area);
    void placeQuestion(juce::Rectangle<int>& area);
    int extraHeight(int width) const;
    bool editing() const noexcept { return spec_.editing; }

    /** Reads the pointer and the keyboard focus again and shows or hides the pencil to match. */
    void refresh();
    bool pencilRevealed() const noexcept { return revealed_; }

    synth::ui::IconButton& pencil() { return pencil_; }
    EditField& field() { return field_; }
    EditQuestionCard& question() { return question_; }
    VersionSwitcher* switcher() { return switcher_.get(); }

private:
    void mouseEnter(const juce::MouseEvent&) override { refresh(); }
    void mouseMove(const juce::MouseEvent&) override { refresh(); }
    void mouseExit(const juce::MouseEvent&) override { refresh(); }
    bool pointerOverBubble() const;
    void setRevealed(bool revealed);
    int noteHeight(int width) const;
    int editorHeight(int width) const;
    int questionHeight(int width) const;
    void layoutChanged() {
        if (onLayoutChanged)
            onLayoutChanged();
    }

    juce::Component& bubble_;
    EditBubbleSpec spec_;
    synth::ui::IconButton pencil_{"Edit message", synth::theme::Glyph::Edit, synth::ui::IconButton::Style::Framed};
    juce::VBlankAnimatorUpdater updater_{&pencil_};
    synth::ui::AnimationDriver anim_;
    bool revealed_ = false;
    std::unique_ptr<VersionSwitcher> switcher_;
    juce::Label note_;
    EditField field_;
    EditQuestionCard question_;
};

} // namespace synth
