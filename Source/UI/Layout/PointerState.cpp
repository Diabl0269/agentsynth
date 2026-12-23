#include "UI/Layout/PointerState.h"

// PointerState.cpp -- the only file in Source/ that reads the raw OS pointer (getMouseXYRelative included) and live
// modifiers.

namespace synth::ui {

namespace {
struct Synthetic {
    std::optional<juce::Point<int>> position;
    std::optional<juce::ModifierKeys> modifiers;
};

Synthetic& synthetic() {
    static Synthetic state;
    return state;
}
} // namespace

juce::Point<int> pointerPosition() {
    if (const auto& at = synthetic().position)
        return *at;
    return juce::Desktop::getMousePosition();
}

juce::Point<int> pointerIn(const juce::Component& c) {
    if (const auto& at = synthetic().position)
        return c.getLocalPoint(nullptr, *at);
    return c.getMouseXYRelative();
}

juce::ModifierKeys currentModifiers() {
    if (const auto& mods = synthetic().modifiers)
        return *mods;
    return juce::ModifierKeys::getCurrentModifiersRealtime();
}

bool isAnyMouseButtonDown() { return currentModifiers().isAnyMouseButtonDown(); }

bool isPointerDragging() {
    if (synthetic().modifiers)
        return synthetic().modifiers->isAnyMouseButtonDown();
    return juce::Desktop::getInstance().getMainMouseSource().isDragging();
}

bool isKeyDown(int keyCode) { return juce::KeyPress::isKeyCurrentlyDown(keyCode); }

std::optional<juce::Point<int>> syntheticPointerPosition() { return synthetic().position; }

void setSyntheticPointer(juce::Point<int> screen, juce::ModifierKeys mods) {
    synthetic().position = screen;
    synthetic().modifiers = mods;
}

void clearSyntheticPointer() { synthetic() = {}; }

void usePopupMenuSyntheticPointer(bool on) {
    if (!on) {
        juce::PopupMenu::screenPointerOverride = nullptr;
        return;
    }
    juce::PopupMenu::screenPointerOverride = [] {
        // Off every display when no synthetic event came yet: a menu opened by a key must not see the real cursor.
        static constexpr int nowhere = -100000;
        const auto at = synthetic().position.value_or(juce::Point<int>(nowhere, nowhere));
        return at.toFloat();
    };
}

ScopedSyntheticModifiers::ScopedSyntheticModifiers(juce::ModifierKeys mods)
    : previous_(synthetic().modifiers) {
    synthetic().modifiers = mods;
}

ScopedSyntheticModifiers::~ScopedSyntheticModifiers() { synthetic().modifiers = previous_; }

} // namespace synth::ui
