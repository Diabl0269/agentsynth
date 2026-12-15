#pragma once

#include "AIChatComponent.h"
#include "ChatChipRow.h"
#include "SelectionContext.h"
#include <functional>
#include <memory>

namespace synth {

/** The groups of chips on the line above the request field, in the order they sit and Tab reaches them. */
enum class ChipGroup { card, words, selection };

/**
 * What is selected in the project, as chips above the request field (docs/ai/chat-component.md#selection-as-context):
 * one chip per kind (cards, clips, bars, tracks, notes) on the line the card quote and the word-reply chips share. The
 * chips follow the live selection while the panel shows; after a Send or an x a kind stays hidden until its selection
 * changes. Routing never reads it: the block (SelectionContext.h) joins the text only where it goes to the model.
 */
struct AIChatComponent::SelectionChips : private juce::Timer {
    explicit SelectionChips(AIChatComponent& owner);
    ~SelectionChips() override;

    /** Where the selection is read from (the app); unset, nothing is selected. */
    void setProvider(std::function<selectionctx::Snapshot()> provider);
    /** Reads the selection now and shows what changed; the panel's 5 Hz timer calls it while the panel is visible. */
    void poll();
    /** Starts or stops reading with the panel's visibility. */
    void syncTimer();
    bool isPolling() const { return isTimerRunning(); }

    /** The parts the chips show now: the live selection minus what was sent or removed. */
    const selectionctx::Snapshot& shown() const { return shown_; }
    /** The live selection as last read. */
    const selectionctx::Snapshot& live() const { return live_; }
    /** Hides chip `index`'s kind until that kind's selection changes. */
    void remove(int index);
    /** The ask-about-selection key or menu item: every kind shows again and the keys go to the request field; a
     *  `pinned` part (Kind::pinned) joins the chips and stays until it is sent or removed. */
    void askAbout(const std::optional<selectionctx::Part>& pinned = {});
    int askCount() const noexcept { return asks_; }
    /** The keys were rebound: the chips' tooltips name the new key. */
    void refreshTooltips() { sync(); }
    /** A new or restored chat: nothing hidden, nothing armed or in flight. */
    void clear();

    /** Takes the shown parts for the message about to go; they hide until the selection changes. */
    void armChips();
    /** Puts back what an earlier message carried (Try again, a sign-in that went through); null for none. */
    void arm(const std::shared_ptr<const selectionctx::Snapshot>& sent);
    /** The armed parts become the ones the request now going out carries. */
    void beginRequest();
    /** What the request in flight carries, for a notice to keep; null for none. */
    std::shared_ptr<const selectionctx::Snapshot> snapshot() const;
    /** Marks `m` (the user message just added) with the selection it carries. */
    void stamp(AIChatComponent::MessageData& m) const;
    /** The block for the request in flight, then `field`. */
    juce::String wrap(const juce::String& field) const { return selectionctx::build(current_, field); }

    /** Moves the keys on after the chip `index` of `group` left: the next chip on the line, else the request field. */
    void focusAfterRemoval(ChipGroup group, int index);
    /** The chip texts, for test mode. */
    juce::String chipTexts() const { return chipRow->texts(); }

    AIChatComponent& chat;
    std::unique_ptr<ChatChipRow> chipRow;

private:
    void timerCallback() override { poll(); }
    void sync();
    std::vector<ChatChipRow::Entry> entries() const;

    std::function<selectionctx::Snapshot()> provider_;
    selectionctx::Snapshot live_;
    selectionctx::Snapshot shown_;
    juce::StringArray pinned_;               // names asked about, shown as one chip
    std::vector<selectionctx::Part> hidden_; // a kind sent or removed, at the value it had then
    selectionctx::Snapshot armed_;
    selectionctx::Snapshot current_;
    int asks_ = 0;
};

} // namespace synth
