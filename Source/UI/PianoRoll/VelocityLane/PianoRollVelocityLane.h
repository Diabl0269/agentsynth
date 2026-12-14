#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/PanelResizeHandle.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/PianoRoll/ControllerLane/PianoRollControllerLane.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// PianoRollVelocityLane — the velocity strip under the piano roll's note grid: one stick per note
// at the note's start x, its height the note's velocity. It owns the strip's painting, hit-testing,
// hover readout and the per-gesture drag state (stick / pen / ramp) and preview values, and knows
// nothing about PianoRollComponent: everything it reads and every edit it makes goes through the
// Host callbacks. Painting is in PianoRollVelocityLanePainting.cpp, gestures in
// PianoRollVelocityLaneGestures.cpp. See docs/timeline/piano-roll.md#velocity-strip.
namespace synth::ui {

class PianoRollVelocityLane : public juce::Component {
public:
    // The strip's height while shown.
    static constexpr int kDefaultHeight = 64;
    // The least a drag on the top-edge handle can shrink the strip to.
    static constexpr int kMinHeight = 32;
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
    };

    // Every member may be left empty; an empty provider reads as "nothing", an empty callback as
    // "nobody listening". All are called on the message thread only.
    struct Host {
        std::function<std::vector<Stick>()> sticks;
        std::function<int()> gutterWidth; // px at the left edge that hold the scale, not sticks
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
    };

    enum class Gesture { None, Stick, Pen, Ramp };

    PianoRollVelocityLane();
    ~PianoRollVelocityLane() override;

    void setHost(Host host);
    /** The controller lanes, or null without views in the host. */
    PianoRollControllerLane* controllerLane() noexcept { return controller_.get(); }
    void syncController();
    juce::String shownLaneName() const;
    bool showsController() const noexcept { return controller_ != nullptr && controller_->showsCurve(); }
    /** What a Tab lands on for the strip: the curve while one shows, else the strip itself. */
    juce::Component& plotStop() noexcept;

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
    // The strip less the focus ring's stroke and gap: the scale, guides, sticks and separator are drawn inside it.
    juce::Rectangle<float> plotRect() const;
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
    PanelResizeHandle resizeHandle_{*this};
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver fade_;
    // Each note's stored velocity as of the last sync (x of the tween's points, keyed by note id).
    std::map<synth::NoteId, int> restingVelocity_;
    KeyedPointTween velocityTween_{*this};
    std::unique_ptr<PianoRollControllerLane> controller_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PianoRollVelocityLane)
};

} // namespace synth::ui
