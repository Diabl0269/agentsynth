// AutomationLaneEditor -- the menu of one point, and its hover value label as a button onto the value box. The class
// is declared in AutomationLaneEditor.h.

#include "AppUndoManager.h"
#include "AutomationLaneEditor.h"
#include "AutomationLanes/AutomationToolMapping.h"
#include "UI/Layout/DestructiveRow.h"

namespace synth::ui {

void AutomationLaneEditor::showHandleContextMenu(double beat, juce::Point<int> pos) {
    const auto laneId = laneId_;
    juce::PopupMenu menu;

    juce::PopupMenu::Item edit(juce::String::fromUTF8("Edit value\xe2\x80\xa6"));
    edit.itemID = 1;
    edit.shortcutKeyDescription = juce::String::fromUTF8("\xe2\x86\xa9"); // Return
    edit.action = [safe = juce::Component::SafePointer<AutomationLaneEditor>(this), beat] {
        if (safe != nullptr)
            safe->openValueField(beat);
    };
    menu.addItem(std::move(edit));

    juce::PopupMenu::Item remove("Delete point");
    remove.itemID = 2;
    remove.shortcutKeyDescription = juce::String::fromUTF8("\xe2\x8c\xab"); // Delete
    remove.action = [safe = juce::Component::SafePointer<AutomationLaneEditor>(this), laneId, beat] {
        if (safe == nullptr)
            return;
        auto* editor = safe.getComponent();
        auto mutate = [editor, laneId, beat] { editor->doc_->removeBreakpoint(laneId, beat); };
        if (editor->undoManager_)
            editor->undoManager_->recordTimelineChange(*editor->doc_, mutate);
        else
            mutate();
        editor->repaint();
    };
    synth::ui::addDestructiveItem(menu, std::move(remove));
    showContextMenu(menu, pos);
}

// The menu key with exactly one point selected: that point's menu, beside it.
bool AutomationLaneEditor::showCursorPointMenu() {
    const auto cursor = selection_.getCursor();
    if (!cursor.has_value() || selection_.size() != 1 || !selection_.contains(*cursor))
        return false;
    const auto picked = typedPoints({*cursor});
    if (picked.empty())
        return false;
    showHandleContextMenu(*cursor, pointPosition(picked.front()).roundToInt());
    return true;
}

// The label is a button only where a press is otherwise the pointer's: never under a Draw, Erase or Range stroke.
bool AutomationLaneEditor::labelTakesPress() const {
    if (editTool_.has_value())
        return *editTool_ == EditTool::Select;
    return tool_ == Tool::Pointer;
}

// The label and the gap between it and its point, so the pointer can travel from one to the other.
bool AutomationLaneEditor::overBubbleZone(juce::Point<int> pos) const {
    if (!bubbleBeat_.has_value() || !bubble_.isShown() || valueField_.isOpen() || !labelTakesPress())
        return false;
    const auto anchor = bubble_.getAnchor();
    const auto box = bubble_.getBounds();
    if (!anchor.has_value() || box.isEmpty())
        return false;
    const int y = juce::roundToInt(anchor->y);
    return box.withTop(juce::jmin(box.getY(), y)).withBottom(juce::jmax(box.getBottom(), y)).contains(pos);
}

void AutomationLaneEditor::setBubbleHover(bool hover) {
    if (bubbleHover_ == hover)
        return;
    bubbleHover_ = hover;
    bubble_.setHovered(hover);
    updateMouseCursor();
}

// A click on the label turns it into the value box. A point under the pointer wins, so the label never steals a
// neighbour's drag.
bool AutomationLaneEditor::pressBubble(const juce::MouseEvent& e) {
    const auto pos = e.getPosition();
    if (e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown() || !bubbleBeat_.has_value() ||
        !bubble_.isShown() || !labelTakesPress() || !bubble_.getBounds().contains(pos) || hitTestHandle(pos))
        return false;
    return openValueField(*bubbleBeat_, bubble_.getBounds().getCentre());
}

} // namespace synth::ui
