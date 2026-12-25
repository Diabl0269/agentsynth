// Concern: the Undo History's rows from the undo manager's history. A row means "the project as this step left it",
// so a click on a done step undoes every step above it and a click on a dimmed one redoes up to it, as Logic's Undo
// History and Cubase's Edit History do: later steps stay listed, dimmed, until a new edit replaces them.
#include "UI/Chrome/UndoHistory/UndoHistoryRows.h"

namespace synth::undo_history {

std::vector<Row> rowsFor(const AppUndoManager::History& history) {
    std::vector<Row> rows;
    const int done = (int)history.done.size();
    for (int i = (int)history.undone.size(); --i >= 0;) {
        const auto& step = history.undone[(size_t)i];
        rows.push_back({step.id, step.label, step.detail, true, false, i + 1});
    }
    for (int i = done; --i >= 0;) {
        const auto& step = history.done[(size_t)i];
        rows.push_back({step.id, step.label, step.detail, false, i == done - 1, (i + 1) - done});
    }
    rows.push_back({kStartId, "Start", "Before every step above", false, done == 0, -done});
    return rows;
}

int stepsTo(const AppUndoManager::History& history, int id) {
    for (const auto& row : rowsFor(history))
        if (row.id == id)
            return row.steps;
    return 0;
}

} // namespace synth::undo_history
