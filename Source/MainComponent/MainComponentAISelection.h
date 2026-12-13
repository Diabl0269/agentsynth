#pragma once

#include "UI/Assistant/AIChatComponent/SelectionContext.h"

class GraphEditor;
namespace synth {
class TimelineDoc;
namespace ui {
class TimelinePanelComponent;
}
} // namespace synth

/** What is selected in the project now, as the AI panel's selection chips name it: the canvas cards (by the titles
 * their cards show, numbered when two share one), the timeline clips, a bar range, the tracks (only when no clip or
 * range is selected: those lines name their tracks already) and the piano roll's selected notes. Message thread only.
 */
synth::selectionctx::Snapshot readAISelection(GraphEditor& graph, synth::ui::TimelinePanelComponent& timeline,
                                              const synth::TimelineDoc& doc, double beatsPerBar);
