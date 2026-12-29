#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/PanelResizeHandle.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/PianoRoll/ControllerLane/ControllerLaneSet.h"
#include "UI/PianoRoll/ControllerLane/PianoRollControllerLane.h"
#include "UI/PianoRoll/VelocityLane/VelocityLaneSlide.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// PianoRollVelocityLane — the strip under the piano roll's note grid: a stack of lanes, top to
// bottom, each a PianoRollControllerLane with its own chip, height and (for a controller) curve. The
// lane that shows Velocity draws one stick per note at the note's start x, its height the note's
// velocity; the strip owns that lane's painting, hit-testing, hover readout and the per-gesture drag
// state (stick / pen / ramp) and preview values, and knows nothing about PianoRollComponent:
// everything it reads and every edit it makes goes through the Host callbacks. Painting is in
// PianoRollVelocityLanePainting.cpp, gestures in PianoRollVelocityLaneGestures.cpp, the lane stack
// in PianoRollVelocityLaneRows.cpp. See docs/timeline/piano-roll.md#velocity-strip and
// docs/timeline/controller-lanes.md.
namespace synth::ui {

class IconButton;

class PianoRollVelocityLane : public juce::Component {
public:
    // The strip's height while shown.
    static constexpr int kDefaultHeight = 64;
    // The least a drag on a lane's top-edge handle can shrink that lane to (its chip and buttons fit).
    static constexpr int kMinHeight = 44;
    // How long a lane takes to rise in or sink away (the scale panel's slide).
    static constexpr double kLaneSlideMs = 200.0;
    // Readout fade, ms (docs/layout/animation.md "Motion rules").
    static constexpr double kReadoutFadeInMs = 160.0;
    static constexpr double kReadoutFadeOutMs = 110.0;
    // How close (px, horizontally) a press must land to a stick to grab it.
    static constexpr int kStickHitPx = 5;

    // One note as the strip draws it. `x` is in this component's coordinates.
    struct Stick {
        synth::NoteId id;
        int x = 0;
        int velocity = 100;
        bool selected = false;
        juce::Colour colour;
        float grow = 1.0f; // of its height, while its note grows in or shrinks away
        float alpha = 1.0f;
    };

    // Every member may be left empty; an empty provider reads as "nothing", an empty callback as
    // "nobody listening". All are called on the message thread only.
    struct Host {
        std::function<std::vector<Stick>()> sticks;
        std::function<std::vector<Stick>()> leaving; // of removed notes still shrinking: drawn, never hit
        std::function<int()> gutterWidth;            // px at the left edge that hold the scale, not sticks
        std::function<bool()> isDrawToolActive;
        std::function<void(const std::map<synth::NoteId, int>&)> onPreview;
        std::function<void(const std::vector<std::pair<synth::NoteId, int>>&)> onCommit;
        std::function<void()> onCancel;
        // The top-edge handle's drag: the height asked for, UNCLAMPED (the owner clamps, re-lays
        // out and persists); the commit fires once on release, only if the drag moved.
        std::function<void(int desiredHeight)> onResizeRequest;
        std::function<void(int desiredHeight)> onResizeCommitted;
        // Every drag event of a pen or ramp (the drags that follow the roll's view), with the pointer and the press in
        // lane coordinates: the owner runs its edge scroll from them and calls followScroll after each scroll.
        std::function<void(juce::Point<int> pointer, juce::Point<int> press)> onDragAt;
        // The controller lanes drawn over the sticks: made only when both views are given.
        TimelineViewState* view = nullptr;
        const TimelineViewState* snapSource = nullptr;
        std::function<PianoRollControllerLane::Context()> controllerContext;
        std::function<void()> onViewScrolled;
        // The lane set changed (added, removed, picked, resized): the owner remembers it.
        std::function<void(const ControllerLaneSet&)> onLanesChanged;
        // Remove on the only lane: the owner hides the whole strip.
        std::function<void()> onHideRequested;
    };

    enum class Gesture { None, Stick, Pen, Ramp };

    PianoRollVelocityLane();
    ~PianoRollVelocityLane() override;

