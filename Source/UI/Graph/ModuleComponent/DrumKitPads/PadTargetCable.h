#pragma once

// PadTargetCable.h (docs/modules/drum-kit.md#instrument-pads): the cable the "cable to a pad's instrument"
// preference draws from a Drum Kit pad to the card that pad plays. It is a picture, not a patch connection: nothing
// is added to the graph, the project or undo. It draws out and pulls back with the motion of every other cable
// (CableRetractAnimator), takes no clicks and is not in the accessibility tree.

#include "UI/Graph/CableRetractAnimator/CableRetractAnimator.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/PadTargetCableSetting.h"
#include "UI/Layout/UIAnimation.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class PadTargetCable
    : public juce::Component
    , private juce::ComponentListener {
public:
    /** Where a cable starts: `area` in the coordinates of `component`, which sits on `card`. */
    struct Source {
        juce::Component* component = nullptr;
        juce::Component* card = nullptr;
        juce::Rectangle<int> area;
    };

    PadTargetCable();
    ~PadTargetCable() override;

    /** Draws the cable out from `source` to `target` on `target`'s canvas. */
    void connect(Source source, juce::Component& target, juce::Colour colour);
    /** Pulls it back into the pad from as far as it is drawn now. */
    void release();
    bool isConnected() const noexcept { return wanted_; }
    bool isMoving() const noexcept { return motion_.isLive(); }

    /** The wire as drawn now, in canvas coordinates, and how opaque; both ends equal when nothing is drawn. */
    CableRetractAnimator::VisibleCable drawnCable() const;
    float drawnAlpha() const;

    /** Runs the motion although the canvas is not showing, and steps it with no clock. */
    void setForceMotionForTest(bool force) noexcept { forceMotion_ = force; }
    void applyAtMsForTest(double ms);

    void paint(juce::Graphics& g) override;

private:
    void componentMovedOrResized(juce::Component&, bool, bool) override { follow(); }
    void componentBeingDeleted(juce::Component&) override;
    bool canAnimate() const;
    void watch(bool on);
    void follow();
    void start(double fromMs = 0.0);
    void settle();
    float reached() const; // how much of the pad-to-card run is drawn, 0 to 1
    void repaintWire();

    CableRetractAnimator motion_;
    AnimationDriver driver_;
    juce::VBlankAnimatorUpdater updater_{this};
    juce::Component::SafePointer<juce::Component> source_, sourceCard_, target_;
    juce::Rectangle<int> area_;
    juce::Rectangle<int> painted_; // where the wire was last drawn
    float floorAlpha_ = 0.0f;      // a cable caught while pulling back never dims as it draws out again
    CableRetractAnimator::VisibleCable cable_;
    juce::Colour colour_;
    bool wanted_ = false;
    bool forceMotion_ = false;
};

/** Two cables that hand over to each other, as the rings do: one pulls back while the next draws out. */
class PadTargetCables {
public:
    /** Null `target` clears. The same source and target again only picks up a new place or colour. */
    void connect(PadTargetCable::Source source, juce::Component* target, juce::Colour colour);
    const PadTargetCable& live() const { return *cables_[live_]; }
    PadTargetCable& cable(size_t i) { return *cables_[i]; }
    size_t liveIndex() const noexcept { return live_; }

private:
    std::array<std::unique_ptr<PadTargetCable>, 2> cables_{std::make_unique<PadTargetCable>(),
                                                           std::make_unique<PadTargetCable>()};
    size_t live_ = 0;
    juce::Component::SafePointer<juce::Component> target_;
    juce::Rectangle<int> area_;
};

} // namespace synth::ui
