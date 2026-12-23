#pragma once

#include "UI/Layout/FocusRing.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The AI chat's scrolling message list. It is a Tab stop (a juce::Viewport already scrolls with the
// arrow, Page and Home/End keys while focused), shows the accent focus ring, and tells a screen
// reader it is a list named "Chat messages" so each message bubble inside reads as one list item.
// With focus on something inside it, Up and Down belong to the panel's focus stepping, not to scrolling.
class ChatMessageViewport : public juce::Viewport {
public:
    ChatMessageViewport() {
        setTitle("Chat messages");
        setDescription("Arrow keys scroll through the conversation");
        setWantsKeyboardFocus(true);
    }

    void paintOverChildren(juce::Graphics& g) override {
        synth::ui::paintFocusRing(g, getLocalBounds().toFloat(), *this);
    }

    /** Runs whenever the visible part of the list moves or resizes (a scroll, a new height). */
    std::function<void()> onViewMoved;
    void visibleAreaChanged(const juce::Rectangle<int>&) override {
        if (onViewMoved)
            onViewMoved();
    }

    // juce::Viewport takes Up and Down from anything inside it and scrolls, which strands a keyboard user on a card
    // button. It scrolls only while the focused item is cut off in that direction (a long message); else the key goes
    // on up to the panel, which steps to the neighbouring control.
    bool keyPressed(const juce::KeyPress& key) override {
        const bool up = key.isKeyCode(juce::KeyPress::upKey);
        if (up || key.isKeyCode(juce::KeyPress::downKey)) {
            const auto item = focusedItemArea();
            const bool cutOff =
                up ? item.getY() < getViewPositionY() : item.getBottom() > getViewPositionY() + getViewHeight();
            if (!item.isEmpty() && !cutOff)
                return false;
        }
        return juce::Viewport::keyPressed(key);
    }

    // Stepping onto a control that is scrolled out of view brings it in. A click is on screen already.
    void focusOfChildComponentChanged(juce::Component::FocusChangeType type) override {
        const auto item = focusedItemArea();
        if (type == juce::Component::focusChangedByMouseClick || item.isEmpty())
            return;
        const int top = getViewPositionY();
        if (item.getY() >= top && item.getBottom() <= top + getViewHeight())
            return;
        const bool above = item.getY() < top || item.getHeight() > getViewHeight();
        setViewPosition(getViewPositionX(), above ? item.getY() : item.getBottom() - getViewHeight());
    }

    void focusGained(juce::Component::FocusChangeType) override { repaint(); }
    void focusLost(juce::Component::FocusChangeType) override { repaint(); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::list);
    }

private:
    // Where the focused component sits in the list; empty when focus is not inside it.
    juce::Rectangle<int> focusedItemArea() const {
        const auto* list = getViewedComponent();
        const auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (list == nullptr || focused == nullptr || !list->isParentOf(focused))
            return {};
        return list->getLocalArea(focused, focused->getLocalBounds());
    }
};

} // namespace synth
