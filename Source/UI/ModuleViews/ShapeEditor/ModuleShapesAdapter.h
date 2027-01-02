#pragma once

// ModuleShapesAdapter.h -- what a module's shape list adapter shares: the undo bracket around one edit of the module's
// extra state, and the morph cursor as the module's morphX / morphY parameters (a drag is a host gesture on both and
// one undo step). FilterShapesAdapter and LfoShapesAdapter add their own shapes, axes and presets.
#include "AppUndoManager.h"
#include "Modules/ModuleBase.h"
#include "ShapeListAdapter.h"
#include <span>

namespace synth::ui {

class ModuleShapesAdapter : public ShapeListAdapter {
public:
    /** `undo` may be null (no undo steps). The module and graph must outlive the adapter. */
    ModuleShapesAdapter(ModuleBase& module, AppUndoManager* undo, juce::AudioProcessorGraph& graph,
                        juce::AudioProcessorGraph::NodeID nodeId, juce::String moduleName);
    ~ModuleShapesAdapter() override;

    void beginEdit() override;
    void endEdit() override;

    AppUndoManager* undoManager() const noexcept { return undo_; }
    bool isRestoring() const override { return undo_ != nullptr && undo_->isRestoring(); }
    int restoreSerial() const override { return undo_ != nullptr ? undo_->getRestoreSerial() : 0; }
    void applyAsRestore(const std::function<void()>& edit) override;

    bool hasCursor() const override { return true; }
    juce::Point<float> getCursor() const override;
    void setCursor(juce::Point<float> position) override;
    void beginCursorGesture() override;
    void endCursorGesture() override;
    bool is3D() const override;
    float getCursorDepth(int axis = 0) const override;
    void setCursorDepth(float depth, int axis = 0) override;
    void beginDepthGesture(int axis = 0) override;
    void endDepthGesture() override;
    unsigned directionsOn() const override;
    void setDirectionOn(int direction, bool on) override;

    /** The name the window title carries; the card refreshes it before opening. */
    void setModuleName(juce::String name) { moduleName_ = std::move(name); }
    /** Where the window keeps its grid and spectrum choices; the card supplies it before opening. May be null. */
    void setApplicationProperties(juce::ApplicationProperties* properties) noexcept { appProperties_ = properties; }
    juce::ApplicationProperties* getApplicationProperties() const override { return appProperties_; }

protected:
    ModuleBase& module_;
    juce::String moduleName_;

private:
    void endParameterGestures(std::span<const char* const> ids);

    juce::ApplicationProperties* appProperties_ = nullptr;
    AppUndoManager* undo_;
    juce::AudioProcessorGraph& graph_;
    juce::AudioProcessorGraph::NodeID nodeId_;
    juce::var before_;
    bool editOpen_ = false;
    bool cursorGestureOpen_ = false;
    bool depthGestureOpen_ = false;
    int depthAxis_ = 0; // the hidden axis the open depth gesture is on
    // AppUndoManager::Gesture each, while that gesture is open
    std::shared_ptr<void> cursorUndo_;
    std::shared_ptr<void> depthUndo_;
    juce::AudioProcessorGraph::Node::Ptr gestureNode_; // keeps the module alive while either gesture is open
};

} // namespace synth::ui
