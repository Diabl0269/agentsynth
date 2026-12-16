#pragma once

#include "ChatNameLinks.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The text of one chat message: a read-only, transparent, wrapping text editor sized by its owner to the whole text, so
// the mouse selects it, Cmd+C copies it, Cmd+A selects all of it and a right click offers Copy and Select all. It has
// no border or indent, so its wrapping matches AIChatComponent::computeWrappedTextHeight at the width less the 2 px
// the editor keeps free at its right edge.
class SelectableChatText : public juce::TextEditor {
public:
    SelectableChatText() {
        setMultiLine(true, true);
        setReadOnly(true);
        setScrollbarsShown(false);
        setCaretVisible(false);
        setPopupMenuEnabled(true);
        setSelectAllWhenFocused(false);
        setIndents(0, 0);
        setBorder(juce::BorderSize<int>(0));
        setLineSpacing(1.0f);
        setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
        // The editor draws no outline of its own: the message bubble draws the one focus ring, and only after keyboard
        // focus (a click to select text is not a reason for a box). Two rings were painted before.
        getProperties().set("bareTextEditor", true); // AppLookAndFeel::kBareTextEditorProperty, kept out of this header
    }

    // A text that is not a Tab stop (a plan card's text: Tab goes through its buttons) is still click-focusable, so a
    // drag selects and Cmd+C copies: JUCE only grabs focus for a component that wants it, so mouseDown lends it that
    // for the grab and takes it back; the focus stays until it moves elsewhere.
    void setTabStop(bool isTabStop) {
        tabStop_ = isTabStop;
        setWantsKeyboardFocus(isTabStop);
    }

    // True when the focus it holds came from Tab or the arrow keys, not from a click.
    bool focusedByKeyboard() const { return focusByKeyboard_; }

    // Names of parts in an answer are links (ChatNameLinks.h): on only for an assistant message, and only where the app
    // has installed hooks. The overlay that draws them is a sibling above this view; hover, click and keys go to
    // links_.
    void enableNameLinks() {
        links_.onChanged = [this] {
            if (overlay_)
                overlay_->repaint();
        };
        links_.enable();
        parentHierarchyChanged();
    }
    const synth::namelinks::State& nameLinks() const { return links_; }
    void parentHierarchyChanged() override {
        juce::TextEditor::parentHierarchyChanged();
        if (links_.enabled() && !overlay_ && getParentComponent() != nullptr)
            overlay_ = std::make_unique<synth::namelinks::NameLinkOverlay>(*this, links_);
    }

    // Over a name that is a link the tip says what it does; elsewhere the text's own tip.
    juce::String getTooltip() override {
        if (const int at = links_.hovered(); at >= 0 && at < (int)links_.links().size())
            return "Click selects " + links_.links()[(size_t)at].part.name +
                   ", double-click shows it, Cmd-click adds it";
        return juce::TextEditor::getTooltip();
    }

    void mouseMove(const juce::MouseEvent& e) override {
        juce::TextEditor::mouseMove(e);
        links_.mouseMove(e);
    }
    void mouseExit(const juce::MouseEvent& e) override {
        juce::TextEditor::mouseExit(e);
        links_.mouseExit();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (!links_.pressedOnLink()) // the word of a link is not picked as words to reply to
            juce::TextEditor::mouseDoubleClick(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!links_.mouseDrag(e))
            juce::TextEditor::mouseDrag(e);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (!tabStop_ && !hasKeyboardFocus(false)) {
            clickGrab_ = true;
            setWantsKeyboardFocus(true);
            grabKeyboardFocus();
            setWantsKeyboardFocus(false);
            clickGrab_ = false;
        }
        if (!links_.mouseDown(e)) // a press on a link selects no text unless it turns into a drag
            juce::TextEditor::mouseDown(e);
    }

    // Replaces the text with `text` in `font` and `colour`, keeping no selection.
    void setMessage(const juce::String& text, const juce::Font& font, juce::Colour colour) {
        setFont(font);
        setText(text, juce::dontSendNotification);
        setTextColour(colour);
        links_.refresh(true);
    }

