#pragma once

// CardHeightGlide (docs/layout/animation.md#fading-things-in-and-out, "Macros count"): a card whose measured height
// changes in one go (the Macros bank's Controllers count) draws that change as a glide instead of a snap. The layout
// stays final: the card measures itself at its new height as always, and this object only holds the DRAWN height back
// and eases it to the measured one (160 ms `easeOutCubic`, 80 ms under Reduce Motion, at once under Animations Off or
// when the card is not on screen). A measure that arrives mid-glide with another height continues from the drawn one.
// A card whose width changes by a control its conditions add or take (beginSize) glides the width the same way, on
// the curve and time the neighbours slide with, so the two edges never cross: the owner lays the body out at the final
// width and holds it there (`heldSize`) while the card's drawn edge clips or follows. What is anchored to the right
// edge (the Out lane, the mode row's right end) is drawn `rideOffset` away from there, so it rides that edge.
// The neighbours are made room for once, by the owner (a growing card asks for its final footprint when the glide
// starts, a shrinking one gives the room back when it has landed: `settled`), never per frame.
#include "UI/Graph/CardBody/MacroJackFade.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>

namespace synth {

class CardHeightGlide {
public:
    static constexpr double kMs = 160.0;
    static constexpr double kReducedMs = 80.0;
    /** How long a glide takes now (Reduce Motion shortens it); what rides the glide (the knobs the count adds or
     *  takes away, SwapMotion::rideContainer) takes this one duration, so it lands on the card's last frame. */
    static double durationMs() { return ui::motionMs(kMs, kReducedMs); }

    explicit CardHeightGlide(juce::Component& card)
        : card_(card)
        , updater_(&card) {}
    ~CardHeightGlide() { driver_.stop(updater_); }

    /** True when a change would be drawn as a glide now (the card is on screen and Animations is not Off). */
    bool canGlide() const { return ui::FadeVisibility::canAnimateIn(card_.getParentComponent()); }
    bool isGliding() const noexcept { return driver_.isRunning(); }
    int drawnHeight() const noexcept { return drawn_; }
    /** The height the running glide is easing to (the last measure). */
    int targetHeight() const noexcept { return to_; }
    /** The size the running glide is easing to; the width is the card's own when only the height glides. */
    juce::Point<int> targetSize() const noexcept { return {wide_ ? toWidth_ : card_.getWidth(), to_}; }
    /** While a running glide draws another width than the measured one: the size the card is drawn at. */
    std::optional<juce::Point<int>> heldSize() const noexcept {
        if (!isGliding() || !wide_)
            return std::nullopt;
        return juce::Point<int>(drawnWidth_, drawn_);
    }

    /** How far the drawn right edge is from the final one; 0 at rest. Right from a glide's first frame, which is
     *  drawn before the driver reports itself running. */
    int rideOffset() const noexcept { return wide_ ? drawnWidth_ - toWidth_ : 0; }

    /** Starts drawing the card at `from` and easing to `to`; the caller has measured the card at `to` and asked
     *  the neighbours for the room a growth needs. `settled` runs once when the glide has landed. */
    void begin(int from, int to, std::function<void()> settled) {
        settled_ = std::move(settled);
        frame_ = {};
        wide_ = false;
        tall_ = true;
        run(from, to);
    }

    /** As begin(), for the width too. `frame` runs after each drawn size (the cables follow the card's edge). A
     *  height that does not change here keeps following the measure (heightFor), so another block's own fade is
     *  not eased twice. */
    void beginSize(juce::Point<int> from, juce::Point<int> to, std::function<void()> frame,
                   std::function<void()> settled) {
        settled_ = std::move(settled);
        frame_ = std::move(frame);
        wide_ = from.x != to.x;
        tall_ = from.y != to.y;
        drawnWidth_ = from.x;
        toWidth_ = to.x;
        run(from.y, to.y);
    }

    /** A measure mid-glide found another width: a width glide continues to it from the drawn one. */
    void aimWidth(int measured) {
        if (!isGliding() || !wide_ || measured == toWidth_)
            return;
        toWidth_ = measured;
        run(drawn_, to_);
    }

    /** The height to give the card for a fresh measure of `measured`: the drawn height while a glide runs (a
     *  different measure re-aims the glide from where it is), the measure otherwise. */
    int heightFor(int measured) {
        if (!isGliding())
            return measured;
        if (wide_ && !tall_)
            return drawn_ = from_ = to_ = measured;
        if (measured != to_)
            run(drawn_, measured);
        return drawn_;
    }

    /** Lands a running glide on its last frame now. */
    void finish() {
        if (!isGliding())
            return;
        driver_.stop(updater_);
        land();
    }

    /** A Macros bank's jacks ride the same change (MacroJackFade): started at `count` outputs, made once. */
    MacroJackFade& jacksAt(int count) {
        if (!jacks_)
            jacks_.emplace(card_, count);
        return *jacks_;
    }
    MacroJackFade* jacks() noexcept { return jacks_ ? &*jacks_ : nullptr; }

    /** Test seam: advances the running glide to `ms` after it began (no VBlank reaches an off-screen card). */
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    void run(int from, int to) {
        from_ = from;
        to_ = to;
        drawn_ = from;
        fromWidth_ = drawnWidth_;
        apply();
        const double ms = durationMs();
        const bool reduced = ui::prefersReducedMotion();
        driver_.start(
            updater_, std::max(1.0, ms), [reduced](float t) { return reduced ? t : ui::easeOutCubic(t); },
            [this](float e) {
                drawn_ = from_ + static_cast<int>(std::lround(static_cast<double>(to_ - from_) * e));
                drawnWidth_ =
                    fromWidth_ + static_cast<int>(std::lround(static_cast<double>(toWidth_ - fromWidth_) * e));
                apply();
            },
            [this] { land(); });
    }

    void land() {
        drawn_ = to_;
        drawnWidth_ = toWidth_;
        apply();
        if (auto done = std::exchange(settled_, {}))
            done();
    }

    void apply() {
        card_.setSize(wide_ ? drawnWidth_ : card_.getWidth(), drawn_);
        if (frame_)
            frame_();
    }

    juce::Component& card_;
    juce::VBlankAnimatorUpdater updater_;
    ui::AnimationDriver driver_;
    std::function<void()> settled_;
    std::function<void()> frame_;
    std::optional<MacroJackFade> jacks_;
    int from_ = 0, to_ = 0, drawn_ = 0;
    int fromWidth_ = 0, toWidth_ = 0, drawnWidth_ = 0;
    bool wide_ = false, tall_ = true; ///< this glide draws the width; it eases the height (else it follows)
};

} // namespace synth
