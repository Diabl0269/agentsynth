#pragma once

// MacroSnapshotCables.h -- the cables on a macro's snapshot ring. The node that holds a macro's snapshots has no card,
// so the canvas asks here where they are drawn. Message thread only. See docs/modules/snapshots.md#on-a-macros-card.
#include "UI/Graph/GraphEditor/GraphEditorTypes.h"
#include <cstdint>
#include <unordered_map>
#include <vector>

class GraphEditor;

namespace synth {
struct Macro;
}

namespace synth::ui {

/** Adds the cables that end on the rings of the canvas' macros, each to the edge of its open macro. */
void appendMacroSnapshotCables(GraphEditor& editor, std::vector<graph_editor_types::VisibleCable>& cables);

/** Adds the snapshots node of every macro under a folded card to `foldedOver`, which maps node ids to the outermost
 *  folded macro. */
void addMacroSnapshotNodes(GraphEditor& editor, std::unordered_map<std::uint32_t, const Macro*>& foldedOver);

/** Ends `cable` on the folded card of `macro`, on the open panel's knob or on the button; false when it is no cable on
 *  that macro's own ring. */
bool endOnMacroSnapshots(GraphEditor& editor, const Macro& macro, juce::Point<int> cardPosition,
                         graph_editor_types::VisibleCable& cable);

} // namespace synth::ui
