#pragma once

#include "ShortcutManager/ShortcutManager.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** True for the "insert a point after the cursor point" key of every point editor with ordered dots (the curve
 *  editor and the automation lanes): the physical Control key with T and no Shift or Alt. On the Mac Control is
 *  distinct from Cmd (Cmd+T is the app's Add Track, so it never counts here); elsewhere Cmd is Ctrl, so the one
 *  flag stands for both. docs/control/point-editing.md is the key map this belongs to. */
inline bool isInsertPointKey(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (mods.isShiftDown() || mods.isAltDown() || !mods.isCtrlDown())
        return false;
#if JUCE_MAC
    if (mods.isCommandDown())
        return false;
#endif
    const auto code = (juce::juce_wchar)key.getKeyCode();
    const auto upper = juce::CharacterFunctions::toUpperCase(code); // not-ui-text: key code, not displayed
    return upper == (juce::juce_wchar)'T';
}

/** True for the scale chord's modifiers: the physical Control key with Alt (Option), no Cmd on the Mac. Control+Option+
 *  arrows are free on every platform (plain Control+arrows are Mission Control on the Mac, and Ctrl is Cmd elsewhere,
 *  where Cmd+arrows glide the timeline). Shift is allowed: a finer scale step. */
inline bool isScaleChord(const juce::ModifierKeys& mods) {
    if (!mods.isAltDown() || !mods.isCtrlDown())
        return false;
#if JUCE_MAC
    return !mods.isCommandDown();
#else
    return true;
#endif
}

/** True for the fine move's modifiers: the physical Control key with Shift, no Alt and no Cmd on the Mac.
 * Control+Shift+ arrows are free on every platform (plain Control+arrows are Mission Control on the Mac; Cmd+Shift+Up
 * is the transport-bar reach there, and Cmd has no part in this chord). This is the ONLY definition of the fine move:
 * every point editor reads it through pointKeyAction, never from the modifiers themselves. */
inline bool isFineChord(const juce::ModifierKeys& mods) {
    if (!mods.isShiftDown() || !mods.isCtrlDown() || mods.isAltDown())
        return false;
#if JUCE_MAC
    return !mods.isCommandDown();
#else
    return true;
#endif
}

/** An arrow chord as tooltips spell it: the modifiers as every shortcut is shown, then "arrows". */
inline juce::String arrowChordLabel(int modifierFlags) {
    const juce::KeyPress left(juce::KeyPress::leftKey, juce::ModifierKeys(modifierFlags), 0);
    return ShortcutManager::keyPressToDisplayString(left).upToLastOccurrenceOf("Left", false, false) + "arrows";
}

/** The tooltip text of the move chord (Alt+arrows). */
inline juce::String moveChordLabel() { return arrowChordLabel(juce::ModifierKeys::altModifier); }

/** The tooltip text of the chord isFineChord accepts; every point editor's tooltip shows it. */
inline juce::String fineChordLabel() {
    return arrowChordLabel(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier);
}

/** One press of the shared key map (docs/control/point-editing.md), decoded once for every point editor. Each editor
 *  switches on `kind` and consumes only the actions it supports; a new key is added here and in that switch. */
struct PointKeyAction {
    enum class Kind {
        none,
        pick,      // Left / Right
        extend,    // Shift+Left / Shift+Right
        value,     // Up / Down (Shift: coarse)
        move,      // Alt+arrows (normal) / Ctrl+Shift+arrows (fine) / Alt+Shift+Left/Right (may pass a neighbour)
        scale,     // Ctrl+Alt+arrows (plus Shift: a finer step): spread / pull together about the selection's middle
        selectAll, // Cmd+A
        copy,      // Cmd+C
        paste,     // Cmd+V
        duplicate, // Cmd+D
        insert,    // Ctrl+T
        remove,    // Delete / Backspace
        clear      // Escape
    };
    enum class Size { normal, coarse, fine };
    Kind kind = Kind::none;
    int side = 0;      // -1 Left / Down, +1 Right / Up
    bool time = false; // a move along time (Left / Right) rather than value
    Size size = Size::normal;
    bool plain = false; // no modifier held at all
    bool pass = false;  // a move that may pass its neighbour: Option+Shift+arrows
};

inline PointKeyAction pointKeyAction(const juce::KeyPress& key) {
    using K = PointKeyAction::Kind;
    using S = PointKeyAction::Size;
    const auto mods = key.getModifiers();
    const bool shift = mods.isShiftDown();
    const bool alt = mods.isAltDown();
    PointKeyAction action;
    action.plain = !mods.isAnyModifierKeyDown();
    if (isScaleChord(mods)) {
        const int arrow = key.getKeyCode();
        const bool horizontal = arrow == juce::KeyPress::leftKey || arrow == juce::KeyPress::rightKey;
        if (horizontal || arrow == juce::KeyPress::upKey || arrow == juce::KeyPress::downKey) {
            action.kind = K::scale;
            action.time = horizontal;
            action.side = arrow == juce::KeyPress::rightKey || arrow == juce::KeyPress::upKey ? 1 : -1;
            action.size = shift ? S::fine : S::normal;
        }
        return action;
    }
    if (isFineChord(mods)) {
        const int arrow = key.getKeyCode();
        const bool horizontal = arrow == juce::KeyPress::leftKey || arrow == juce::KeyPress::rightKey;
        if (horizontal || arrow == juce::KeyPress::upKey || arrow == juce::KeyPress::downKey) {
            action.kind = K::move;
            action.time = horizontal;
            action.side = arrow == juce::KeyPress::rightKey || arrow == juce::KeyPress::upKey ? 1 : -1;
            action.size = S::fine;
        }
        return action;
    }
    if (mods.isCommandDown() || mods.isCtrlDown()) {
        if (shift || alt)
            return action;
        if (isInsertPointKey(key)) {
            action.kind = K::insert;
            return action;
        }
        const int code = key.getKeyCode();
        action.kind = code == 'A'   ? K::selectAll
                      : code == 'C' ? K::copy
                      : code == 'V' ? K::paste
                      : code == 'D' ? K::duplicate
                                    : K::none;
        return action;
    }
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
        action.kind = K::remove;
        return action;
    }
    if (code == juce::KeyPress::escapeKey) {
        action.kind = K::clear;
        return action;
    }
    const bool left = code == juce::KeyPress::leftKey, right = code == juce::KeyPress::rightKey;
    const bool up = code == juce::KeyPress::upKey, down = code == juce::KeyPress::downKey;
    if (!left && !right && !up && !down)
        return action;
    action.time = left || right;
    action.side = right || up ? 1 : -1;
    if (alt) {
        // Alt moves and stops at the neighbour; Alt+Shift is the same move allowed to pass it (a lane with two or more
        // points selected reads Alt+Shift as a stretch before this decode).
        action.kind = shift && !action.time ? K::none : K::move; // Alt+Shift+Up/Down is not a move
        action.pass = shift;
    } else if (action.time) {
        action.kind = shift ? K::extend : K::pick;
    } else {
        action.kind = K::value;
        action.size = shift ? S::coarse : S::normal;
    }
    return action;
}

} // namespace synth::ui
