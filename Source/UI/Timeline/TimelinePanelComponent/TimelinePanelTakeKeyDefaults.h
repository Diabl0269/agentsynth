#pragma once

#include "ShortcutManager/ShortcutManager.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The take lanes' keys with no ShortcutManager installed: the defaults resetToDefaults() gives them.
namespace synth::ui::takekeys {

inline constexpr int kLaneMods = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;

inline const juce::KeyPress kSolo('t', juce::ModifierKeys(), 0);
inline const juce::KeyPress kInsert('t', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);
inline const juce::KeyPress kMakeSound('m', kLaneMods, 0);
inline const juce::KeyPress kUp(juce::KeyPress::upKey, kLaneMods, 0);
inline const juce::KeyPress kDown(juce::KeyPress::downKey, kLaneMods, 0);
inline const juce::KeyPress kComp(juce::KeyPress::returnKey, kLaneMods, 0);
inline const juce::KeyPress kKeep('k', kLaneMods | juce::ModifierKeys::shiftModifier, 0);

// A real Ctrl+L on the Mac; off the Mac Cmd is Ctrl, where Ctrl+L is Auto Arrange, so the chord adds Alt.
inline juce::KeyPress toggleDefault() noexcept {
    const bool mac = ShortcutManager::hostDefaultsPlatform() == ShortcutManager::DefaultsPlatform::Mac;
    return juce::KeyPress(
        'l',
        mac ? juce::ModifierKeys::ctrlModifier : juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier, 0);
}

} // namespace synth::ui::takekeys
