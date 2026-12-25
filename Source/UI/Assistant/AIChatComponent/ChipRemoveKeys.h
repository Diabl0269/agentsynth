#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

/**
 * Backspace or Delete on a chip above the request field (or on its x) removes that chip, the same for every chip of the
 * chat: the card quote, the word replies and the selection. Attach one to the chip and to its x. The key is always
 * consumed there, so it never reaches the app, where it would delete the cards or clips a selection chip names.
 */
class ChipRemoveKeys final : public juce::KeyListener {
public:
    explicit ChipRemoveKeys(std::function<void()> remove)
        : remove_(std::move(remove)) {}

    static bool isRemoveKey(const juce::KeyPress& key) {
        return (key.isKeyCode(juce::KeyPress::backspaceKey) || key.isKeyCode(juce::KeyPress::deleteKey)) &&
               !key.getModifiers().isAnyModifierKeyDown();
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (!isRemoveKey(key))
            return false;
        // Removing a chip deletes it and this listener with it: call a copy, and touch nothing of this afterwards.
        if (auto remove = remove_)
            remove();
        return true;
    }

private:
    std::function<void()> remove_;
};

} // namespace synth
