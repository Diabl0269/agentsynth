// Concern: AppUndoManager's undo and redo of history steps (one, or a jump of several as one restore): the restore
// bracket and hooks around it, the canvas animation it triggers, and the named steps the Undo History lists.
#include "AppUndoManager.h"
#include "AppUndoManagerStepLabels.h"
#include "AudioEngine/AudioEngine.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include <algorithm>
#include <cstdlib>

// What the canvas and the controls looked like before a restore, and the motion from there to where it left them. A
// cable the step takes away retracts rather than vanishing and one it brings back grows out of its source jack
// (GraphEditor::retractCablesGoneSince).
struct AppUndoManager::RestoreMotion {
    explicit RestoreMotion(GraphEditor* canvas)
        : editor(canvas) {
        if (canvas == nullptr)
            return;
        cables = canvas->snapshotCablesForRetract();
        hulls = canvas->snapshotPaintedHulls();
        folds = canvas->getMacroController().snapshotFoldState();
        selectedMacros = canvas->getMacroController().selectedMacroIds();
    }
    void play() const {
        if (editor == nullptr)
            return;
        editor->retractCablesGoneSince(cables, /*growAdded=*/true);
        editor->glideHullsFrom(hulls); // a macro border a take-out or join moved glides back like it glided out
        // A collapse or expand the step reverses folds the modules in or out again, like the edit did.
        editor->getMacroController().foldChangedMacros(folds);
        // A macro that was selected stays selected when the step changes which nodes are its members.
        editor->getMacroController().restoreSelectedMacro(selectedMacros);
    }

    juce::Component::SafePointer<GraphEditor> editor;
    std::vector<graph_editor_types::VisibleCable> cables;
    MacroHullGlide::Hulls hulls;
    decltype(std::declval<GraphEditor&>().getMacroController().snapshotFoldState()) folds{};
    std::vector<juce::String> selectedMacros;
};

// Through a copy: the render it ends takes the hook away while it runs.
void AppUndoManager::beforeEdit() {
    if (const auto hook = beforeEdit_)
        hook();
}

// Undo and redo bump the edit serial for the same reason a fresh edit does: after a save, an undo moves the
// document AWAY from what is on disk, so it has to read as modified.
int AppUndoManager::applyHistorySteps(int count) {
    beforeEdit();
    if (count == 0 || (undoBlocker_ && undoBlocker_()))
        return 0;
    const RestoreMotion motion(graphEditor.getComponent());
    beginRestore();
    int moved = 0;
    bool changedSound = false;
    // One restore bracket for every step: the before/after hooks, the glide scope and the edit serial each run once.
    // JUCE's undo() clears the whole history when a step fails to undo, so the loop stops on anything but a clean step.
    for (int left = std::abs(count); left > 0; --left) {
        const bool can = count > 0 ? undoManager.canRedo() : undoManager.canUndo();
        const auto name = count > 0 ? undoManager.getRedoDescription() : undoManager.getUndoDescription();
        if (!can || !(count > 0 ? undoManager.redo() : undoManager.undo()))
            break;
        ++moved;
        undo_label::StepLabel label;
        int id = 0;
        changedSound = changedSound || !undo_label::decode(name, label, id) || silentSteps_.count(id) == 0;
    }
    const bool did = moved > 0;
    if (did)
        ++editSerial_;
    if (changedSound)
        ++soundSerial_;
    endRestore(did);
    if (did)
        motion.play();
    settleRestore();
    return moved;
}

// A new edit that puts the project somewhere it can be compared with (the AI chat's versions, a card's Undo and Apply
// again, an AI edit landing): it moves what is on screen exactly as undo and redo do, and is still one ordinary step on
// the undo stack, so the serial is the edit's own. `edit` updates the canvas itself, inside the bracket.
void AppUndoManager::runAsRestore(NewNodes newNodes, const std::function<void()>& edit) {
    if (restoring_) {
        edit();
        return;
    }
    const RestoreMotion motion(graphEditor.getComponent());
    const int serialBefore = editSerial_;
    beginRestore();
    newNodes_ = newNodes;
    edit();
    const bool did = editSerial_ != serialBefore;
    endRestore(did);
    if (did)
        motion.play();
    settleRestore();
}

