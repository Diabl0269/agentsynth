// AllEqsTrackListKeyboard.cpp -- the row cursor: Up, Down, Home and End walk it, Return edits, Right ticks, Left
// unticks, P switches the EQ on or off. Tab goes on to the row's clash count, when it has one. Every other key goes on
// to the window, Space and Escape included.
#include "AllEqsTrackListParts.h"
#include <algorithm>

namespace synth::ui {

AllEqsTrackList::Rows::Rows(AllEqsTrackList& list)
    : list_(list) {
    setComponentID("allEqsRows");
    setTitle("Tracks");
    setDescription(
        "Up and Down choose a row, Return edits its EQ, Right and Left tick and untick it, P switches the EQ "
        "on or off.");
    setWantsKeyboardFocus(true);
}

void AllEqsTrackList::Rows::focusGained(FocusChangeType) {
    if (list_.rowUnderCursor() == nullptr)
        list_.cursor_ = list_.startRow();
    list_.showCursor();
}

bool AllEqsTrackList::rowsHaveFocus() const { return rows_->hasKeyboardFocus(false); }

void AllEqsTrackList::focusRows() {
    if (rowUnderCursor() == nullptr)
        cursor_ = startRow();
    rows_->grabKeyboardFocus();
    moveCursorTo(cursor_, true);
}

// The row being edited, else the first one.
juce::String AllEqsTrackList::startRow() const {
    if (const auto* row = directory_.rowOfEq(edited_); row != nullptr && findRow(row->key) != nullptr)
        return row->key;
    const auto stops = cursorStops();
    return stops.size() > 1 ? stops[1] : stops.front();
}

std::vector<juce::String> AllEqsTrackList::cursorStops() const {
    std::vector<juce::String> stops{kPlayingKey};
    for (const auto& key : content_->order())
        if (findRow(key)->getLook().row.kind != EqDirectoryRow::Kind::UnlistedTitle)
            stops.push_back(key);
    return stops;
}

EqTrackListRow* AllEqsTrackList::rowUnderCursor() const { return cursor_.isEmpty() ? nullptr : findRow(cursor_); }

bool AllEqsTrackList::rowKeyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    const auto stops = cursorStops();
    const auto at = std::find(stops.begin(), stops.end(), cursor_);
    const auto step = [&](int by) {
        const int index = at == stops.end() ? 0 : (int)(at - stops.begin()) + by;
        moveCursorTo(stops[(size_t)juce::jlimit(0, (int)stops.size() - 1, index)], true);
        return true;
    };
    if (key.isKeyCode(juce::KeyPress::upKey))
        return step(-1);
    if (key.isKeyCode(juce::KeyPress::downKey))
        return step(1);
    if (key.isKeyCode(juce::KeyPress::homeKey))
        return step(-(int)stops.size());
    if (key.isKeyCode(juce::KeyPress::endKey))
        return step((int)stops.size());

    auto* row = rowUnderCursor();
    if (row == nullptr)
        return false;
    const bool right = key.isKeyCode(juce::KeyPress::rightKey);
    if (right || key.isKeyCode(juce::KeyPress::leftKey)) {
        setTicked(*row, right);
        return true;
    }
    // Pressed like the mouse would: a disabled button stays one.
    const auto press = [](juce::Button& button) {
        if (button.isEnabled())
            button.triggerClick();
        return true;
    };
    if (key.isKeyCode(juce::KeyPress::returnKey)) {
        if (row->getNameButton().isVisible())
            return press(row->getNameButton());
        return row->getAddButton().isVisible() ? press(row->getAddButton()) : true;
    }
    if (key.isKeyCode('P') || key.isKeyCode('p'))
        return row->getPowerButton().isVisible() ? press(row->getPowerButton()) : true;
    return false;
}

// Walking on from a count walks the rows; the keys that act on the row leave the count focused.
bool AllEqsTrackList::countKeyPressed(const juce::KeyPress& key) {
    const bool walks = key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey) ||
                       key.isKeyCode(juce::KeyPress::homeKey) || key.isKeyCode(juce::KeyPress::endKey);
    if (walks && !key.getModifiers().isAnyModifierKeyDown())
        rows_->grabKeyboardFocus();
    return rowKeyPressed(key);
}

bool AllEqsTrackList::countHasFocus() const {
    for (const auto& key : content_->order())
        if (findRow(key)->getCount().hasKeyboardFocus(false))
            return true;
    return false;
}

EqClashCount* AllEqsTrackList::findCount(const juce::String& strip) const {
    auto* row = findRow(strip);
    return row != nullptr && row->showsCount() ? &row->getCount() : nullptr;
}

void AllEqsTrackList::setTicked(const EqTrackListRow& row, bool ticked) {
    const auto strips = stripsOf(row.getLook().row.key);
    if (!strips.has_value() || row.getLook().cell != EqTrackListRow::Cell::Box)
        return;
    if (!ticked)
        compare_->untick(*strips);
    else if (compare_->tickOf(*strips) != EQCompareModel::Tick::On)
        toggleTick(row.getLook().row.key);
}

// `byKeyboard` also scrolls the row into view and moves the screen reader; a press is on the row already.
void AllEqsTrackList::moveCursorTo(const juce::String& key, bool byKeyboard) {
    cursor_ = key;
    showCursor();
    auto* row = rowUnderCursor();
    if (row == nullptr || !byKeyboard)
        return;
    if (row != playing_.get()) {
        const auto& keys = content_->order();
        const int y = (int)(std::find(keys.begin(), keys.end(), key) - keys.begin()) * kRowHeight;
        if (y < viewport_.getViewPositionY())
            viewport_.setViewPosition(0, y);
        else if (y + kRowHeight > viewport_.getViewPositionY() + viewport_.getViewHeight())
            viewport_.setViewPosition(0, y + kRowHeight - viewport_.getViewHeight());
    }
    if (auto* handler = row->getAccessibilityHandler())
        handler->grabFocus();
}

// A row the filter or an edit took away hands the cursor to where a new visit would start.
void AllEqsTrackList::showCursor() {
    const bool focused = rowsHaveFocus();
    if (focused && rowUnderCursor() == nullptr)
        cursor_ = startRow();
    playing_->setCursor(focused && cursor_ == kPlayingKey);
    for (const auto& key : content_->order()) {
        auto* row = findRow(key);
        row->setCursor(focused && cursor_ == key);
        row->getCount().setWantsKeyboardFocus(cursor_ == key && row->showsCount());
    }
}

} // namespace synth::ui
