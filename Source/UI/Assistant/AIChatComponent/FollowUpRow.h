#pragma once

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/IconButton.h"
#include "UI/Layout/TextLinkButton.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

/**
 * The follow-up suggestions under the latest reply (docs/ai/chat-component.md, Follow-ups): a "Suggested follow-ups"
 * header with the hide button pinned at its right end, then the row of chips, or, once hidden, the line that says so
 * with "Never show them". The owner decides when it shows, places it, and sends what a press hands over. Left and Right
 * move across the row, Enter presses, Escape hides.
 */
class FollowUpRow
    : public juce::Component
    , private juce::KeyListener {
public:
    static constexpr int kMaxChips = 3;
    /** The clear space between the reply and the row. */
    static constexpr int kGapAboveReply = 16;

    FollowUpRow();
    ~FollowUpRow() override = default;

    /** A chip was pressed. May be called from inside the chip's own click: do not rebuild synchronously. */
    std::function<void(const juce::String& text)> onSend;
    std::function<void()> onHide;
    std::function<void()> onNever;
    /** Up (-1) or Down (+1) from a control of the row: the owner steps on through its own controls. */
    std::function<void(juce::Component& from, int direction)> onStep;
    /** The row's height in the list is changing: lay out again. */
    std::function<void()> onLayoutChanged;

    /** Shows `texts` (at most kMaxChips) as the row of message `anchor`; the same anchor again changes nothing. */
    void showChips(int anchor, const std::vector<juce::String>& texts);
    /** Swaps the chips for the "hidden for this chat" line. */
    void showNote();
    /** Fades the row out; it keeps its place under its reply until it has gone. */
    void dismiss();
    /** Takes the row away at once, for a chat that was replaced. */
    void reset();

    /** The message this row sits under, or -1. */
    int anchor() const noexcept { return anchor_; }
    bool isShownRow() const { return fade_->isShown(); }
    bool isNoteShown() const noexcept { return noteMode_; }
    /** 1 while shown; falls to 0 while the row leaves, so the list below can close up. */
    float slotAmount() const { return fade_->isShown() ? 1.0f : fade_->progress(); }
    int heightFor(int width);

    juce::TextButton& chip(int i) { return chips_[(size_t)i]; }
    int chipCount() const noexcept { return count_; }
    juce::Button& hideButton() { return hide_; }
    juce::Label& header() { return header_; }
    juce::Button& neverLink() { return never_; }
    juce::String noteText() const { return note_.getText(); }
    /** Where the last Left or Right asked the keyboard to go (a headless window cannot hold focus). */
    juce::Component* lastKeyTargetForTesting() const noexcept { return lastKeyTarget_; }
    bool pressKeyForTesting(const juce::KeyPress& key, juce::Component& from) { return keyPressed(key, &from); }

    void resized() override;
    void lookAndFeelChanged() override { applyColours(); }
    void parentHierarchyChanged() override { applyColours(); }

private:
    bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override;
    std::vector<juce::Component*> keyStops();
    int layoutFor(int width, bool apply);
    void applyColours();

    std::array<juce::TextButton, kMaxChips> chips_;
    synth::ui::IconButton hide_{"Hide suggestions", synth::theme::Glyph::Close};
    juce::Label header_;
    juce::Label note_;
    synth::ui::TextLinkButton never_{"Never show them", juce::Justification::centredLeft,
                                     synth::ui::TextLinkRole::Secondary};
    std::unique_ptr<synth::ui::FadeVisibility> fade_;
    std::unique_ptr<synth::ui::FadeVisibility> chipsFade_;
    std::unique_ptr<synth::ui::FadeVisibility> noteFade_;
    juce::Component* lastKeyTarget_ = nullptr;
    int anchor_ = -1;
    int count_ = 0;
    bool noteMode_ = false;
};

} // namespace synth
