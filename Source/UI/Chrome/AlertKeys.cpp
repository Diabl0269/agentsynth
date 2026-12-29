// Concern: Return and Left/Right in every warning and prompt window.
#include "UI/Chrome/AlertKeys.h"
#include "UI/Layout/FocusStepWithin.h"

namespace synth::ui {

namespace {

// Removes Return from every button's shortcuts, keeping Escape and the first-letter key a message box gives, and
// returns the button that had Return (the window's default), or null.
juce::Button* takeReturnShortcut(juce::AlertWindow& alert) {
    const juce::KeyPress returnKey(juce::KeyPress::returnKey);
    const juce::KeyPress escapeKey(juce::KeyPress::escapeKey);
    juce::Button* found = nullptr;
    for (int i = 0; i < alert.getNumButtons(); ++i) {
        auto* button = alert.getButton(i);
        if (!button->isRegisteredForShortcut(returnKey))
            continue;
        const juce::KeyPress letter(static_cast<int>(juce::CharacterFunctions::toLowerCase(button->getButtonText()[0])),
                                    0, 0);
        const bool hadEscape = button->isRegisteredForShortcut(escapeKey);
        const bool hadLetter = button->isRegisteredForShortcut(letter);
        button->clearShortcuts();
        if (hadEscape)
            button->addShortcut(escapeKey);
        if (hadLetter)
            button->addShortcut(letter);
        if (found == nullptr)
            found = button;
    }
    return found;
}

// A key listener on the window sees only what the focused control did not use. Deletes itself with the window.
class AlertKeys final
    : public juce::KeyListener
    , private juce::ComponentListener {
public:
    AlertKeys(juce::AlertWindow& window, juce::Button* defaultButton)
        : window_(window)
        , default_(defaultButton) {
        window_.addKeyListener(this);
        window_.addComponentListener(this);
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (optionStepWithin(window_, key))
            return true;
        if (key == juce::KeyPress(juce::KeyPress::returnKey))
            return pressDefault();
        if (key == juce::KeyPress(juce::KeyPress::leftKey))
            return moveRing(-1);
        if (key == juce::KeyPress(juce::KeyPress::rightKey))
            return moveRing(1);
        return false;
    }

private:
    bool pressDefault() {
        if (default_ == nullptr || !default_->isEnabled())
            return false;
        default_->triggerClick();
        return true;
    }

    // Clamped: the ring stops at the first and last button.
    bool moveRing(int step) {
        const int count = window_.getNumButtons();
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        for (int i = 0; i < count; ++i)
            if (window_.getButton(i) == focused) {
                window_.getButton(juce::jlimit(0, count - 1, i + step))->grabKeyboardFocus();
                return true;
            }
        if (focused != &window_ || count == 0)
            return false;
        if (default_ != nullptr)
            default_->grabKeyboardFocus();
        else
            window_.getButton(0)->grabKeyboardFocus();
        return true;
    }

    void componentBeingDeleted(juce::Component&) override {
        window_.removeKeyListener(this);
        window_.removeComponentListener(this);
        delete this;
    }

    juce::AlertWindow& window_;
    juce::Component::SafePointer<juce::Button> default_;
};

// JUCE numbers an alert's buttons 1 and leaves its fields unnumbered, which puts every button before the field: the
// prompt opened on Save and what was typed went nowhere. The same number leaves the order to the layout, top to bottom.
void putFieldsBeforeButtons(juce::AlertWindow& alert) {
    for (auto* child : alert.getChildren())
        if (auto* field = dynamic_cast<juce::TextEditor*>(child); field != nullptr && !field->isReadOnly())
            field->setExplicitFocusOrder(1);
}

} // namespace

void installAlertKeys(juce::AlertWindow& alert) {
    putFieldsBeforeButtons(alert);
    new AlertKeys(alert, takeReturnShortcut(alert)); // owns itself: deleted by componentBeingDeleted
}

} // namespace synth::ui
