// ShortcutScope.cpp -- the scope of every rebindable surface action: global (forwarded to its owner from any focus that
// passed the key on), visibleEditor (the same, but only while the open clip editor it edits is on screen) or panel
// (acts only where its own area holds the keyboard, with the reason).
//
// The rule (docs/control/shortcuts-key-scope.md): a key works from anywhere unless something clashes with it.
// The focused area always gets a key first (JUCE bubbles an unhandled key up the parents), so a text field, a knob's
// type-in or a track row that uses a key keeps it. What reaches MainComponent::keyPressed unconsumed is a key the
// focused area did not want; a command runs, else a global surface action runs on its owner, else a visible-editor one
// on the open clip editor. A surface action stays panel-scoped only for a reason written here: it acts on the focused
// item of its own area, it is an edit that follows the area holding the keyboard (as Copy and Delete do), its key is
// every area's own navigation key, it belongs to a tool window, or its chord is also a command's or another global
// action's on one of the two platforms (ShortcutScopeTests checks that last one over both platforms' default tables). A
// global key never refuses because its owner is closed: it acts on the hidden owner and a toast says what it did,
// except the AI panel's keys, which open the panel first (a history menu or a new chat is pointless where nobody sees
// it). A visible-editor key edits notes or audio, so with its editor off screen it is let go: nothing changes out of
// view.
#include "ShortcutScope.h"
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/ShortcutManager.h"
#include <map>

