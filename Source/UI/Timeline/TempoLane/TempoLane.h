#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class AppUndoManager;

namespace synth {
class TransportService;
struct TransportDoc;
} // namespace synth

// The song's tempo lane, pinned under the ruler so it never scrolls away with the tracks: jumps and ramps drawn as
// points, edited by the timeline's own AutomationLaneEditor over a one-lane scratch document (as the piano roll's
// controller lanes are). Its Tempo button sits on the Add row right above it, and the lane grows down from under that
// row and folds back into it. See docs/timeline/tempo-lane.md.
namespace synth::ui {

class AutomationLaneEditor;
struct LanePointClipboard;

class TempoLane
    : public juce::Component
    , private synth::TimelineDoc::Listener
    , private juce::AsyncUpdater {
public:
    static constexpr int kOpenHeight = 56;
    static constexpr double kMotionMs = 160.0;

    /** `panelView` is the timeline's zoom and scroll; it outlives the lane. */
    explicit TempoLane(TimelineViewState& panelView);
    ~TempoLane() override;

    void setTransport(synth::TransportService* transport);
    void setRestoreSource(const AppUndoManager* undo);
    /** Where the open or folded state is kept between sessions (null: not kept); restores it without motion. */
    void setSettings(juce::PropertiesFile* settings);
    /** The width of the header column the lane's own header fills. */
    void setHeaderWidth(int width);

    /** Records an edit of the song's tempo as one undo step and applies it; null applies it directly. */
    std::function<void(const synth::TransportDoc&)> onEdit;
    /** The drawn height changed (a fold or unfold frame): the owner lays out again. */
    std::function<void()> onHeightChanged;
    /** The lane opened or folded (by its button, its action or setOpen). */
    std::function<void(bool)> onOpenChanged;
    /** A drag in the curve scrolled its view: the owner repaints what shares the panel's view. */
    std::function<void()> onViewScrolled;

    bool isOpen() const noexcept { return open_; }
    /** Opens or folds; `animate` false lands at once (a load). Reduce Motion and Animations Off land at once too. */
    void setOpen(bool open, bool animate = true);
    void toggleOpen() { setOpen(!open_); }
    /** The height to lay the lane out at now: 0 folded, kOpenHeight open, in between while it moves. */
    int drawnHeight() const noexcept;
    float openness() const noexcept { return openness_; }

    /** Re-reads the song's tempo (after an undo, a load, the popover). */
    void sync();
    /** Repaints after the panel's view moved. */
    void viewChanged();

    ToolbarButton& toggleButton() noexcept { return *toggle_; }
    AutomationLaneEditor& curveEditor() noexcept { return *editor_; }
    /** The points the curve shows now. */
    std::vector<synth::AutomationLane::Breakpoint> shownPointsForTest() const;
    /** Steps a fold in flight by hand (t: eased progress, 1 lands it). */
    void stepMotionForTest(float t);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;

private:
    void timelineChanged(const synth::TimelineDoc& doc) override;
    void handleAsyncUpdate() override;
    void copyView();
    void rebuildScratchLane(double minBpm, double maxBpm);
    void loadFromTransport();
    void writeToTransport();
    void motionFrame(float t);
    void landMotion();
    juce::Rectangle<int> headerArea() const;

    TimelineViewState& panelView_;
    TimelineViewState laneView_; // the panel's mapping, snapped to whole bars
    synth::TransportService* transport_ = nullptr;
    juce::PropertiesFile* settings_ = nullptr;
    int headerWidth_ = 0;
    bool open_ = false;
    float openness_ = 0.0f;
    float motionFrom_ = 0.0f;
    bool loading_ = false;
    bool writing_ = false;
    std::pair<double, double> range_{60.0, 140.0};

    synth::TimelineDoc scratch_;
    synth::TrackId scratchTrack_;
    synth::LaneId scratchLane_;
    std::unique_ptr<LanePointClipboard> clipboard_;
    std::unique_ptr<AutomationLaneEditor> editor_;
    std::unique_ptr<ToolbarButton> toggle_;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver motion_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TempoLane)
};

} // namespace synth::ui
