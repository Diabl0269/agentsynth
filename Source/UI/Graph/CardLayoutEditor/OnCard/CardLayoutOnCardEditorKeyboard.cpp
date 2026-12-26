// CardLayoutOnCardEditorKeyboard.cpp -- the on-card editor's keys: the rebindable arrow keys nudge the
// focused control (1 px, Shift 8 px) and write once the keys settle, Esc cancels a drag or the session,
// each move is announced. Alt+arrows, Shift+Alt+arrows and Shift+Alt+0 on a lane control are in ...LaneKeyboard.cpp.
// docs/layout/module-card-layout.md#accessibility.
#include "CardLayoutHeaderPanel.h"
#include "CardLayoutOnCardEditor.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/FocusRegion.h"
#include <utility>

namespace synth::ui {

namespace {

struct NudgeKey {
    const char* actionId;
    int keyCode;
    int dx;
    int dy;
    bool big;
};

// The default of each action is its arrow, with Shift for the big step (ShortcutManagerDefaults.cpp).
const NudgeKey kNudgeKeys[] = {
    {"layoutEditorNudgeLeft", juce::KeyPress::leftKey, -1, 0, false},
    {"layoutEditorNudgeRight", juce::KeyPress::rightKey, 1, 0, false},
    {"layoutEditorNudgeUp", juce::KeyPress::upKey, 0, -1, false},
    {"layoutEditorNudgeDown", juce::KeyPress::downKey, 0, 1, false},
    {"layoutEditorNudgeLeftBig", juce::KeyPress::leftKey, -1, 0, true},
    {"layoutEditorNudgeRightBig", juce::KeyPress::rightKey, 1, 0, true},
    {"layoutEditorNudgeUpBig", juce::KeyPress::upKey, 0, -1, true},
    {"layoutEditorNudgeDownBig", juce::KeyPress::downKey, 0, 1, true},
};

} // namespace

bool CardLayoutOnCardEditor::matchesAction(const juce::KeyPress& press, const char* actionId,
                                           const juce::KeyPress& fallback) const {
    if (shortcuts_ == nullptr)
        return press == fallback;
    return ShortcutManager::keyPressMatches(shortcuts_->getBinding(actionId), press);
}

// `key` is the control whose outline holds focus. A key the editor does not use is left to bubble.
bool CardLayoutOnCardEditor::handleKey(const juce::String& key, const juce::KeyPress& press) {
    if (closed_)
        return false;
    if (keyPressed(press))
        return true;
    if (drag_.pressed)
        return false;
    if (key == "tempoSync" && hasSyncLooks() && press == juce::KeyPress(juce::KeyPress::spaceKey)) {
        flipSync();
        return true;
    }
    if (isRemoveKey(press)) {
        removeControl(key);
        return true;
    }
    if (handleLaneKey(key, press))
        return true;
    for (const auto& nudgeKey : kNudgeKeys) {
        const auto mods = nudgeKey.big ? juce::ModifierKeys::shiftModifier : juce::ModifierKeys::noModifiers;
        if (!matchesAction(press, nudgeKey.actionId, juce::KeyPress(nudgeKey.keyCode, mods, 0)))
            continue;
        const int step = nudgeKey.big ? oncard::kNudgeBigStep : oncard::kNudgeStep;
        nudge(key, nudgeKey.dx * step, nudgeKey.dy * step);
        return true;
    }
    return false;
}

bool CardLayoutOnCardEditor::isUndoOrRedo(const juce::KeyPress& press) const {
    const auto cmd = juce::ModifierKeys::commandModifier;
    return matchesAction(press, "undo", juce::KeyPress('z', cmd, 0)) ||
           matchesAction(press, "redo", juce::KeyPress('z', cmd | juce::ModifierKeys::shiftModifier, 0));
}

// Backspace (rebindable), or Delete.
bool CardLayoutOnCardEditor::isRemoveKey(const juce::KeyPress& press) const {
    return matchesAction(press, "layoutEditorRemoveControl",
                         juce::KeyPress(juce::KeyPress::backspaceKey, juce::ModifierKeys::noModifiers, 0)) ||
           press == juce::KeyPress(juce::KeyPress::deleteKey, juce::ModifierKeys::noModifiers, 0);
}

// Takes the focused control off the card exactly as the panel's Hide from card does (it goes to the More row,
// shrinks away, and is one undo step); every outlined control can be, panel-only ones too.
void CardLayoutOnCardEditor::removeControl(const juce::String& paramId) {
    const int cell = indexOfCell(paramId);
    if (cell < 0 || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    hideControl(paramId);
    announce(caption + " removed");
}

// Esc: an open panel (the control's or Add control) closes first, then a drag in progress goes back, else the session
// is cancelled. It reaches here from the outlines (through handleKey) and from the bar's buttons, which leave the key
// to bubble.
// Undo and redo are the app's: the key is left to bubble to it (false), but a nudge still waiting to be written
// is written first, so it is a step of its own that the undo then takes back.
bool CardLayoutOnCardEditor::keyPressed(const juce::KeyPress& key) {
    if (closed_)
        return false;
    if (isUndoOrRedo(key)) {
        flushNudge();
        return false;
    }
    // Tab and Shift+Tab are the app's region cycle (FocusRegion.h); in a session they walk its own controls instead,
    // or the keyboard could never get from a control to the bar.
    if (const auto forward = focusCycleDirection(key, shortcuts_)) {
        walkFocus(*forward);
        return true;
    }
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (panel_ != nullptr || addPanel_ != nullptr || headerPanel_ != nullptr)
        dismissPanel();
    else if (widthDrag_.active) // with the keys in the session, the press reaches it before the window's listener
        cancelWidthDrag();
    else if (drag_.pressed)
        cancelDrag();
    else
        cancel();
    return true;
}

// The next or the previous stop of the session, round both ends; from none of them, the first or the last.
void CardLayoutOnCardEditor::walkFocus(bool forward) {
    const auto traverser = createKeyboardFocusTraverser();
    std::vector<juce::Component*> stops;
    for (auto* stop : traverser->getAllComponents(this))
        if (stop->getWantsKeyboardFocus() && stop->isShowing() && stop->isEnabled())
            stops.push_back(stop);
    if (stops.empty())
        return;
    const auto count = (int)stops.size();
    const auto at = std::find(stops.begin(), stops.end(), juce::Component::getCurrentlyFocusedComponent());
    const int index =
        at == stops.end() ? (forward ? 0 : count - 1) : ((int)(at - stops.begin()) + (forward ? 1 : count - 1)) % count;
    stops[(size_t)index]->grabKeyboardFocus();
}

// The control moves at once, under the key; the write waits until the keys stop for a moment, so a
// held arrow is one write and one glide for whatever it pushed.
void CardLayoutOnCardEditor::nudge(const juce::String& key, int dx, int dy) {
    int cell = indexOfCell(key);
    if (cell < 0 || cells_[(size_t)cell].panelOnly || cells_[(size_t)cell].lane)
        return; // a lane control moves by slot and nudges by Shift+Alt (CardLayoutOnCardEditorLaneKeyboard.cpp)
    if (isFlowSection(cells_[(size_t)cell].section))
        return moveFlowByKey(key, dx + dy < 0 ? -1 : 1);
    if (nudgeKey_ != key) {
        flushNudge();
        cell = indexOfCell(key);
        if (cell < 0)
            return;
        nudgeKey_ = key;
        nudgeStart_ = cells_[(size_t)cell].rect;
    }
    const auto before = cells_[(size_t)cell].rect;
    const auto after = clampToSection(cell, before.translated(dx, dy));
    if (after == before)
        return;
    moveCellTo(cell, after);
    announce(
        oncard::describeMove(cells_[(size_t)cell].caption, after.getX() - before.getX(), after.getY() - before.getY()));
    startTimer(kNudgeSettleMs);
}

void CardLayoutOnCardEditor::timerCallback() { flushNudge(); }

void CardLayoutOnCardEditor::flushNudge() {
    stopTimer();
    flushPendingHide();
    flushLaneNudge();
    if (nudgeKey_.isEmpty())
        return;
    const auto key = std::exchange(nudgeKey_, juce::String());
    if (const int cell = indexOfCell(key); cell >= 0)
        commitMove(cell, cells_[(size_t)cell].rect, nudgeStart_, false);
}

void CardLayoutOnCardEditor::announce(const juce::String& text) {
    lastAnnouncement_ = text;
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

} // namespace synth::ui
