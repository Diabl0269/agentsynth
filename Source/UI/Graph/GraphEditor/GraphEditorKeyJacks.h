#pragma once

// The Parametric EQ's key jacks (docs/modules/fx-modules.md#dynamic-bands): its card shows every wired key and the next
// free one, so plugging or unplugging one changes the jacks. Called inside the edit that moved the cable, so the room a
// taller card takes is part of the same undo step.

class GraphEditor;

namespace synth::ui {

/** Re-reads which keys are plugged and lays out each card whose key jacks changed. */
void syncKeyJacks(GraphEditor& editor);

} // namespace synth::ui