// Last in every bracket, once isRestoring() is false again.
void AppUndoManager::settleRestore() {
    tracksLeavingFired_ = false;
    newNodes_ = NewNodes::comeBack;
    // Before the track list settles, so the views it measures have caught up. A hook whose owner went is dropped.
    restoreSettledHooks_.erase(std::remove_if(restoreSettledHooks_.begin(), restoreSettledHooks_.end(),
                                              [](const auto& hook) { return hook.expired(); }),
                               restoreSettledHooks_.end());
    const auto settled = restoreSettledHooks_; // a hook may add another
    for (const auto& weak : settled)
        if (const auto hook = weak.lock())
            (*hook)();
    if (trackListSettled_)
        trackListSettled_(); // a track the step removed shrinks away and one it brought back grows in
}

bool AppUndoManager::undo() { return applyHistorySteps(-1) > 0; }

bool AppUndoManager::redo() { return applyHistorySteps(1) > 0; }

// The Undo History's jump (docs/layout/undo-history.md): a click on a row several steps away is one restore, not that
// many single undos, so the canvas glides once from where it was to where it lands and the document turns dirty once.
int AppUndoManager::jumpBy(int steps) { return restoring_ ? 0 : applyHistorySteps(steps); }

// Read off JUCE's own transaction names (performAction wrote them), newest undo first there, oldest first here.
AppUndoManager::History AppUndoManager::getHistory() const {
    History history;
    const auto toStep = [](const juce::String& name) {
        undo_label::StepLabel label;
        HistoryStep step;
        undo_label::decode(name, label, step.id);
        step.label = label.text.isNotEmpty() ? label.text : juce::String("Edit");
        step.detail = label.detail;
        return step;
    };
    const auto done = undoManager.getUndoDescriptions();
    for (int i = done.size(); --i >= 0;)
        history.done.push_back(toStep(done[i]));
    for (const auto& name : undoManager.getRedoDescriptions())
        history.undone.push_back(toStep(name));
    return history;
}

// Undo, redo and runAsRestore() all land here (docs/layout/animation.md "Undo and redo glide"). isRestoring() lets
// views glide rather than snap while it runs. The glide scope captures the cards' bounds before the restore and arms a
// slide from them afterwards, so the canvas moves back the way the edit moved forward. A card matches by component, or
// by node id when the restore rebuilt the cards (the whole-graph fallback does; taking a module out of a macro does
// not: it keeps every node, so no card is rebuilt, ScaleHang.AnUndoOrRedoOfAMacroDropMakesRoomInOnePass...); a card the
// restore removes shrinks away and one it creates grows back (CardGlideAnimatorGhosts.cpp).
void AppUndoManager::beginRestore() {
    restoring_ = true;
    sliderGlides_ = std::make_shared<synth::ui::SliderGlideBracket>();
    idsBeforeRestore_.clear();
    if (graphEditor.getComponent() != nullptr)
        for (auto* node : graphEditor->getAudioEngine().getGraph().getNodes())
            idsBeforeRestore_.insert(node->nodeID); // what a restore returns is whatever is not here afterwards
    if (graphEditor.getComponent() != nullptr)
        glideScope_ = std::make_shared<CardGlideAnimator::Scope>(graphEditor->getCardGlide(), /*restore=*/true);
}

void AppUndoManager::endRestore(bool did) {
    if (stepAfterRestorePending_ && afterRestore_)
        afterRestore_(); // still inside the restore, as each action's own call was
    stepHooksOpen_ = stepAfterRestorePending_ = false;
    // The knobs first: a card that slides is drawn as a picture taken now, which must show the old values.
    const auto sliders = std::exchange(sliderGlides_, nullptr);
    sliders->hold();
    glideScope_.reset(); // arms the slide from the captured bounds to the restored ones
    sliders->release();
    restoring_ = false;
    if (did) {
        editSerialAtRestore_ = editSerial_;
        ++restoreSerial_;
    }
}

