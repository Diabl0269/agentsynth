// Concern: selection-stepping command rows (select next/previous module on the graph canvas,
// next/previous track on the timeline). Split from MainComponentCommandTable.cpp to stay under the
// file-size cap; assembled by commandTable() there. Two explicit pairs instead of one pair routed by
// resolveEditSurface(): moving track focus itself changes what that reports, so a routed pair would
// flip surfaces between two presses of the same pad.
#include "MainComponent.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace {

bool stepModule(MainComponent& m, int direction) {
    if (m.getGraphEditor().selectAdjacentModule(direction))
        return true;
    m.getStatusBar().showMessage("No modules to select");
    return false;
}

bool stepTrack(MainComponent& m, int direction) {
    if (m.getTimelinePanel().selectAdjacentTrack(direction)) {
        // With the timeline closed nothing shows the step, so a toast names the track it landed on.
        auto& panel = m.getTimelinePanel();
        const auto* header = panel.getTrackHeaderAt(panel.getFocusedTrackIndexForTest());
        const auto* track = header != nullptr ? m.getTimelineDoc().getTrack(header->getTrackId()) : nullptr;
        m.toastHiddenTimeline("Track: " + (track != nullptr ? track->name : juce::String("none")));
        return true;
    }
    m.getStatusBar().showMessage("No tracks to select");
    return false;
}

} // namespace

std::vector<MainComponent::CommandSpec> MainComponent::buildSelectionStepCommandRows() {
    return {
        {AppCommands::selectNextModule,
         "Select Next Module",
         "Select the next module on the graph canvas, left to right",
         "Edit",
         "selectNextModule",
         {},
         [](MainComponent& m) { return stepModule(m, 1); }},
        {AppCommands::selectPreviousModule,
         "Select Previous Module",
         "Select the previous module on the graph canvas, right to left",
         "Edit",
         "selectPreviousModule",
         {},
         [](MainComponent& m) { return stepModule(m, -1); }},
        {AppCommands::openCardEditor, "Open Card Editor",
         "Open the settings of the focused Macros controller, or the editor of the selected card: EQ, instrument map, "
         "shapes, drum machine or plugin",
         "Edit", "cardOpenEditor",
         [](const MainComponent& m) {
             return m.graphEditor.getCardKeyboard().canOpenCardEditor(m.getFocusedComponentForMenu());
         },
         [](MainComponent& m) {
             return m.graphEditor.getCardKeyboard().openCardEditor(m.getFocusedComponentForMenu());
         }},
        {AppCommands::toggleMacroPolarity, "Switch Macro Between Unipolar and Bipolar",
         "Flip the focused Macros controller between unipolar (0 to 1) and bipolar (-1 to +1)", "Edit",
         "cardTogglePolarity",
         [](const MainComponent& m) {
             return m.graphEditor.getCardKeyboard().canTogglePolarity(m.getFocusedComponentForMenu());
         },
         [](MainComponent& m) {
             return m.graphEditor.getCardKeyboard().togglePolarity(m.getFocusedComponentForMenu());
         }},
        {AppCommands::toggleMacroPolarityY, "Switch XY Pad Y Axis Between Unipolar and Bipolar",
         "Flip the Y axis of the focused Macros XY pad between unipolar (0 to 1) and bipolar (-1 to +1)", "Edit",
         "cardTogglePolarityY",
         [](const MainComponent& m) {
             return m.graphEditor.getCardKeyboard().canTogglePolarity(m.getFocusedComponentForMenu(), true);
         },
         [](MainComponent& m) {
             return m.graphEditor.getCardKeyboard().togglePolarity(m.getFocusedComponentForMenu(), true);
         }},
        {AppCommands::selectNextTrack,
         "Select Next Track",
         "Move timeline track selection down one track",
         "Edit",
         "selectNextTrack",
         {},
         [](MainComponent& m) { return stepTrack(m, 1); }},
        {AppCommands::selectPreviousTrack,
         "Select Previous Track",
         "Move timeline track selection up one track",
         "Edit",
         "selectPreviousTrack",
         {},
         [](MainComponent& m) { return stepTrack(m, -1); }},
    };
}
