#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/TrackFolderAction.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

// TrackFolderFold (docs/timeline/track-folders.md#motion): how far each row is folded away and how deep it sits in its
// folders, while either changes. Openness 1 is a row at full height, 0 one inside a collapsed folder (any folder around
// it: it has no height at all); depth is how many folders hold it, which is what indents it. In between, the rows
// shrink, grow and slide sideways together and the header column and the clip lanes follow, so nothing jumps. One
// 200 ms ease-out tween drives every row that one edit changed, retargeting from the CURRENT pose so a second click
// mid-fold reverses from where the rows are. Under Reduce Motion, with Animations Off, or while the owner is not on
// screen the change lands at once. Frames run only while a pose is changing.
namespace synth::ui {

class TrackFolderFold {
public:
    static constexpr double kFoldMs = 200.0;

    struct Pose {
        float openness = 1.0f;
        float depth = 0.0f;
        bool operator==(const Pose& other) const { return openness == other.openness && depth == other.depth; }
    };

    explicit TrackFolderFold(juce::Component& owner)
        : owner_(owner)
        , updater_(&owner) {}

    /** Called on every frame of a running fold (and on a landing), so the owner lays the rows out again. */
    std::function<void()> onFrame;
    /** Called once when a fold has landed (every row at its target). */
    std::function<void()> onSettled;

    /** How a track's row stands now; a track this has not seen is open and at the top level. */
    Pose poseOf(synth::TrackId track) const {
        const auto it = poses_.find(track.value);
        return it == poses_.end() ? Pose{} : it->second;
    }
    float openness(synth::TrackId track) const { return poseOf(track).openness; }

    /** True while `track` is inside a collapsed folder and has finished folding: it has no row. */
    bool isFoldedAway(synth::TrackId track) const {
        const auto it = targets_.find(track.value);
        return it != targets_.end() && it->second.openness <= 0.0f && openness(track) <= 0.0f;
    }

    /** Sets where each track's row should end up and starts the tween for the ones that moved. A track missing from
     *  `targets` is forgotten; one not seen before starts at rest. `animate` false lands every change at once (a first
     *  layout). Returns true when a row appeared already folded away, so the owner lays out: no frame will say so. */
    bool retarget(std::map<std::int64_t, Pose> targets, bool animate) {
        if (isFolding() && targets == targets_)
            return false; // an edit that is not about folders leaves the running tween alone
        bool moved = false;
        bool appearedFolded = false;
        for (const auto& [id, target] : targets) {
            const auto known = poses_.find(id);
            if (known == poses_.end()) {
                poses_[id] = target;
                appearedFolded = appearedFolded || target.openness != 1.0f;
            } else
                moved = moved || !(known->second == target);
        }
        for (auto it = poses_.begin(); it != poses_.end();)
            it = targets.count(it->first) > 0 ? std::next(it) : poses_.erase(it);
        targets_ = std::move(targets);
        if (!moved)
            return appearedFolded;
        if (!animate || !canAnimate())
            land();
        else
            run(0.0);
        return false;
    }

    /** Starts a tween in flight over from where the rows are now, `ms` from now: another motion of the same rows (a
     *  drop settling, a row growing in) finishes first, and the two never pull at one row. */
    void holdFor(double ms) {
        if (isFolding())
            run(ms);
    }

    /** Puts `track` at `depth` now, so the next tween starts there: a dropped row goes on from where it was held. */
    void setDepth(synth::TrackId track, float depth) {
        if (const auto it = poses_.find(track.value); it != poses_.end())
            it->second.depth = depth;
        if (isFolding())
            run(0.0);
    }

    bool isFolding() const noexcept { return driver_.isRunning(); }

    /** Test seam: lands a fold in flight (no VBlank frames reach an off-screen component). */
    void landForTest() { land(); }
    /** Test seam: shows the rows `t` (0..1) of the way through the fold. */
    void stepForTest(float t) { frame(t); }

private:
    bool canAnimate() const { return FadeVisibility::canAnimateIn(&owner_) && !prefersReducedMotion(); }

    void run(double waitMs) {
        from_ = poses_;
        const double total = waitMs + kFoldMs;
        driver_.start(
            updater_, total, [](float t) { return t; },
            [this, waitMs, total](float t) {
                frame(easeOutCubic(static_cast<float>(std::clamp((t * total - waitMs) / kFoldMs, 0.0, 1.0))));
            },
            [this] { land(); });
    }

    void frame(float t) {
        for (auto& [id, pose] : poses_) {
            const auto from = from_.find(id);
            const Pose start = from == from_.end() ? pose : from->second;
            const Pose target = targets_[id];
            pose = {start.openness + (target.openness - start.openness) * t,
                    start.depth + (target.depth - start.depth) * t};
        }
        if (onFrame)
            onFrame();
    }

    void land() {
        driver_.stop(updater_);
        poses_ = targets_;
        if (onFrame)
            onFrame();
        if (onSettled)
            onSettled();
    }

    juce::Component& owner_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    std::map<std::int64_t, Pose> poses_;
    std::map<std::int64_t, Pose> targets_;
    std::map<std::int64_t, Pose> from_;
};

} // namespace synth::ui
