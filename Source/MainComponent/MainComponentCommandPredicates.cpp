// MainComponentCommandPredicates.cpp -- the isActive predicates MainComponentCommandTable.cpp's
// table rows share (split, purely to keep that file under the repo's 1,000-line cap --
// registering the Mixer edit surface pushed it over; no behaviour change). MainComponent is
// declared in MainComponent.h; the table itself and the named perform() bodies stay in
// MainComponentCommandTable.cpp.
#include "MainComponent.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

// ---- Named isActive predicates shared by more than one row ----

bool MainComponent::hasSelection() const { return graphEditor.getSelectionCount() > 0; }

bool MainComponent::canGroupSelection() const { return graphEditor.getSelectionCount() > 1 || touchesAnyMacro(); }

bool MainComponent::touchesAnyMacro() const {
    for (auto nodeId : graphEditor.getSelectedNodes()) {
        if (graphEditor.getMacroController().macroForNode(nodeId) != nullptr)
            return true;
    }
    return false;
}

// The lane editor the point commands act on: the one holding focus, else the lane last shown or focused.
synth::ui::AutomationLaneEditor* MainComponent::activeLaneEditor() const {
    if (auto* focused = timelinePanel.getAutomationLanes().focusedEditor())
        return focused;
    return timelinePanel.getAutomationLanes().editorFor(timelinePanel.getSelectedAutomationLane());
}

// The lane the lane commands act on: the one whose editor or header holds focus, else the lane last shown or focused.
synth::LaneId MainComponent::activeLane() const {
    const auto focused = timelinePanel.getAutomationLanes().focusedLane();
    return focused.isValid() ? focused : timelinePanel.getSelectedAutomationLane();
}

// The focused component when it sits in a timeline lane or mod row, else null (the canvas selection then decides).
const juce::Component* MainComponent::replaceShortcutLaneFocus() const {
    const auto& lanes = timelinePanel.getAutomationLanes();
    const auto* focused = getFocusedComponentForMenu();
    if (!bottomDock.isTimelineShowing() || focused == nullptr)
        return nullptr;
    return lanes.modulatorRowOwning(focused) != nullptr || lanes.laneOwning(focused).isValid() ? focused : nullptr;
}

// Replace Module With... means "swap what this is about": on a focused mod row its source (the row's Change source
// picker), on a focused automation lane its parameter (the Change parameter picker), both right in the timeline; with
// a canvas card selected, the card's Replace with... picker.
bool MainComponent::canReplaceModuleFromShortcut() const {
    if (const auto* focused = replaceShortcutLaneFocus())
        return timelinePanel.getAutomationLanes().canOpenReplacePicker(focused);
    return graphEditor.getCardKeyboard().canReplaceSelectedModule();
}

bool MainComponent::replaceModuleFromShortcut() {
    if (const auto* focused = replaceShortcutLaneFocus())
        return timelinePanel.getAutomationLanes().openReplacePicker(focused);
    return graphEditor.getCardKeyboard().replaceSelectedModule();
}

// True while the active lane editor has a point selected.
bool MainComponent::hasPointSelection() const {
    const auto* editor = activeLaneEditor();
    return editor != nullptr && !editor->getPointSelection().isEmpty();
}

