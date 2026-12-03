#pragma once

// ChatHistoryPicker.h -- the AI chat's history list: one compact, scrolling popover (the shared ModMatrixPicker list,
// which builds only the rows in view) with a title and date per saved chat and a "Clear my history" strip under it.
// Choosing a row opens that one chat; nothing else is built until then. A row's own menu (right-click, or Shift+F10 on
// the highlighted row) renames it in place, pins it to the top or deletes it; F2 renames the highlighted row.
#include "AI/LocalHistoryStore.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>
#include <vector>

namespace synth::chat_history {

struct Entry {
    juce::String id;
    juce::String title;   // empty = "Untitled"
    juce::String date;    // already readable ("18 Aug 2026")
    juce::String project; // the project the chat built, shown under the title; empty = none
    bool pinned = false;  // pinned rows list first, in the order given
};

struct Hooks {
    std::function<void(const juce::String& id)> onOpen; // a row was chosen (click or Return)
    std::function<void()> onClear;                      // the "Clear my history" button was pressed
    std::function<void()> onClosed;                     // the list is gone, however it closed (Esc, outside, a pick)
    std::function<void(const juce::String& id, const juce::String& newTitle)> onRename; // typed in the row, Return
    std::function<void(const juce::String& id, bool pinned)> onPin;                     // the new state
    std::function<void(const juce::String& id)> onDeleteOne;                            // "Delete this chat"
};

/** The rows in the order the picker lists them: pinned first, each group keeping the given order (which is newest
 *  first). `entries` stays as it is. */
std::vector<Entry> orderedEntries(const std::vector<Entry>& entries);

/** The list popover's content, ready for launchPopover. `onClear` runs after the list has closed. `entries` come
 *  newest first. */
std::unique_ptr<juce::Component> makePicker(const std::vector<Entry>& entries, Hooks hooks);

/** Replaces the rows of a picker `makePicker` made (the list can fill or change after it opened); the new rows fade in
 *  and the search text stays. Choosing a row opens the chat of the new entries. */
void setEntries(juce::Component& picker, const std::vector<Entry>& entries);

// ---- Test seams (the content is a juce::Component the caller does not see the type of) ----
/** Rows the search lets through (every chat while it is empty), built or not. */
int listedCountForTest(juce::Component& picker);
/** Row components that exist right now: the rows in view plus a few, however long the list. */
int builtRowCountForTest(juce::Component& picker);
/** Texts of every row the search lets through, in order. */
std::vector<juce::String> visibleTitlesForTest(juce::Component& picker);
/** The second lines (the dates) of those rows. */
std::vector<juce::String> visibleDatesForTest(juce::Component& picker);
/** Sends a key to the list as typing in its search field would (Up, Down, Return, Escape). */
bool sendKeyForTest(juce::Component& picker, const juce::KeyPress& key);
/** Chooses the nth visible row as a click on it would. */
void chooseRowForTest(juce::Component& picker, int visibleIndex);
/** Presses the "Clear my history" button as a click on it would. */
void pressClearForTest(juce::Component& picker);
int heightForTest(juce::Component& picker);
/** Ids of the rows now listed (pinned first), in row order. */
std::vector<juce::String> listedIdsForTest(juce::Component& picker);
/** The menu the nth visible row's right-click opens (Rename, Pin or Unpin, Delete this chat); each item's action is
 *  what choosing it does. */
juce::PopupMenu rowMenuForTest(juce::Component& picker, int visibleIndex);
/** Asks for the nth visible row's menu as a right-click on it does (the menu goes to `menuLauncherForTest`, else
 * shows). */
void rightClickRowForTest(juce::Component& picker, int visibleIndex);
/** The inline rename field while it is open, else null. Setting its text then `finishRenameForTest(true)` is Return. */
juce::TextEditor* renameEditorForTest(juce::Component& picker);
void finishRenameForTest(juce::Component& picker, bool commit);
/** When set, a row menu is handed here (with the area it points at, empty for the pointer) instead of being shown. */
std::function<void(juce::PopupMenu&, const std::optional<juce::Rectangle<int>>&)>& menuLauncherForTest();

} // namespace synth::chat_history
