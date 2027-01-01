// Concern: AppUndoManager's "before" capture for edits recorded when they end: one slot shared by every control, held
// open while any gesture is.
#include "AppUndoManager.h"
#include "AppUndoManagerStepLabels.h"
#include <algorithm>
#include <utility>

// The state a step goes back to: a deleted plugin comes back as it was, not as it was last compared.
juce::var AppUndoManager::captureBefore(juce::AudioProcessorGraph& graph) {
    return graphSnapshots_.captureFresh(graph);
}

// Two gestures overlap all the time: two faders on a control surface, a knob turned while a card is dragged. One
// slot per gesture would undo wrongly, since each snapshot holds the whole graph and so the other's half-done change
// too; one shared step holds both.
void AppUndoManager::openCapture(juce::AudioProcessorGraph& graph) {
    if (isCaptureHeld())
        return;
    dropCapture(); // a leftover whose last owner let go without recording
    capturedBeforeState = captureBefore(graph);
    capturedRehome_ = prepareLaneRehome({});
}

void AppUndoManager::closeCapture(juce::AudioProcessorGraph& graph) {
    if (capturedBeforeState.isVoid() || isCaptureHeld())
        return;
    if (undoManager.isPerformingUndoRedo()) { // a control torn down by the restore must not add a step under it
        dropCapture();
        return;
    }

    // Emptied before the step is pushed, so a listener that starts an edit of its own meets a free slot.
    const juce::var beforeState = capturedBeforeState;
    auto rehome = std::exchange(capturedRehome_, nullptr);
    auto plugins = capturedPlugins_;
    dropCapture();

    const auto afterState = captureGraph(graph);
    if (synth::sameJson(beforeState, afterState))
        return;
    beginTransaction();
    LaneRehome lanes(*this, std::move(rehome));
    performAction(createGraphSnapshotAction(graph, beforeState, afterState, std::move(plugins)),
                  undo_label::forGraph(beforeState, afterState, &graph));
    lanes.push();
}

void AppUndoManager::dropCapture() {
    capturedBeforeState = juce::var();
    capturedRehome_ = nullptr;
    capturedPlugins_.clear();
    openGestures_.clear();
    openEdits_ = 0;
}

bool AppUndoManager::isCaptureHeld() {
    openGestures_.erase(std::remove_if(openGestures_.begin(), openGestures_.end(),
                                       [](const std::weak_ptr<void>& gesture) { return gesture.expired(); }),
                        openGestures_.end());
    return openEdits_ > 0 || !openGestures_.empty();
}

void AppUndoManager::captureBeforeState(juce::AudioProcessorGraph& graph) {
    openCapture(graph);
    ++openEdits_;
}

void AppUndoManager::pushSnapshotFromCapture(juce::AudioProcessorGraph& graph) {
    if (openEdits_ == 0)
        return; // taken or cleared since
    --openEdits_;
    closeCapture(graph);
}

AppUndoManager::Gesture AppUndoManager::beginGesture(juce::AudioProcessorGraph& graph) {
    openCapture(graph);
    auto gesture = std::make_shared<int>(0);
    openGestures_.push_back(gesture);
    return gesture;
}

void AppUndoManager::endGesture(juce::AudioProcessorGraph& graph, Gesture& gesture) {
    const auto ended = std::exchange(gesture, nullptr);
    const auto found = std::find_if(openGestures_.begin(), openGestures_.end(),
                                    [&ended](const std::weak_ptr<void>& open) { return open.lock() == ended; });
    if (ended == nullptr || found == openGestures_.end())
        return;
    openGestures_.erase(found);
    closeCapture(graph);
}

void AppUndoManager::gestureChangesPluginState(juce::AudioProcessorGraph& graph,
                                               juce::AudioProcessorGraph::NodeID nodeId) {
    if (capturedBeforeState.isVoid())
        return;
    if (auto* node = graph.getNodeForId(nodeId))
        capturedPlugins_.insert(node->properties["uuid"].toString());
}

void AppUndoManager::clearUndoHistory() {
    dropCapture();
    undoManager.clearUndoHistory();
}

// For an edit session that applies live and records once when it ends (the card layout editor):
// the shared capture cannot be held that long, since every edit in between would join it instead of
// being a step of its own, so the session keeps its own "before" and hands it in here.
bool AppUndoManager::recordGraphChangeSince(juce::AudioProcessorGraph& graph, const juce::var& beforeState) {
    if (beforeState.isVoid())
        return false;
    auto afterState = captureGraph(graph);
    if (synth::sameJson(beforeState, afterState))
        return false;
    beginTransaction();
    performAction(createGraphSnapshotAction(graph, beforeState, afterState),
                  undo_label::forGraph(beforeState, afterState, &graph));
    return true;
}

// Consumes a captureBeforeState() capture for a DIFFERENT recording mechanism.
//
// For a gesture that captures "before" state expecting the plain snapshot path above, then
// discovers mid-gesture it needs recordGraphAndMacroChange's combined transaction instead — a
// Cmd/Ctrl-drag that turns out to cross a macro hull boundary. A fresh graphToJSON() taken at
// FINALIZE time is too late to stand in for the true pre-drag state: every intervening mouseDrag
// tick already wrote the live (unsnapped) drag position into the moved node's graph properties via
// ModuleComponent::moved(), so recordGraphAndMacroChange's own default capture would only ever see
// that already-contaminated position. Pass the return value as recordGraphAndMacroChange's
// `graphBeforeOverride` instead. Clears the capture as a side effect (same as discarding it) —
// never left live for the NEXT unrelated captureBeforeState/pushSnapshotFromCapture pair to
// wrongly diff against. Void if nothing was captured. A gesture still open when this runs ends without a step
// of its own: what it had done so far is in the one recorded here.
juce::var AppUndoManager::takeCapturedGraphBeforeState() {
    juce::var result = capturedBeforeState;
    takenCapture_ = result;
    takenRehome_ = std::exchange(capturedRehome_, nullptr);
    dropCapture();
    return result;
}
