#pragma once

// MacroCardFaceGrowth.h -- a folded card already on screen whose face gets controls added at its end, or loses them on
// undo: the card glides to its new height while the controls grow in or shrink away with it, instead of the new face
// appearing at once. docs/layout/macro-fold-motion.md#a-face-that-gets-a-row.

#include "Modules/CardLayout.h"
#include "UI/Graph/CardBody/CardBodySwapMotion.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include <vector>

class CardGlideAnimator;

namespace synth {

class CardBody;

class MacroCardFaceGrowth {
public:
    explicit MacroCardFaceGrowth(juce::Component& card)
        : card_(card)
        , glide_(card) {}

    /** Before the shown body is replaced, its processors alive: pictures the controls `now` no longer has. */
    void faceWillChange(const CardBody& body, const CardLayout& was, const CardLayout& now);
    /** After the new body is laid out. Does nothing without a faceWillChange that took. */
    void faceChanged(const CardBody& body);
    /** Once the pass has given the card its final bounds: starts the motion when `glide`'s Scopes have closed, or keeps
     *  the height a running one has reached. `animate` false (hidden or new card) lands everything. */
    void settle(CardGlideAnimator& glide, uint32_t cardKey, bool animate, std::function<void()> landed);
    /** The height to draw for a card measured at `measured`: a running motion's, re-aimed there, else that one. */
    int heightFor(int measured) { return glide_.heightFor(measured); }
    /** Lands a running motion now. */
    void finish();
    /** The shown body is about to be freed: lets go of its controls. */
    void releaseControls();

    bool isGliding() const noexcept { return glide_.isGliding(); }

    void setAnimateOffScreenForTest(bool animate) noexcept { offScreen_ = animate; }
    /** Draws the frame `ms` into the motion. */
    void stepForTest(double ms);
    const SwapMotion* controlsForTest() const noexcept { return controls_.get(); }

private:
    bool canAnimate() const;
    void start(int from, std::function<void()> landed);

    juce::Component& card_;
    CardHeightGlide glide_;
    std::unique_ptr<SwapMotion> controls_;
    std::set<juce::String> shownBefore_;
    std::vector<SwapMotion::Departure> leaving_;
    std::vector<SwapMotion::Arrival> arriving_;
    int widthBefore_ = 0, heightBefore_ = 0;
    bool pending_ = false, queued_ = false, offScreen_ = false;
};

} // namespace synth