namespace synth {

namespace {

constexpr const char* kFocusedItem =
    "acts on the focused item of its own area (a track row, lane, clip, note, cell, column, row, band or card), "
    "which no other area has";
constexpr const char* kEditVerb = "an edit of its own area's selection: like Copy, Delete and Duplicate it follows the "
                                  "area that holds the keyboard, so a press elsewhere never edits something out of "
                                  "view";
constexpr const char* kVisibleEditor =
    "edits the clip open in the editor, which shows what it did: it runs from anywhere "
    "while that editor is on screen, and never changes a clip nobody sees";
constexpr const char* kNavigation =
    "an arrow, Return or Space walk or open things in every area, and each area keeps its own";
constexpr const char* kToolWindow = "a key of its own tool window, which takes it before the app does";
constexpr const char* kLayoutEditor = "lives only while a card's layout editor is open and is that editor's own key";
constexpr const char* kKeyboardMenu = "opens a menu, and a menu opened by keyboard opens beside the focused control, "
                                      "so it stays with the timeline's pen";

using Row = std::pair<const char*, ShortcutScope>;

ShortcutScope global(KeyOwner owner) { return {KeyScope::global, owner, nullptr, WhenOwnerClosed::acts}; }
// A global key whose result lives inside its owner, so a closed owner is opened first.
ShortcutScope globalOpeningOwner(KeyOwner owner) {
    return {KeyScope::global, owner, nullptr, WhenOwnerClosed::opensOwner};
}
ShortcutScope visibleEditor(KeyOwner owner) { return {KeyScope::visibleEditor, owner, kVisibleEditor}; }
ShortcutScope panel(const char* reason) { return {KeyScope::panel, KeyOwner::none, reason}; }

const std::vector<Row>& rows() {
    static const std::vector<Row> table = [] {
        std::vector<Row> r;
        const auto add = [&r](std::initializer_list<const char*> ids, ShortcutScope scope) {
            for (const auto* id : ids)
                r.emplace_back(id, scope);
        };
        // ---- Global: the timeline's view-wide keys, from any focus; with the timeline closed they act and a toast
        // says so.
        add({"timelineSnapToggle",      "timelineLoopSelection", "timelineFollowPlayheadToggle",
             "timelineFollowModeCycle", "timelineGlideBack",     "timelineGlideForward",
             "timelineToolSelect",      "timelineToolRange",     "timelineToolSplit",
             "timelineToolGlue",        "timelineToolErase",     "timelineToolMute",
             "timelineToolDraw",        "timelineShapeFree",     "timelineShapeLine",
             "timelineShapeSine",       "timelineShapeTriangle", "timelineShapeSaw",
             "timelineShapeSquare",     "timelineShapeNoise",    "timelineMakeSection",
             "timelineJumpToLocator1",  "timelineJumpToLocator2"},
            global(KeyOwner::timeline));
        add({"pianoRollToggleScaleFilter", "pianoRollToggleVelocityLane", "pianoRollNextLane"},
            global(KeyOwner::pianoRoll));
        add({"mixerToggleInserts", "mixerToggleSends", "mixerToggleEq", "mixerResetLoudness"}, global(KeyOwner::mixer));
        add({"aiNewChat", "aiHistory", "aiExportChat", "aiAskAboutSelection", "aiPoint"},
            globalOpeningOwner(KeyOwner::aiPanel));
        add({"soundPreviewToggle"}, global(KeyOwner::soundBrowser));
        add({"aiEditLastMessage"}, panel(kNavigation));

        // ---- Panel: the timeline's focused rows, clips and lanes.
        add({"timelineShapeMenu"}, panel(kKeyboardMenu));
        add({"timelineZoomToSelection", "timelineZoomToSong", "timelineZoomToLoop", "timelineZoomPrevious"},
            panel("zooms the timeline's own view, or the open audio editor's, to what it shows (its clips, range or "
                  "loop), like the clip keys beside it; the other editors stay with Zoom In and Zoom Out"));
        add({"timelineMuteFocusedTrack", "timelineSoloFocusedTrack", "timelineArmFocusedTrack",
             "timelineMonitorFocusedTrack", "timelineToggleTrackAutomation", "timelineIncreaseTrackHeight",
             "timelineDecreaseTrackHeight", "timelineResetTrackHeight", "timelineShowFocusedTrackModule",
             "timelineToggleFocusedTrackPluginWindow", "timelineMoveLaneUp", "timelineMoveLaneDown",
             "timelineDeleteFocusedTrack", "trackHeaderTogglePoly"},
            panel(kFocusedItem));
        add({"timelineDuplicateFocusedTrack",
             "timelineCopyFocusedTracks",
             "timelineSelectAllTracks",
             "timelinePasteTracks",
             "timelineGroupTracks",
             "timelineUngroupFolder",
             "timelineFreezeTrack",
             "timelineToggleTakeLanes",
             "timelineTakeLaneUp",
             "timelineTakeLaneDown",
             "timelineSoloTake",
             "timelineMakeSound",
             "timelineCompBar",
             "timelineKeepComposite",
             "timelineInsertTakeLane",
             "timelineClipDuplicateLinked",
             "timelineSplitAtPlayhead",
             "timelineRenderToAudioTrack",
             "timelineClipMoveEarlier",
             "timelineClipMoveLater"},
            panel(kEditVerb));
        // The clip lanes answer these too, for their own selected clips, but only while they hold the keyboard.
        add({"timelineClipReverse", "timelineClipNormalize", "timelineClipNormalizeTo", "timelineClipKeepSelection",
             "timelineClipFadeInShorter", "timelineClipFadeInLonger", "timelineClipFadeOutLonger",
             "timelineClipFadeOutShorter", "timelineClipGainUp", "timelineClipGainDown", "timelineClipPitchUp",
             "timelineClipPitchDown", "timelineClipFadeInCurveUp", "timelineClipFadeInCurveDown",
             "timelineClipFadeOutCurveUp", "timelineClipFadeOutCurveDown"},
            visibleEditor(KeyOwner::audioClipEditor));
        add({"timelineClipPrevious", "timelineClipNext", "timelineClipAbove", "timelineClipBelow", "timelineClipOpen"},
            panel(kNavigation));

        // ---- Panel: the canvas's card keys.
        add({"canvasSelectCardLeft", "canvasSelectCardRight", "canvasSelectCardUp", "canvasSelectCardDown",
             "canvasEnterCard"},
            panel(kNavigation));
        add({"canvasMoveCardLeft", "canvasMoveCardRight", "canvasMoveCardUp", "canvasMoveCardDown"}, panel(kEditVerb));

        // ---- Panel: the piano roll and the drum machine.
        add({"pianoRollNudgeLeft", "pianoRollNudgeRight", "pianoRollTransposeUp", "pianoRollTransposeDown",
             "pianoRollTransposeOctaveUp", "pianoRollTransposeOctaveDown"},
            panel(kEditVerb));
        add({"pianoRollQuantise", "pianoRollQuantiseLength", "pianoRollQuantisePitches", "pianoRollQuantiseGroove",
             "pianoRollMidiFunctions", "pianoRollLegato", "pianoRollFixedLength", "pianoRollDeleteOverlaps",
             "pianoRollDeleteDuplicates", "pianoRollVelocityUp", "pianoRollVelocityDown"},
            visibleEditor(KeyOwner::pianoRoll));
        add({"pianoRollNavPrevNote", "pianoRollNavNextNote"}, panel(kNavigation));
        add({"pianoRollToggleScalePanel"},
            panel("Ctrl+S is also the Mixer's Sends toggle on the Mac and Save Project elsewhere"));
        add({"drumMachineToggleHit", "drumMachineToggleAccent", "drumMachineLouder", "drumMachineSofter",
             "drumMachineRowShorter", "drumMachineRowLonger", "drumMachineRowShorterBar", "drumMachineRowLongerBar",
             "drumMachineCarryRight", "drumMachineCarryLeft", "drumMachineSelectLeft", "drumMachineSelectRight",
             "drumMachineSelectUp", "drumMachineSelectDown"},
            panel(kFocusedItem));
        add({"drumMachinePlayClip"}, panel("Shift+Space is also the Sounds view's preview key"));

        // ---- Panel: the mixer's focused column and rows.
        add({"mixerEnterRows", "mixerFocusTopBar"}, panel(kNavigation));
        add({"mixerOpenEq", "mixerOpenColour", "mixerPanLeft", "mixerPanRight", "mixerToggleChannelHidden",
             "mixerToggleChannelLink", "mixerNudgeFaderUp", "mixerNudgeFaderDown", "mixerToggleRowBypass",
             "mixerToggleEqBypass", "mixerMoveRowUp", "mixerMoveRowDown"},
            panel(kFocusedItem));

        // ---- Panel: editors and tool windows.
        add({"layoutEditorToggleShown",    "layoutEditorMoveUp",       "layoutEditorMoveDown",
             "layoutEditorRename",         "layoutEditorNudgeLeft",    "layoutEditorNudgeRight",
             "layoutEditorNudgeUp",        "layoutEditorNudgeDown",    "layoutEditorNudgeLeftBig",
             "layoutEditorNudgeRightBig",  "layoutEditorNudgeUpBig",   "layoutEditorNudgeDownBig",
             "layoutEditorRemoveControl",  "layoutEditorLanePrevSlot", "layoutEditorLaneNextSlot",
             "layoutEditorLaneSlotUp",     "layoutEditorLaneSlotDown", "layoutEditorLaneNudgeLeft",
             "layoutEditorLaneNudgeRight", "layoutEditorLaneNudgeUp",  "layoutEditorLaneNudgeDown",
             "layoutEditorLaneNudgeReset"},
            panel(kLayoutEditor));
        add({"eqSelectPrev", "eqSelectNext", "eqMoveLeft", "eqMoveRight", "eqMoveUp", "eqMoveDown", "eqWidthUp",
             "eqWidthDown", "eqSolo", "eqTypeMenu", "eqAddBand", "eqRemoveBand", "eqDuplicateBand"},
            panel(kFocusedItem));
        add({"samplerMapPlaySelected", "shapeEditorToolSelect", "shapeEditorToolFree", "shapeEditorToolLine",
             "shapeEditorToolSine", "shapeEditorToolTriangle", "shapeEditorToolSaw", "shapeEditorToolSquare",
             "shapeEditorToolSteps", "allEqsPrevious", "allEqsNext", "pointEditorZoomFit"},
            panel(kToolWindow));
        return r;
    }();
    return table;
}

const std::map<juce::String, ShortcutScope>& byId() {
    static const std::map<juce::String, ShortcutScope> map = [] {
        std::map<juce::String, ShortcutScope> m;
        for (const auto& [id, scope] : rows())
            m.emplace(id, scope);
        return m;
    }();
    return map;
}

} // namespace

std::optional<ShortcutScope> shortcutScopeOf(const juce::String& actionId) {
    if (AppCommands::getCommandForAction(actionId) != AppCommands::kNoCommand)
        return ShortcutScope{KeyScope::command, KeyOwner::none, nullptr};
    const auto& map = byId();
    const auto it = map.find(actionId);
    if (it == map.end())
        return std::nullopt;
    return it->second;
}

const juce::StringArray& taggedSurfaceActions() {
    static const juce::StringArray ids = [] {
        juce::StringArray out;
        for (const auto& row : rows())
            out.add(row.first);
        return out;
    }();
    return ids;
}

WhenOwnerClosed whenOwnerClosed(const juce::String& actionId) {
    const auto scope = shortcutScopeOf(actionId);
    return scope ? scope->whenClosed : WhenOwnerClosed::acts;
}

namespace {
juce::StringArray actionsOfScope(const ShortcutManager& shortcuts, const juce::KeyPress& key, KeyScope wanted) {
    juce::StringArray out;
    for (const auto& action : shortcuts.getActionsForKeyPress(key))
        if (const auto scope = shortcutScopeOf(action); scope && scope->scope == wanted)
            out.add(action);
    return out;
}
} // namespace

juce::StringArray globalActionsForKey(const ShortcutManager& shortcuts, const juce::KeyPress& key) {
    return actionsOfScope(shortcuts, key, KeyScope::global);
}

juce::StringArray visibleEditorActionsForKey(const ShortcutManager& shortcuts, const juce::KeyPress& key) {
    return actionsOfScope(shortcuts, key, KeyScope::visibleEditor);
}

juce::String keyOwnerName(KeyOwner owner) {
    switch (owner) {
    case KeyOwner::timeline:
        return "timeline";
    case KeyOwner::pianoRoll:
        return "piano roll";
    case KeyOwner::audioClipEditor:
        return "audio clip editor";
    case KeyOwner::mixer:
        return "mixer";
    case KeyOwner::aiPanel:
        return "AI panel";
    case KeyOwner::soundBrowser:
        return "Sounds view";
    case KeyOwner::none:
        break;
    }
    return "none";
}

} // namespace synth
