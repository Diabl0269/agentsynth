#pragma once

#include "AI/PlanRevert/PlanRevert.h"
#include <functional>
#include <memory>
#include <vector>

namespace synth {

class TempoMapData; // Transport/TempoMap.h

// Concern: what an assistant card (edit plan or built song) needs to take its change back and put it back.

/** The live project around one apply, kept with the message for this session. Dropped when a project is opened,
 *  because the snapshots belong to the project they were taken in. */
struct CardUndoState {
    std::shared_ptr<const planrevert::PlanSnapshot> before, after;
    bool usable() const { return before != nullptr && after != nullptr; }
};

/** Where a card stands: not applied yet, in the project, or taken back. */
enum class CardPhase : int { notApplied, applied, undone };

/** What a card calls to act on its own change. All run on the message thread, inside the card's click. */
struct CardUndoHooks {
    std::function<bool()> canUndo;                            // snapshots exist for this card
    std::function<std::vector<planrevert::Conflict>()> probe; // what an Undo would overwrite right now
    std::function<bool(bool keepMine)> undo;                  // true when the project was changed back
    std::function<bool()> applyAgain;                         // true when the change is in the project again
    const TempoMapData* meter = nullptr;                      // the song's bar lines, for the preview's bar numbers
};

} // namespace synth