    void setTextColour(juce::Colour colour) {
        setColour(juce::TextEditor::textColourId, colour);
        applyColourToAllText(colour, false);
    }

    // Cmd+C with nothing selected copies the whole message, so a keyboard user who Tabs to a message can copy it.
    // Shift with an arrow, Home or End extends the selection (a read-only editor declines every key but Cmd+C and
    // Cmd+A), and Return with words selected replies to them.
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress('c', juce::ModifierKeys::commandModifier, 0) && getHighlightedRegion().isEmpty()) {
            juce::SystemClipboard::copyTextToClipboard(getText());
            return true;
        }
        if (key.isKeyCode(juce::KeyPress::returnKey) && !getHighlightedRegion().isEmpty() && onReplyToWords) {
            onReplyToWords(getHighlightedRegion());
            return true;
        }
        if (links_.keyPressed(key, !getHighlightedRegion().isEmpty()))
            return true;
        if (key.getModifiers().isShiftDown() && extendSelection(key))
            return true;
        return juce::TextEditor::keyPressed(key);
    }

    // The words the reader chose to reply to: a drag or a double click that ended on a selection, Return with one, or
    // the menu item. The range is in characters of getText().
    std::function<void(juce::Range<int>)> onReplyToWords;

    void mouseUp(const juce::MouseEvent& e) override {
        if (links_.mouseUp(e)) // a click on a link is the link's, never a reply to words
            return;
        juce::TextEditor::mouseUp(e);
        if (onReplyToWords && !e.mods.isPopupMenu() && !getHighlightedRegion().isEmpty() &&
            (e.mouseWasDraggedSinceMouseDown() || e.getNumberOfClicks() > 1))
            onReplyToWords(getHighlightedRegion());
    }

    void addPopupMenuItems(juce::PopupMenu& menu, const juce::MouseEvent* e) override {
        juce::TextEditor::addPopupMenuItems(menu, e);
        if (onReplyToWords) {
            menu.addSeparator();
            menu.addItem(kReplyMenuId, "Reply to these words", !getHighlightedRegion().isEmpty());
        }
    }

    void performPopupMenuAction(int menuItemID) override {
        if (menuItemID == kReplyMenuId && onReplyToWords && !getHighlightedRegion().isEmpty())
            onReplyToWords(getHighlightedRegion());
        else
            juce::TextEditor::performPopupMenuAction(menuItemID);
    }

    // Called when keyboard focus enters or leaves, so the owner can draw its focus ring.
    std::function<void()> onFocusChanged;

    void focusGained(FocusChangeType type) override {
        juce::TextEditor::focusGained(type);
        focusByKeyboard_ = !clickGrab_ && type != focusChangedByMouseClick;
        if (onFocusChanged)
            onFocusChanged();
    }

    void focusLost(FocusChangeType type) override {
        juce::TextEditor::focusLost(type);
        focusByKeyboard_ = false;
        links_.focusLost();
        if (onFocusChanged)
            onFocusChanged();
    }

private:
    static constexpr int kReplyMenuId = 0x57524c59;

    bool extendSelection(const juce::KeyPress& key) {
        const auto mods = key.getModifiers();
        const bool word = mods.isAltDown();
        const bool line = mods.isCommandDown();
        if (key.isKeyCode(juce::KeyPress::leftKey))
            return line ? moveCaretToStartOfLine(true) : moveCaretLeft(word, true);
        if (key.isKeyCode(juce::KeyPress::rightKey))
            return line ? moveCaretToEndOfLine(true) : moveCaretRight(word, true);
        if (key.isKeyCode(juce::KeyPress::upKey))
            return moveCaretUp(true);
        if (key.isKeyCode(juce::KeyPress::downKey))
            return moveCaretDown(true);
        if (key.isKeyCode(juce::KeyPress::homeKey))
            return moveCaretToTop(true);
        if (key.isKeyCode(juce::KeyPress::endKey))
            return moveCaretToEnd(true);
        return false;
    }

    synth::namelinks::State links_{*this};
    std::unique_ptr<synth::namelinks::NameLinkOverlay> overlay_;
    bool tabStop_ = true;
    bool clickGrab_ = false;
    bool focusByKeyboard_ = false;
};

} // namespace synth
