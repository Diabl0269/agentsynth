#pragma once

#include "UI/Layout/IconButton.h"
#include "UI/Layout/PopoverContent.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

/**
 * The small box that opens beside highlighted words in the chat (through launchPopover): the quoted words on one line
 * in double quotes, a one-line field for the reply and two buttons. Return (or the Send button) sends that reply alone
 * at once; Add to message turns it into a chip above the request box. Escape closes it through the popover, and Cmd+C
 * with nothing selected in the field copies the quoted words.
 */
class WordReplyBox
    : public juce::Component
    , public synth::ui::PopoverContent {
public:
    static constexpr int kWidth = 300;
    static constexpr int kHeight = 74;

    /** `quote` is the highlighted words; `reply` what a chip being edited already says (empty for a new one). */
    WordReplyBox(const juce::String& quote, const juce::String& reply);
    ~WordReplyBox() override;

    /** The box is going away (closed, or its window was). */
    std::function<void()> onGone;

    /** Add to message was pressed with this reply. */
    std::function<void(const juce::String&)> onAdd;
    /** Return or Send was pressed with this reply. */
    std::function<void(const juce::String&)> onSend;

    const juce::String& quote() const { return quote_; }
    juce::String reply() const { return field_.getText(); }
    /** Sets the reply text as typing it would. */
    void setReply(const juce::String& text) { field_.setText(text, juce::sendNotification); }
    juce::TextEditor& field() { return field_; }
    juce::Button& addButton() { return add_; }
    juce::Button& sendButton() { return send_; }

    void resized() override;
    void parentHierarchyChanged() override;

private:
    class ReplyField;
    void refreshEnabled();

    juce::String quote_;
    juce::Label quoteLabel_;
    std::unique_ptr<ReplyField> fieldHolder_;
    juce::TextEditor& field_;
    synth::ui::IconButton add_{"Add to message", synth::theme::Glyph::ReplyAdd};
    synth::ui::IconButton send_{"Send now", synth::theme::Glyph::Send};
};

} // namespace synth