// The Copy/Paste/Duplicate/Cut/Repeat block: each routes by resolveEditSurface(), but the exact
// per-surface predicate differs by command (see each case) -- moved verbatim out of the former
// per-command switches in MainComponent::getCommandInfo, now selected by id in one place.
// Mixer is inactive for all five -- its own keyboard verbs (Left/Right/Up/Down/M/S/R) are
// resolved directly by MixerPanelComponent::keyPressed, never through this table.
bool MainComponent::isEditSurfaceCommandActive(juce::CommandID id) const {
    switch (id) {
    case AppCommands::copySelection:
        switch (resolveEditSurface()) {
        case EditSurface::TimelineClips:
            // getClipSelection() has no const overload; hasClipSelection() answers the same
            // !clipSelection_.isEmpty() question and is const, so getCommandInfo (const-context
            // predicate) uses it here in place of the non-const getClipSelection().size() > 0
            // the perform-side action code below still uses for its status-bar count. A live range
            // (the Range tool) is copyable too.
            return timelinePanel.hasClipSelection() || timelinePanel.hasRangeSelection();
        case EditSurface::PianoRoll:
            if (auto& drum = timelinePanel.getDrumMachine(); drum.isOpen())
                return drum.canCopySelection();
            return timelinePanel.getPianoRoll().hasNoteSelection();
        case EditSurface::AutomationLane:
            return hasPointSelection();
        case EditSurface::Graph:
            return graphEditor.getSelectionCount() > 0;
        case EditSurface::AudioEditor:
        case EditSurface::Mixer:
            return false; // no clipboard model on the mixer
        }
        break;
    case AppCommands::pasteGrowSection:
        // Only the timeline's clips grow a section; every other surface would just paste, which Paste already does.
        return resolveEditSurface() == EditSurface::TimelineClips && timelinePanel.canPasteClips();
    case AppCommands::pasteSelection:
        switch (resolveEditSurface()) {
        case EditSurface::TimelineClips:
            return timelinePanel.canPasteClips();
        case EditSurface::PianoRoll:
            if (auto& drum = timelinePanel.getDrumMachine(); drum.isOpen())
                return drum.canPasteSelection();
            // canPasteNotes() is BOTH halves: a non-empty note clipboard AND an open clip. A roll
            // with nothing open has nowhere to put the block, so the row greys out rather than
            // silently discarding a paste.
            return timelinePanel.getPianoRoll().canPasteNotes();
        case EditSurface::AutomationLane:
            return activeLaneEditor() != nullptr && activeLaneEditor()->canPastePoints();
        case EditSurface::Graph:
            return graphEditor.canPaste();
        case EditSurface::AudioEditor:
        case EditSurface::Mixer:
            return false; // no clipboard model on the mixer
        }
        break;
    case AppCommands::duplicateSelection:
        switch (resolveEditSurface()) {
        case EditSurface::TimelineClips:
            // Same substitution as copySelection above (const-context: hasClipSelection()).
            return timelinePanel.hasClipSelection();
        case EditSurface::PianoRoll:
            if (auto& drum = timelinePanel.getDrumMachine(); drum.isOpen())
                return drum.canCopySelection();
            return timelinePanel.getPianoRoll().hasNoteSelection();
        case EditSurface::AutomationLane:
            return activeLane().isValid(); // duplicates the lane
        case EditSurface::Graph:
            return graphEditor.getSelectionCount() > 0;
        case EditSurface::AudioEditor:
        case EditSurface::Mixer:
            return false; // no clipboard model on the mixer
        }
        break;
    case AppCommands::cutSelection:
        // Same enablement predicate Copy uses on every surface -- a cut is a copy that also
        // deletes, so anything copyable is cuttable and the two rows can never disagree.
        switch (resolveEditSurface()) {
        case EditSurface::TimelineClips:
            return timelinePanel.canCutClips() || timelinePanel.hasRangeSelection();
        case EditSurface::AutomationLane:
            return hasPointSelection();
        case EditSurface::PianoRoll:
            if (auto& drum = timelinePanel.getDrumMachine(); drum.isOpen())
                return drum.canCopySelection();
            return timelinePanel.getPianoRoll().hasNoteSelection();
        case EditSurface::Graph:
            return graphEditor.getSelectionCount() > 0;
        case EditSurface::AudioEditor:
        case EditSurface::Mixer:
            return false; // no clipboard model on the mixer
        }
        break;
    case AppCommands::repeatSelection:
        // Inactive on Graph AND Mixer -- neither a spatial canvas nor a column strip has a time
        // axis to tile copies along. See performRepeatSelection.
        switch (resolveEditSurface()) {
        case EditSurface::TimelineClips:
            return timelinePanel.hasClipSelection();
        case EditSurface::PianoRoll:
            if (auto& drum = timelinePanel.getDrumMachine(); drum.isOpen())
                return false;
            return timelinePanel.getPianoRoll().hasNoteSelection();
        case EditSurface::Graph:
        case EditSurface::AudioEditor:
        case EditSurface::Mixer:
        case EditSurface::AutomationLane:
            return false; // no clipboard model on the mixer
        }
        break;
    default:
        break;
    }
    return true;
}

bool MainComponent::isZoomCommandActive(juce::CommandID id) const {
    const bool vertical = id == AppCommands::zoomInVertical || id == AppCommands::zoomOutVertical;
    // The graph canvas zooms UNIFORMLY (GraphEditor::zoomAroundCentre -- one zoomLevel, no
    // separate axes), so the horizontal pair drives it and the vertical pair is inactive there
    // rather than silently doing the same thing twice under a different key.
    switch (resolveEditSurface()) {
    case EditSurface::Graph:
        return !vertical;
    case EditSurface::AudioEditor:
        return !vertical && isTimelineReachable(); // one row: nothing to zoom up and down
    case EditSurface::TimelineClips:
    case EditSurface::PianoRoll:
    case EditSurface::AutomationLane:
        return isTimelineReachable();
    case EditSurface::Mixer:
        return false; // no zoom concept at all -- inactive on both axes, unlike Graph above
    }
    return true;
}

// Export is unavailable while an Export Audio/Stems render owns the engine.
// A take in flight would record the offline render, and be committed into the timeline being exported.
bool MainComponent::isExportAvailable() const { return !isBounceInProgress_ && !isRecordingActive(); }

bool MainComponent::isWelcomeScreenHidden() const { return welcomeFade_ == nullptr || !welcomeFade_->isShown(); }