    void setHost(Host host);
    /** The top lane, or null without views in the host. */
    PianoRollControllerLane* controllerLane() noexcept { return laneAt(0); }
    void syncController();
    /** The name of what keyLane() shows. */
    juce::String shownLaneName() const;
    /** True while no lane draws the velocity sticks. */
    bool showsController() const noexcept { return velocityRow() < 0 && !rows_.empty(); }
    /** What a Tab lands on for the top lane: the curve while one shows, else the strip itself. */
    juce::Component& plotStop() noexcept { return plotStopFor(0); }
    juce::Component& plotStopFor(int lane) noexcept;

    // ---- The lane stack (PianoRollVelocityLaneRows.cpp) ----
    int laneCount() const noexcept { return static_cast<int>(rows_.size()); }
    /** Lane `index` (0 = top), or null. */
    PianoRollControllerLane* laneAt(int index) noexcept;
    /** The lane showing velocity, or -1. */
    int velocityRow() const noexcept;
    /** What each lane shows and its height, top to bottom. */
    ControllerLaneSet laneSet() const;
    /** Replaces the lanes at once, no slide (a restore). An empty set is one Velocity lane. */
    void restoreLanes(const ControllerLaneSet& set);
    /** Appends a lane that rises in from the bottom edge; returns its index. -1 without views in the host. */
    int addLane();
    /** Removes lane `index`, which sinks away while the others close the gap; the only lane hides the strip instead.
     *  False when nothing changed. */
    bool removeLane(int index);
    /** Shows `shows` in lane `index`; a lane already showing it takes lane `index`'s old content. */
    void pickInLane(int index, int shows);
    /** The lane the next-lane key acts on: the one holding keyboard focus, else the last one used, else the top. */
    int keyLane() const;
    /** The sum of the lanes' heights as they are drawn now (mid-slide included). */
    int desiredHeight() const;
    /** Every keyboard stop of the stack in reading order: per lane its chip, remove, (add) and plot. */
    std::vector<juce::Component*> tabStops();
    juce::Button& addButton() noexcept;
    /** The rectangle lane `index` is laid out in (it may reach past the bottom edge while it rises in). */
    juce::Rectangle<int> laneBounds(int index) const;
    bool isLaneSliding() const;
    // Tests: put lane `index`'s slide (or the leaving lane's, index -1) at `progress` and lay out.
    void setLaneSlideProgressForTest(int index, float progress);

    // Abandons an in-flight gesture (nothing committed, onCancel fired); false when idle.
    bool cancelGesture();
    bool isGestureActive() const noexcept;
    Gesture getGesture() const noexcept;
    // True while a pen or ramp is live: the drags that follow the roll's view sideways.
    bool followsView() const noexcept { return gesture_ == Gesture::Pen || gesture_ == Gesture::Ramp; }
    // The roll's view moved `movedPx` under a still pointer: re-derives the gesture against the new note places.
    void followScroll(double movedPx);

    // An undo or redo that changed notes' velocities eases the sticks (and the notes the roll colours by velocity)
    // to the restored values: the roll hands the lane every note's velocity after each refresh from the document, and
    // asks drawnVelocity() for what to draw (the stored value when nothing glides). With `restored` false a change
    // lands at once. Reduce Motion lands it and fades the stick in; Animations Off lands it plain.
    void syncVelocities(const std::vector<synth::MidiNote>& notes, bool restored);
    int drawnVelocity(synth::NoteId id, int velocity) const;
    float velocityAlpha(synth::NoteId id) const;
    bool isVelocityGliding() const noexcept { return velocityTween_.isAnimating(); }
    // Tests: glide as if the strip were on screen, and step the glide's clock.
    void forceVelocityGlideForTest(bool force) noexcept { velocityTween_.forceAnimateForTest(force); }
    void stepVelocityGlideForTest(double ms) { velocityTween_.stepForTest(ms); }

    // The y of `velocity`'s stick head, in this component's coordinates.
    float yForVelocity(int velocity) const noexcept;
    int velocityForY(float y) const noexcept;

