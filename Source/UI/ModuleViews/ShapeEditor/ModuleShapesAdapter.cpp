// ModuleShapesAdapter.cpp -- the undo bracket and the morph cursor every module's shape list adapter shares.
#include "ModuleShapesAdapter.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"

namespace synth::ui {

namespace {
constexpr const char* kCursorIds[] = {"morphX", "morphY"};
constexpr const char* kHiddenIds[] = {"morphZ", synth::morph::kExtraValueIds[0], synth::morph::kExtraValueIds[1],
                                      synth::morph::kExtraValueIds[2]};

synth::morph::ExtraCursor extraOf(const ModuleBase& module) {
    if (const auto* filter = dynamic_cast<const FilterModule*>(&module))
        return filter->getModulatedExtra();
    if (const auto* lfo = dynamic_cast<const LFOModule*>(&module))
        return lfo->getModulatedExtra();
    return {};
}

float readParameter(juce::AudioProcessor& module, const char* id) {
    if (auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&module, id)))
        return p->get();
    return 0.5f;
}
} // namespace

ModuleShapesAdapter::ModuleShapesAdapter(ModuleBase& module, AppUndoManager* undo, juce::AudioProcessorGraph& graph,
                                         juce::AudioProcessorGraph::NodeID nodeId, juce::String moduleName)
    : module_(module)
    , moduleName_(std::move(moduleName))
    , undo_(undo)
    , graph_(graph)
    , nodeId_(nodeId) {}

/** A drag cut short: its parameters still hear the end, so whoever records them (the module's card, automation)
    closes its own step. Ours is let go first, or it would hold that step open. */
ModuleShapesAdapter::~ModuleShapesAdapter() {
    cursorUndo_.reset();
    depthUndo_.reset();
    if (gestureNode_ == nullptr)
        return;
    if (cursorGestureOpen_)
        endParameterGestures(kCursorIds);
    if (depthGestureOpen_)
        endParameterGestures({&kHiddenIds[depthAxis_], 1});
}

void ModuleShapesAdapter::endParameterGestures(std::span<const char* const> ids) {
    for (const char* id : ids)
        if (auto* p = findParameterByID(&module_, id))
            p->endChangeGesture();
}

/** Undo replays the module's extra state, so an edit is the state before and after; an edit that left the state
    as it was records nothing (AppUndoManager::recordNodeExtraStateChange). A begin inside an open edit is ignored. */
void ModuleShapesAdapter::beginEdit() {
    if (editOpen_)
        return;
    editOpen_ = true;
    before_ = module_.getExtraState();
}

void ModuleShapesAdapter::endEdit() {
    if (!editOpen_)
        return;
    editOpen_ = false;
    if (undo_ != nullptr)
        undo_->recordNodeExtraStateChange(graph_, nodeId_, before_, module_.getExtraState());
}

void ModuleShapesAdapter::applyAsRestore(const std::function<void()>& edit) {
    if (undo_ != nullptr)
        undo_->runAsRestore(AppUndoManager::NewNodes::comeBack, edit);
    else
        edit();
}

/** Where the morph cursor is now: on a Filter or an LFO the knobs plus their CV (so the map follows modulation),
    elsewhere the knobs. setCursor writes the knobs only. */
juce::Point<float> ModuleShapesAdapter::getCursor() const {
    if (const auto* filter = dynamic_cast<const FilterModule*>(&module_))
        return {filter->getModulatedMorphX(), filter->getModulatedMorphY()};
    if (const auto* lfo = dynamic_cast<const LFOModule*>(&module_))
        return {lfo->getModulatedMorphX(), lfo->getModulatedMorphY()};
    return {readParameter(module_, kCursorIds[0]), readParameter(module_, kCursorIds[1])};
}

void ModuleShapesAdapter::setCursor(juce::Point<float> position) {
    if (auto* x = findParameterByID(&module_, kCursorIds[0]))
        x->setValueNotifyingHost(x->convertTo0to1(position.x));
    if (auto* y = findParameterByID(&module_, kCursorIds[1]))
        y->setValueNotifyingHost(y->convertTo0to1(position.y));
}

