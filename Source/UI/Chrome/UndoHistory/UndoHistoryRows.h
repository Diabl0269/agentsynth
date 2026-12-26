#pragma once

// UndoHistoryRows.h -- what the Undo History lists, worked out from AppUndoManager::getHistory() with no components
// (docs/layout/undo-history.md): newest step on top, the steps a redo would bring back above the current one and
// dimmed, and a "Start" row at the bottom for the state before every step.
#include "AppUndoManager.h"
#include <vector>

namespace synth::undo_history {

/** The id of the bottom row, the state before the oldest step the history still holds. */
constexpr int kStartId = 0x7ffffff0;

struct Row {
    int id = 0;
    juce::String text, detail;
    bool undone = false;  // a redo brings it back: listed dimmed
    bool current = false; // the project is as this step left it
    int steps = 0;        // what a click on it asks AppUndoManager::jumpBy for
};

/** Newest first. Never empty: the Start row is always there. */
std::vector<Row> rowsFor(const AppUndoManager::History& history);

/** The jump a click on row `id` makes (0 for the current row or an id not listed). */
int stepsTo(const AppUndoManager::History& history, int id);

} // namespace synth::undo_history