    // The note whose value is shown next to its stick (hovered or being dragged), or invalid.
    synth::NoteId getReadoutNote() const noexcept;
    // The readout's fade (0 hidden .. 1 settled); it is also the readout's alpha.
    float getReadoutOpacity() const noexcept;
    /** The top lane's top-edge handle. */
    PanelResizeHandle& getResizeHandle() noexcept;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    // Escape cancels a gesture; every other key falls through to the parent.
    bool keyPressed(const juce::KeyPress& key) override;
    // The accent focus ring is drawn round the whole strip while it holds keyboard focus.
    void focusGained(juce::Component::FocusChangeType) override { repaint(); }
    void focusLost(juce::Component::FocusChangeType) override { repaint(); }

private:
    struct Row {
        std::unique_ptr<PianoRollControllerLane> lane;
        int height = kDefaultHeight; // the lane's own height; layout scales all lanes to the strip
        VelocityLaneSlide slide;     // 1 = fully in
    };
    // A removed lane's picture, sinking away in the slot it left.
    struct Leaving {
        int at = 0; // the slot sits above the row that now has this index
        int height = 0;
        juce::Image picture;
        VelocityLaneSlide slide;
    };

    // The velocity lane less the focus ring's stroke and gap: the scale, guides, sticks and separator are drawn inside
    // it. Empty while no lane shows velocity.
    juce::Rectangle<float> plotRect() const;
    juce::Rectangle<int> velocityRowBounds() const;
    PianoRollControllerLane& makeLane();
    void wireLane(PianoRollControllerLane& lane);
    int rowIndexOf(const PianoRollControllerLane& lane) const;
    void layoutRows();
    void slideRow(Row& row, float target);
    void requestHeight(); // ask the owner for desiredHeight(), then lay out
    void notifyLanes();   // the owner remembers the set
    void resizeRow(const PianoRollControllerLane& lane, int desired, bool commit);
    void paintRowChrome(juce::Graphics& g, juce::Rectangle<int> row, int gutter, bool velocity);
    float plotTop() const noexcept;
    float plotBottom() const noexcept;
    int gutterWidth() const;
    std::vector<Stick> currentSticks() const;

    void beginGesture(juce::Point<float> pos, bool shift);
    void updateGesture(juce::Point<float> pos);
    void applyStickDrag(juce::Point<float> pos);
    void applyLine(juce::Point<float> from, juce::Point<float> to, bool accumulate);
    void publishPreview();
    void finishGesture(bool commit);
    synth::NoteId stickUnder(juce::Point<float> pos) const;

    void paintScale(juce::Graphics& g, int gutter);
    void paintSticks(juce::Graphics& g, int gutter);
    void paintReadout(juce::Graphics& g, const Stick& stick, int velocity);
    juce::Rectangle<int> readoutBox(const Stick& stick, int velocity, float t);

    // The one place the readout note changes: fades on appear / disappear only (see .cpp).
    void setReadout(synth::NoteId next);
    void fadeReadoutIn();
    void fadeReadoutOut();
    void setReadoutOpacity(float value);

    Host host_;
    Gesture gesture_ = Gesture::None;
    // What the notes looked like when the gesture began, and which of them it may touch.
    std::vector<Stick> origins_;
    std::vector<Stick> eligible_;
    std::map<synth::NoteId, int> preview_;
    // Stick gesture: the grabbed note, and whether it drags the whole selection by a delta.
    synth::NoteId grabbed_;
    bool grabbedRelative_ = false;
    juce::Point<float> anchor_;
    juce::Point<float> lastPos_;
    synth::NoteId hovered_;
    synth::NoteId readout_;
    // The readout as last painted, kept so a fade-out keeps drawing it after readout_ is cleared.
    struct ShownReadout {
        Stick stick;
        int velocity = 0;
    };
    std::optional<ShownReadout> shown_;
    float readoutOpacity_ = 0.0f;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver fade_;
    // Each note's stored velocity as of the last sync (x of the tween's points, keyed by note id).
    std::map<synth::NoteId, int> restingVelocity_;
    KeyedPointTween velocityTween_{*this};
    std::vector<std::unique_ptr<Row>> rows_;
    std::unique_ptr<Leaving> leaving_;
    std::vector<std::unique_ptr<PianoRollControllerLane>> retired_; // removed lanes, freed after their call unwinds
    std::vector<juce::Rectangle<int>> rowBounds_;
    juce::Rectangle<int> leavingBounds_;
    int lastLane_ = 0;
    bool quiet_ = false;    // restoring: nothing to remember
    bool resizing_ = false; // a lane's top-edge drag is under way
    std::unique_ptr<IconButton> add_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollVelocityLane)
};

} // namespace synth::ui