/** The cursor is two parameters, so a drag is a host gesture on both (automation records it) and an undo step
    of the graph around it, the way a knob drag on the card is. */
void ModuleShapesAdapter::beginCursorGesture() {
    if (cursorGestureOpen_)
        return;
    cursorGestureOpen_ = true;
    gestureNode_ = graph_.getNodeForId(nodeId_);
    if (undo_ != nullptr)
        cursorUndo_ = undo_->beginGesture(graph_);
    for (const char* id : kCursorIds)
        if (auto* p = findParameterByID(&module_, id))
            p->beginChangeGesture();
}

void ModuleShapesAdapter::endCursorGesture() {
    if (!cursorGestureOpen_)
        return;
    cursorGestureOpen_ = false;
    endParameterGestures(kCursorIds);
    if (!depthGestureOpen_)
        gestureNode_ = nullptr;
    if (undo_ != nullptr)
        undo_->endGesture(graph_, cursorUndo_);
}

bool ModuleShapesAdapter::is3D() const {
    if (const auto* filter = dynamic_cast<const FilterModule*>(&module_))
        return filter->isMorph3D();
    if (const auto* lfo = dynamic_cast<const LFOModule*>(&module_))
        return lfo->isMorph3D();
    return false;
}

float ModuleShapesAdapter::getCursorDepth(int axis) const {
    if (axis > 0)
        return extraOf(module_).value[(size_t)(axis - 1)];
    if (const auto* filter = dynamic_cast<const FilterModule*>(&module_))
        return filter->getModulatedMorphZ();
    if (const auto* lfo = dynamic_cast<const LFOModule*>(&module_))
        return lfo->getModulatedMorphZ();
    return 0.5f;
}

void ModuleShapesAdapter::setCursorDepth(float depth, int axis) {
    auto* z = findParameterByID(&module_, kHiddenIds[axis]);
    if (z == nullptr)
        return;
    const bool oneShot = !depthGestureOpen_ && !cursorGestureOpen_;
    if (oneShot)
        beginDepthGesture(axis);
    if (cursorGestureOpen_)
        z->beginChangeGesture();
    z->setValueNotifyingHost(z->convertTo0to1(depth));
    if (cursorGestureOpen_)
        z->endChangeGesture(); // the wheel on a held ring: the cursor gesture's undo step already covers it
    if (oneShot)
        endDepthGesture();
}

void ModuleShapesAdapter::beginDepthGesture(int axis) {
    if (depthGestureOpen_)
        return;
    depthGestureOpen_ = true;
    depthAxis_ = axis;
    gestureNode_ = graph_.getNodeForId(nodeId_);
    if (undo_ != nullptr)
        depthUndo_ = undo_->beginGesture(graph_);
    if (auto* z = findParameterByID(&module_, kHiddenIds[axis]))
        z->beginChangeGesture();
}

void ModuleShapesAdapter::endDepthGesture() {
    if (!depthGestureOpen_)
        return;
    depthGestureOpen_ = false;
    endParameterGestures({&kHiddenIds[depthAxis_], 1});
    if (!cursorGestureOpen_)
        gestureNode_ = nullptr;
    if (undo_ != nullptr)
        undo_->endGesture(graph_, depthUndo_);
}

unsigned ModuleShapesAdapter::directionsOn() const { return extraOf(module_).mask; }

void ModuleShapesAdapter::setDirectionOn(int direction, bool on) {
    auto* param = findParameterByID(&module_, synth::morph::kExtraSwitchIds[direction]);
    if (param == nullptr || (synth::restingValueOf(*param) > 0.5f) == on)
        return;
    std::shared_ptr<void> step;
    if (undo_ != nullptr)
        step = undo_->beginGesture(graph_);
    param->beginChangeGesture();
    param->setValueNotifyingHost(on ? 1.0f : 0.0f);
    param->endChangeGesture();
    if (undo_ != nullptr)
        undo_->endGesture(graph_, step);
}

} // namespace synth::ui
