#pragma once

// MacroHullGlide.h
//
// Paint-time glide of expanded macro borders. A macro's border is a live union of its members' cards, so a
// membership change (a module dragged in or out) or a drop that releases a border held still during a drag
// would make it jump; this holds each changed border part of the way back toward where it was and lets it
// settle over one short tween. Pure state like MacroCrossingAnimator: GraphEditor owns the driver and calls
// applyTweenAt()/finish(), which is also what lets a test drive it with no VBlank.

#include "UI/Layout/ExitEnterTimeline.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <optional>

class MacroHullGlide {
public:
    using Hulls = std::map<juce::String, juce::Rectangle<int>>;

    /** Arms a glide for every macro present in both maps whose border moved; true when anything was armed. */
    bool arm(const Hulls& before, const Hulls& after);
    /** Runs the armed glide on a card timeline instead of its own tween: `span` is when the border moves (a card
     *  leaving or arriving with it), stepped with applyAtMs(). Call after arm(). */
    void followCards(const synth::ui::ExitEnterTimeline::BorderSpan& span) noexcept;
    void applyAtMs(double elapsedMs) noexcept;
    bool followsCards() const noexcept { return followsCards_; }
    /** `t` is the driver's eased 0..1 progress. */
    void applyTweenAt(float t) noexcept;
    /** Drops every glide; borders show their live bounds again. */
    void finish() noexcept;
    bool isLive() const noexcept { return !from_.empty(); }
    /** The card a border closes or opens with, as drawn now: it keeps the border around it while it is big and lets go
     *  as it dwindles, so the border lands on its final shape exactly when the card is gone (no step), and never
     *  cuts through the card before. `scale` is the card's drawn size, 0..1; `full` is its size when whole. */
    struct Ghost {
        juce::Rectangle<float> painted, full;
        float scale = 1.0f;
    };
    static constexpr float kHugsWithin = 160.0f; // the border's margin around a card it hugs, at most
    static constexpr float kLetGoBelowScale =
        0.65f; // below this size the border lets go of the card, easing off to its own shape
    /** The border to draw for `macroId` whose live bounds are `target`; with `ghost`, never inside it while it is big.
     */
    juce::Rectangle<int> apply(const juce::String& macroId, juce::Rectangle<int> target,
                               const std::optional<Ghost>& ghost = std::nullopt) const;

private:
    Hulls from_, to_;
    float progress_ = 1.0f;
    bool followsCards_ = false;
    synth::ui::ExitEnterTimeline::BorderSpan span_;
};