// Distinct from the pre/post-restore lambdas SnapshotAction already carries: those are the
// GraphEditor's component lifecycle (detach before processors are freed, reconcile after), and
// the "pre" half of that pair deliberately fires LAZILY — a parameter-only undo frees nothing,
// so it never runs. These two always fire, in every case, which is what a caller needs for:
//
//  - `beforeRestore` — opening an AutomationRecorder::ScopedProgrammaticApply, so the parameter
//    writes a restore performs are never mistaken for a user's gesture. A parameter-only undo
//    is exactly the case that writes parameters, so hanging this off the lazy hook would miss it.
//  - `afterRestore` — re-running the timeline's binding reconciliation + publish. A graph
//    restore can strand a track/lane binding, and a timeline restore comes back out of
//    TimelineDoc::fromVar with every orphan flag reset to false (it is runtime-derived state),
//    so BOTH domains need the same pass.
// Inside an undo() or redo() step the pair fires once for the whole step, however many actions it restores: before
// the first restore and after the last. A combined step (a duplicate: graph + macros, then timeline) used to reconcile
// the timeline, rebuild the mixer and republish once per action, each a whole-project pass, the first against a
// half-restored document. A restore run outside a step (juce::UndoManager driven directly) fires per action.
void AppUndoManager::fireBeforeRestore() {
    if (restoring_) {
        if (stepHooksOpen_)
            return;
        stepHooksOpen_ = true;
    }
    if (beforeRestore_)
        beforeRestore_();
}

void AppUndoManager::fireAfterRestore() {
    if (restoring_) {
        stepAfterRestorePending_ = true;
        return;
    }
    if (afterRestore_)
        afterRestore_();
}

void AppUndoManager::setRestoreHooks(std::function<void()> beforeRestore, std::function<void()> afterRestore) {
    beforeRestore_ = std::move(beforeRestore);
    afterRestore_ = std::move(afterRestore);
}

// True when restoring `state` (a TimelineDoc::toVar snapshot) into `doc` would drop a track it has now or bring one
// back.
bool timelineRestoreChangesTracks(const synth::TimelineDoc& doc, const juce::var& state) {
    const juce::var trackList = state.getProperty("tracks", juce::var());
    const auto* tracks = trackList.getArray();
    if (tracks == nullptr)
        return false;
    if (tracks->size() != static_cast<int>(doc.getTracks().size()))
        return true;
    for (const auto& current : doc.getTracks()) {
        const bool kept = std::any_of(tracks->begin(), tracks->end(), [&current](const juce::var& track) {
            return static_cast<juce::int64>(track.getProperty("id", juce::var())) ==
                   static_cast<juce::int64>(current.id.value);
        });
        if (!kept)
            return true;
    }
    return false;
}

// Hooks for the track list's delete and undo motion (docs/layout/animation.md "Delete and undo animation"):
// `tracksLeaving` fires once per undo/redo step, before a restore that drops or brings back a track, while the old rows
// and columns are still on screen; `trackListSettled` fires after every undo/redo step once everything is restored and
// re-synced. MainComponent installs both and calls them itself around a track delete. getRestoreSerial() counts the
// steps that took effect, so a view that follows the document on a tick can tell a row an undo brought back from one
// the user just added.
void AppUndoManager::setTrackListHooks(std::function<void()> tracksLeaving, std::function<void()> trackListSettled) {
    tracksLeaving_ = std::move(tracksLeaving);
    trackListSettled_ = std::move(trackListSettled);
}

// A view that would re-derive itself from a half-restored document (the timeline restored, the graph not yet) holds its
// refresh while isRestoring() and catches up here, once per step.
// The owner keeps the handle; the manager holds it weakly, so neither has to outlive the other.
std::shared_ptr<void> AppUndoManager::addRestoreSettledHook(std::function<void()> hook) {
    auto handle = std::make_shared<std::function<void()>>(std::move(hook));
    restoreSettledHooks_.push_back(handle);
    return handle;
}

// Once per step: a combined step restores more than one timeline action, and the picture is of the state before the
// first.
void AppUndoManager::fireTracksLeaving() {
    if (!tracksLeaving_ || (restoring_ && tracksLeavingFired_))
        return;
    tracksLeavingFired_ = restoring_;
    tracksLeaving_();
}
