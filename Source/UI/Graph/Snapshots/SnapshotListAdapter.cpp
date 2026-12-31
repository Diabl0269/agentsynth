// SnapshotListAdapter.cpp -- see SnapshotListAdapter.h.
#include "SnapshotListAdapter.h"

#include "AppUndoManager.h"
#include "Modules/ModuleBase.h"
#include "Modules/Shapes/MorphNoteDots.h"
#include "Modules/Shapes/MorphShapes.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include <algorithm>
#include <set>

namespace synth::ui {

SnapshotListAdapter::SnapshotListAdapter(juce::AudioProcessor& module, ModuleSnapshots& snapshots, AppUndoManager* undo,
                                         juce::AudioProcessorGraph& graph)
    : module_(module)
    , snapshots_(snapshots)
    , undo_(undo)
    , graph_(graph) {}

std::vector<ShapeItem> SnapshotListAdapter::getShapes() const {
    std::vector<ShapeItem> out;
    for (const auto& s : snapshots_.list()) {
        ShapeItem item;
        item.name = s.name;
        item.position.assign(s.position.begin(), s.position.end());
        item.colour = s.colour;
        item.colourIndex = s.colourIndex;
        item.payload = s.id;
        out.push_back(std::move(item));
    }
    return out;
}

void SnapshotListAdapter::setShapes(const std::vector<ShapeItem>& shapes) {
    if (shapes.empty()) {
        if (snapshots_.isEmpty())
            return;
        if (removeAll) {
            removedAll_ = editDepth_ > 0;
            removeAll();
        } else
            snapshots_.setList({});
        return;
    }
    const auto& now = snapshots_.list();
    std::vector<ModuleSnapshot> next;
    std::set<int> used;
    std::set<juce::String> names;
    for (const auto& item : shapes) {
        const auto known = std::find_if(now.begin(), now.end(), [&](const auto& s) { return s.id == item.payload; });
        ModuleSnapshot s = known != now.end() && item.payload != 0 ? *known : snapshots_.capture(item.name);
        if (known == now.end() || !used.insert(item.payload).second)
            s.id = 0; // new, or a copy: it is given an id of its own
        // The map tells dots apart by name, so two never share one.
        s.name = item.name;
        for (int n = 2; !names.insert(s.name).second; ++n)
            s.name = item.name + " " + juce::String(n);
        s.colour = item.colour;
        s.colourIndex = item.colourIndex;
        for (size_t axis = 0; axis < s.position.size(); ++axis)
            if (axis < item.position.size())
                s.position[axis] = item.position[axis];
        next.push_back(std::move(s));
    }
    snapshots_.setList(std::move(next));
}

int SnapshotListAdapter::getGeneration() const { return snapshots_.generation(); }
int SnapshotListAdapter::getMaxShapes() const { return synth::morph::kMaxShapes; }

ShapeItem SnapshotListAdapter::makeShapeAt(float x, float y) const {
    const auto& list = snapshots_.list();
    ShapeItem item;
    for (int n = 1;; ++n) {
        item.name = "Snapshot " + juce::String(n);
        if (std::none_of(list.begin(), list.end(), [&](const auto& s) { return s.name == item.name; }))
            break;
    }
    item.position = {x, y, snapshots_.restingRing()[2]};
    return item;
}

void SnapshotListAdapter::beginEdit() {
    if (editDepth_++ > 0 || undo_ == nullptr)
        return;
    removedAll_ = false;
    undo_->captureBeforeState(graph_);
}

void SnapshotListAdapter::endEdit() {
    if (editDepth_ == 0 || --editDepth_ > 0 || undo_ == nullptr)
        return;
    // Removing the last snapshot recorded its own step, with the lanes: the capture is dropped, not pushed again.
    if (std::exchange(removedAll_, false))
        undo_->takeCapturedGraphBeforeState();
    else
        undo_->pushSnapshotFromCapture(graph_);
}

bool SnapshotListAdapter::isRestoring() const { return undo_ != nullptr && undo_->isRestoring(); }
int SnapshotListAdapter::restoreSerial() const { return undo_ != nullptr ? undo_->getRestoreSerial() : 0; }

bool SnapshotListAdapter::hasCursor() const { return snapshots_.isBlending(); }

juce::Point<float> SnapshotListAdapter::getCursor() const {
    const auto ring = snapshots_.currentRing();
    return {ring[0], ring[1]};
}

juce::RangedAudioParameter* SnapshotListAdapter::axisParam(int axis) const {
    return findParameterByID(&module_, kSnapParamIds[axis]);
}

void SnapshotListAdapter::setCursor(juce::Point<float> position) {
    const float values[] = {position.x, position.y};
    for (int axis = 0; axis < 2; ++axis)
        if (auto* p = axisParam(axis))
            p->setValueNotifyingHost(p->convertTo0to1(values[axis]));
}

// A drag of the ring is a host gesture on both parameters (automation records it) inside one undo capture. A card
// listening to the gestures may take the capture itself; whichever comes second finds the slot empty and adds nothing.
void SnapshotListAdapter::beginGesture(int firstAxis, int lastAxis) {
    if (undo_ != nullptr)
        undo_->captureBeforeState(graph_);
    for (int axis = firstAxis; axis <= lastAxis; ++axis)
        if (auto* p = axisParam(axis))
            p->beginChangeGesture();
}

void SnapshotListAdapter::endGesture(int firstAxis, int lastAxis) {
    for (int axis = firstAxis; axis <= lastAxis; ++axis)
        if (auto* p = axisParam(axis))
            p->endChangeGesture();
    if (undo_ != nullptr)
        undo_->pushSnapshotFromCapture(graph_);
}

void SnapshotListAdapter::beginCursorGesture() {
    if (std::exchange(cursorGestureOpen_, true))
        return;
    // With depth on, the wheel turns Z while the ring is held. Its gesture opens now: one opened mid-drag would take
    // the undo capture again and lose where the drag began.
    cursorGestureLastAxis_ = is3D() ? 2 : 1;
    beginGesture(0, cursorGestureLastAxis_);
}

void SnapshotListAdapter::endCursorGesture() {
    if (std::exchange(cursorGestureOpen_, false))
        endGesture(0, cursorGestureLastAxis_);
}

bool SnapshotListAdapter::is3D() const { return snapshots_.is3D(); }

float SnapshotListAdapter::getCursorDepth(int axis) const { return axis == 0 ? snapshots_.currentRing()[2] : 0.5f; }

void SnapshotListAdapter::setCursorDepth(float depth, int axis) {
    auto* z = axis == 0 ? axisParam(2) : nullptr;
    if (z == nullptr)
        return;
    const bool oneShot = !depthGestureOpen_ && !cursorGestureOpen_;
    if (oneShot)
        beginDepthGesture();
    z->setValueNotifyingHost(z->convertTo0to1(depth));
    if (oneShot)
        endDepthGesture();
}

void SnapshotListAdapter::beginDepthGesture(int axis) {
    if (axis == 0 && !std::exchange(depthGestureOpen_, true))
        beginGesture(2, 2);
}

void SnapshotListAdapter::endDepthGesture() {
    if (std::exchange(depthGestureOpen_, false))
        endGesture(2, 2);
}

// ---- the notes ----

namespace {
ModuleType typeOf(const juce::AudioProcessor& module) {
    return dynamic_cast<const ModuleBase&>(module).getModuleType();
}
} // namespace

bool SnapshotListAdapter::hasPerNote() const { return snapshotVoicePortsFor(typeOf(module_)).has_value(); }
MorphPerNote SnapshotListAdapter::getPerNote() const { return snapshots_.perNote(); }
void SnapshotListAdapter::setPerNote(const MorphPerNote& perNote) { snapshots_.setPerNote(perNote); }

PitchInput SnapshotListAdapter::pitchInput() const { return hooks_.state ? hooks_.state() : PitchInput::Connected; }

bool SnapshotListAdapter::needsPitch(MorphPerNote::Mode mode) const {
    synth::MorphPerNote perNote;
    perNote.mode = mode;
    return snapshotNotesNeedPitch(typeOf(module_), perNote);
}

/** The mode and the cable are one structural undo step, so one undo takes both back. */
bool SnapshotListAdapter::setPerNoteConnectingPitch(const MorphPerNote& perNote) {
    if (!needsPitch(perNote.mode) || undo_ == nullptr || !hooks_.connect || pitchInput() != PitchInput::Missing)
        return ShapeListAdapter::setPerNoteConnectingPitch(perNote);
    undo_->recordStructuralChange(graph_, [this, &perNote] {
        snapshots_.setPerNote(perNote);
        hooks_.connect();
    });
    return true;
}

MorphNoteDots::Dots SnapshotListAdapter::noteDots() const { return onlyHeld(snapshots_.noteDots(), held_); }

void SnapshotListAdapter::pollHeldNotes() {
    const bool plays = hooks_.held && snapshots_.isBlending() && getPerNote().mode != MorphPerNote::Mode::Off;
    held_ = plays ? hooks_.held() : std::nullopt;
}

juce::String SnapshotListAdapter::getWindowTitle() const {
    return (cardName ? cardName() : module_.getName()) + " snapshots";
}

} // namespace synth::ui
