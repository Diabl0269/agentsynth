#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/FadeOutPicture.h"
#include "UI/Layout/PanelResizeHandle.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class AppUndoManager;
class ShortcutManager;

namespace synth {
class TransportService;
}

// One lane of the piano roll's stack under the notes: the lane picker in its gutter, its remove button, its top-edge
// resize handle and, when it picks a controller, the curve drawn in place of the velocity sticks. The curve is edited
// by the timeline's own AutomationLaneEditor over a private one-lane scratch document, so points behave as in every
// automation lane; each committed gesture is written to the open clip as one undo step. The stack
// (PianoRollVelocityLane) owns the lanes and paints the velocity sticks. See docs/timeline/controller-lanes.md.
namespace synth::ui {

class AutomationLaneEditor;
class IconButton;
struct LanePointClipboard;

class PianoRollControllerLane
    : public juce::Component
    , private synth::TimelineDoc::Listener
    , private juce::AsyncUpdater {
public:
    static constexpr int kVelocity = -1; // shownController() while the velocity sticks show
    static constexpr int kSelectorHeight = 18;
    static constexpr int kButtonSize = 14; // the remove and add buttons in the gutter

    /** What the lane reads at every sync; `doc` or `clip` may be empty (no open clip). */
    struct Context {
        synth::TimelineDoc* doc = nullptr;
        AppUndoManager* undo = nullptr;
        synth::TransportService* transport = nullptr;
        synth::ClipId clip;
        EditTool tool = EditTool::Select;
        int gutter = 0;
        const ShortcutManager* shortcuts = nullptr;
    };

    /** `view` is the roll's own zoom and scroll (the curve scrolls it at its edges); `snapSource` holds the shared
     *  snap settings. Both outlive the lane. */
    PianoRollControllerLane(TimelineViewState& view, const TimelineViewState& snapSource);
    ~PianoRollControllerLane() override;

    void setContextProvider(std::function<Context()> provider) { context_ = std::move(provider); }
    /** Fired after shownController() changed; may be null. */
    std::function<void()> onShownChanged;
    /** Fired after a drag or a key hold in the curve scrolled the view; may be null. */
    std::function<void()> onViewScrolled;
    /** A pick from the menu: the stack applies it (swapping with a lane that shows it). Null shows it here. */
    std::function<void(int controller)> onPick;
    /** The index of another lane showing `controller` (kVelocity too), or -1. Null: no other lanes. */
    std::function<int(int controller)> laneShowing;
    /** The remove button, the menu's Remove item or Delete on the chip; may be null. */
    std::function<void()> onRemoveRequested;
    /** The menu's Add lane item; may be null. */
    std::function<void()> onAddRequested;
    /** The top-edge handle: the height asked for (unclamped), and once on release. May be null. */
    std::function<void(int desiredHeight)> onResize;
    std::function<void(int desiredHeight)> onResizeCommitted;

    /** Its place in the stack (0 = top) and the stack's size: names, ids and the remove tooltip follow them. */
    void setPlace(int index, int count);

    /** Re-reads the context and the clip's curve. Call after any change to either. */
    void sync();

    int shownController() const noexcept { return controller_; }
    bool showsCurve() const noexcept { return controller_ != kVelocity; }
    /** `controller` is 0..119, or kVelocity. */
    void showController(int controller);
    /** Velocity, then Mod wheel, Expression and every other controller the clip has a curve for, then round again. */
    void cycleLane();
    /** The controllers cycleLane() steps through after velocity. */
    std::vector<int> offeredControllers() const;
    juce::PopupMenu buildMenu() const;
    /** Takes a result of buildMenu() (0 = dismissed). */
    void applyMenuResult(int result);

    juce::Button& selector() noexcept;
    juce::Button& removeButton() noexcept;
    PanelResizeHandle& resizeHandle() noexcept { return handle_; }
    AutomationLaneEditor& curveEditor() noexcept { return *editor_; }
    /** Abandons a gesture in the curve; false when there is none. */
    bool cancelGesture();

    void resized() override;
    void mouseEnter(const juce::MouseEvent& e) override;
    /** The edit keys the curve did not take: they act on its points, never on the notes above. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Selector;
    void timelineChanged(const synth::TimelineDoc& doc) override;
    void handleAsyncUpdate() override;
    void rebuildScratchLane();
    std::vector<synth::AutomationLane::Breakpoint> clipPoints(const Context& context) const;
    void loadFromClip(const Context& context);
    void writeToClip();
    void copySnapSettings() noexcept;

    TimelineViewState& view_;
    const TimelineViewState& snapSource_;
    std::function<Context()> context_;
    int controller_ = kVelocity;
    int gutter_ = 0;
    int index_ = 0;
    int count_ = 1;
    bool loading_ = false; // the scratch lane is being filled from the clip
    bool writing_ = false; // a gesture is being written to the clip

    synth::TimelineDoc scratch_;
    synth::TrackId scratchTrack_;
    synth::LaneId scratchLane_;
    std::unique_ptr<LanePointClipboard> clipboard_;
    std::unique_ptr<AutomationLaneEditor> editor_;
    std::unique_ptr<Selector> selector_;
    std::unique_ptr<IconButton> remove_;
    PanelResizeHandle handle_{*this};
    FadeOutPicture leaving_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollControllerLane)
};

} // namespace synth::ui
