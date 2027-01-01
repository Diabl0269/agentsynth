#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/EdgeResizeHandle.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class AppUndoManager;
class ShortcutManager;

namespace synth {
class TransportService;
struct TransportDoc;
} // namespace synth

// The song's tempo lane, pinned under the ruler so it never scrolls away with the tracks: jumps and ramps drawn as
// points, edited by the timeline's own AutomationLaneEditor over a one-lane scratch document (as the piano roll's
// controller lanes are). Its Tempo button sits on the Add row right above it, and the lane grows down from under that
// row and folds back into it. Its bottom edge resizes it. See docs/timeline/tempo-lane.md.
namespace synth::ui {

class AutomationLaneEditor;
class ToolbarButton;
struct LanePointClipboard;

class TempoLane
    : public juce::Component
    , private synth::TimelineDoc::Listener
    , private juce::AsyncUpdater {
public:
    static constexpr int kDefaultHeight = 56;
    static constexpr int kMinHeight = 40;
    static constexpr int kMaxHeight = 240;
    static constexpr double kHeightStepFactor = 1.25; // one taller or shorter key, as on a track or lane row
    static constexpr double kMotionMs = 160.0;

    /** `panelView` is the timeline's zoom, scroll and Snap; it outlives the lane. */
    explicit TempoLane(TimelineViewState& panelView);
    ~TempoLane() override;

    void setTransport(synth::TransportService* transport);
    void setRestoreSource(const AppUndoManager* undo);
    /** Where the open state and height are kept between sessions (null: not kept); restores them without motion. */
    void setSettings(juce::PropertiesFile* settings);
    /** The width of the header column the lane's own header fills. */
    void setHeaderWidth(int width);
    /** The most the lane may be laid out at now; the kept height is left as it is. */
    void setAvailableHeight(int height);
    /** Where the height keys are read from; must outlive the lane or be cleared with null. */
    void setShortcutManager(const ShortcutManager* shortcuts);

    /** Records an edit of the song's tempo as one undo step and applies it; null applies it directly. */
    std::function<void(const synth::TransportDoc&)> onEdit;
    /** Why an edit was refused, in plain words; the owner shows it. */
    std::function<void(const juce::String&)> onMessage;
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
    /** The height to lay the lane out at now: 0 folded, the lane's height open, in between while it moves. */
    int drawnHeight() const noexcept;
    /** The height the lane opens to (a view setting, never an undo step). */
    int getLaneHeight() const noexcept { return height_; }
    /** One key press taller (+1) or shorter (-1), or the default (0). */
    void stepHeight(int direction);
    EdgeResizeHandle& heightHandle() noexcept { return handle_; }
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
    /** Steps a height ease in flight by hand (t: eased progress, 1 lands it). */
    void stepHeightForTest(float t);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void parentHierarchyChanged() override;

private:
    void timelineChanged(const synth::TimelineDoc& doc) override;
    void handleAsyncUpdate() override;
    void rebuildScratchLane(double minBpm, double maxBpm);
    void loadFromTransport();
    void writeToTransport();
    void motionFrame(float t);
    void landMotion();
    juce::Rectangle<int> headerArea() const;
    int laidHeight() const noexcept;
    void applyHeight(int height, bool animate);
    void keepHeight();
    void showLaidHeight();
    void refreshHandleTip();

    synth::TransportService* transport_ = nullptr;
    juce::PropertiesFile* settings_ = nullptr;
    int headerWidth_ = 0;
    int height_ = kDefaultHeight;
    float shownHeight_ = (float)kDefaultHeight; // trails height_ while a key step or a reset eases
    float heightFrom_ = (float)kDefaultHeight;
    int available_ = kMaxHeight;
    int dragStartHeight_ = kDefaultHeight;
    const ShortcutManager* shortcuts_ = nullptr;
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
    AnimationDriver heightMotion_;
    EdgeResizeHandle handle_{EdgeResizeHandle::Axis::Vertical};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TempoLane)
};

} // namespace synth::ui
