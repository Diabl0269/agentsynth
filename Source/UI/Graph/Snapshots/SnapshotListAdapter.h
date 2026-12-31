#pragma once

// SnapshotListAdapter.h -- a module's snapshots as the list a morph map edits: each snapshot is one dot, the ring is
// the map's cursor (snapX, snapY, snapZ), and every edit is one undo step of the graph.
#include "UI/ModuleViews/ShapeEditor/ShapeListAdapter.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

class AppUndoManager;

namespace synth {
class ModuleSnapshots;
}

namespace synth::ui {

class SnapshotListAdapter : public ShapeListAdapter {
public:
    /** `undo` may be null (no undo steps). The module, its snapshots and the graph must outlive the adapter. */
    SnapshotListAdapter(juce::AudioProcessor& module, ModuleSnapshots& snapshots, AppUndoManager* undo,
                        juce::AudioProcessorGraph& graph);

    /** Takes every snapshot away with the cables and lanes on the ring, as an undo step of its own. Unset, the list is
     *  only cleared. */
    std::function<void()> removeAll;
    /** The card's name, for the window title. */
    std::function<juce::String()> cardName;

    std::vector<ShapeItem> getShapes() const override;
    /** Matches items to snapshots by `payload`: a second item with the same payload is a copy of that snapshot, and an
     *  unknown payload is a new snapshot holding the module as it is now. An empty list goes through removeAll. */
    void setShapes(const std::vector<ShapeItem>& shapes) override;
    int getGeneration() const override;
    /** Nests: only the outermost pair makes the undo step. */
    void beginEdit() override;
    void endEdit() override;
    int getMaxShapes() const override;
    /** Named with the lowest "Snapshot N" not in use. */
    ShapeItem makeShapeAt(float x, float y) const override;
    bool canBeEmpty() const override { return true; }
    LfoCustomWave blendCurveAt(const ShapeCursor&) const override { return {}; } // a snapshot has no curve to draw

    bool isRestoring() const override;
    int restoreSerial() const override;

    bool hasCursor() const override;
    juce::Point<float> getCursor() const override;
    void setCursor(juce::Point<float> position) override;
    void beginCursorGesture() override;
    void endCursorGesture() override;
    bool is3D() const override;
    /** The ring has three directions, so every axis but 0 rests in the middle and takes no edit. */
    float getCursorDepth(int axis = 0) const override;
    void setCursorDepth(float depth, int axis = 0) override;
    void beginDepthGesture(int axis = 0) override;
    void endDepthGesture() override;

    /** False while the module has no voices of its own: every note then shares the ring. */
    bool hasPerNote() const override;
    MorphPerNote getPerNote() const override;
    void setPerNote(const MorphPerNote& perNote) override;
    PitchInput pitchInput() const override;
    bool needsPitch(MorphPerNote::Mode mode) const override;
    bool setPerNoteConnectingPitch(const MorphPerNote& perNote) override;
    std::array<MorphNoteDot, 8> noteDots() const override;
    void setPitchHooks(PitchHooks hooks) { hooks_ = std::move(hooks); }
    /** The voices held down now, a bit each, for a module that hears no note end by itself: a pitch stays up after its
     *  note. Unset or nullopt, such a note's dot stays. */
    std::function<std::optional<unsigned>()> heldVoices;

    juce::ApplicationProperties* getApplicationProperties() const override { return properties_; }
    void setApplicationProperties(juce::ApplicationProperties* properties) noexcept { properties_ = properties; }
    juce::String getWindowTitle() const override;

private:
    juce::RangedAudioParameter* axisParam(int axis) const;
    void beginGesture(int firstAxis, int lastAxis);
    void endGesture(int firstAxis, int lastAxis);

    juce::AudioProcessor& module_;
    ModuleSnapshots& snapshots_;
    AppUndoManager* undo_;
    juce::AudioProcessorGraph& graph_;
    juce::ApplicationProperties* properties_ = nullptr;
    PitchHooks hooks_;
    int editDepth_ = 0;
    bool removedAll_ = false;
    bool cursorGestureOpen_ = false;
    int cursorGestureLastAxis_ = 1;
    bool depthGestureOpen_ = false;
};

} // namespace synth::ui
