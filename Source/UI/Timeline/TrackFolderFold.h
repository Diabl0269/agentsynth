#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <cstdint>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

// TrackFolderFold (docs/timeline/track-folders.md#motion): how open each folder is while it collapses or expands. 1 is
// open (its members show at full height), 0 is collapsed (they have no height at all); in between the member rows
// shrink or grow together and the header column and the clip lanes follow, so the rows below slide instead of
// jumping. One 200 ms ease-out tween drives every folder that changed in the same edit, retargeting from the CURRENT
// openness so a second click mid-fold reverses from where the rows are. Under Reduce Motion, with Animations Off, or
// while the owner is not on screen the change lands at once. Frames run only while a fold is in flight.
namespace synth::ui {

/** What a folder item of a track row's menu or key asks the panel for. */
enum class FolderAction { Group, Ungroup, ToggleCollapsed };

// A track row's menu items for folders (the id space of TimelineTrackHeaderComponent's k*MenuId constants).
constexpr int kGroupTracksMenuId = 2009;
constexpr int kUngroupFolderMenuId = 2010;
constexpr int kToggleFolderMenuId = 2011;

class TrackFolderFold {
public:
    static constexpr double kFoldMs = 200.0;

    explicit TrackFolderFold(juce::Component& owner)
        : owner_(owner)
        , updater_(&owner) {}

    /** Called on every frame of a running fold (and on a landing), so the owner lays the rows out again. */
    std::function<void()> onFrame;
    /** Called once when a fold has landed (every folder at its target). */
    std::function<void()> onSettled;

    /** How open `folder` is, 0..1; a folder this has not seen is open. */
    float openness(synth::TrackId folder) const {
        const auto it = openness_.find(folder.value);
        return it == openness_.end() ? 1.0f : it->second;
    }

    /** True while `folder` is collapsed and has finished folding: its members have no rows. */
    bool isFoldedAway(synth::TrackId folder) const {
        const auto it = targets_.find(folder.value);
        return it != targets_.end() && it->second <= 0.0f && openness(folder) <= 0.0f;
    }

    /** Sets where each folder should end up (collapsed = 0, open = 1) and starts the tween for the ones that moved.
     *  A folder missing from `targets` is forgotten. `animate` false lands every change at once (a first layout).
     *  Returns true when the set of rows that fold changed without a frame to say so (a folder that appears already
     *  collapsed, or one that goes), so the owner lays out. */
    bool retarget(const std::map<std::int64_t, bool>& collapsedByFolder, bool animate) {
        std::map<std::int64_t, float> next;
        bool moved = false;
        bool changedAtOnce = false;
        for (const auto& [id, collapsed] : collapsedByFolder) {
            const float target = collapsed ? 0.0f : 1.0f;
            next[id] = target;
            const auto known = openness_.find(id);
            if (known == openness_.end()) {
                openness_[id] = target; // a folder that has just been made starts at rest
                changedAtOnce = changedAtOnce || target != 1.0f;
            } else
                moved = moved || known->second != target;
        }
        for (auto it = openness_.begin(); it != openness_.end();) {
            const bool kept = next.count(it->first) > 0;
            changedAtOnce = changedAtOnce || !kept;
            it = kept ? std::next(it) : openness_.erase(it);
        }
        targets_ = std::move(next);
        if (!moved)
            return changedAtOnce;
        if (!animate || !canAnimate()) {
            land();
            return false;
        }
        from_ = openness_;
        driver_.start(updater_, kFoldMs, easeOutCubic, [this](float t) { frame(t); }, [this] { land(); });
        return false;
    }

    bool isFolding() const noexcept { return driver_.isRunning(); }

    /** Test seam: lands a fold in flight (no VBlank frames reach an off-screen component). */
    void landForTest() { land(); }
    /** Test seam: shows the rows `t` (0..1) of the way through the fold. */
    void stepForTest(float t) { frame(t); }

private:
    bool canAnimate() const { return FadeVisibility::canAnimateIn(&owner_) && !prefersReducedMotion(); }

    void frame(float t) {
        for (auto& [id, value] : openness_) {
            const auto from = from_.find(id);
            const float start = from == from_.end() ? value : from->second;
            value = start + (targets_[id] - start) * t;
        }
        if (onFrame)
            onFrame();
    }

    void land() {
        driver_.stop(updater_);
        for (auto& [id, value] : openness_)
            value = targets_[id];
        if (onFrame)
            onFrame();
        if (onSettled)
            onSettled();
    }

    juce::Component& owner_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    std::map<std::int64_t, float> openness_;
    std::map<std::int64_t, float> targets_;
    std::map<std::int64_t, float> from_;
};

} // namespace synth::ui
