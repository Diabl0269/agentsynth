#pragma once

#include "ChatChipGroups.h"
#include "UI/Layout/PopoverContent.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {
class FadeOutPicture;
}

namespace synth {

/**
 * The list a chip group or "+n" opens: every added thing under its kind's heading, each with its own x, and "Remove
 * all". Up and Down walk the rows, Backspace or Delete removes the one with the keys, Escape closes (the popover's).
 * A removed row fades out while the rest glide into its place.
 */
class ChatChipList
    : public juce::Component
    , public synth::ui::PopoverContent {
public:
    static constexpr int kWidth = 240;

    using Item = chipgroups::Item;

    ChatChipList();
    ~ChatChipList() override;

    /** A row's x, Backspace or Delete. */
    std::function<void(const juce::String& key)> onRemove;
    std::function<void()> onRemoveAll;
    /** The row the pointer or the keys are on, or "" when none is. */
    std::function<void(const juce::String& key)> onLit;

    /** Shows these things, in kind order. The row with the keys keeps them, else the one that took its place. */
    void setItems(const std::vector<Item>& items);
    int count() const;
    /** Puts the keys on the row of `key`, else the first row. */
    void focusItem(const juce::String& key);
    /** The rows' words joined by " | " (test mode). */
    juce::String texts() const;
    /** The row's button and its x, by position. */
    juce::Button& row(int index);
    juce::Button& removeButton(int index);
    juce::Button& removeAllButton();

    void lookAndFeelChanged() override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void visibilityChanged() override;
    bool growsFromOpener() const override { return true; }

private:
    class Row;
    struct Heading {
        std::unique_ptr<juce::Label> label;
        Row* first = nullptr; // the row it sits over
    };
    int place(); // sets every target position, returns the list's height
    void apply(float progress);
    void relight();
    int indexOfFocus() const;

    std::vector<std::unique_ptr<Row>> rows_;
    std::vector<Heading> headings_;
    std::unique_ptr<juce::TextButton> removeAll_;
    std::vector<std::unique_ptr<synth::ui::FadeOutPicture>> leaving_;
    juce::String lit_, wanted_;
    juce::VBlankAnimatorUpdater updater_{this};
    synth::ui::AnimationDriver glide_;
};

} // namespace synth
