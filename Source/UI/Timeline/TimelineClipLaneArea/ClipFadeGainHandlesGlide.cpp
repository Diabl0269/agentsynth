// ClipFadeGainHandlesGlide.cpp
//
// The undo and redo glide of a clip's fades, fade curves and gain: every audio clip's stored values are read at each
// sync, and a change that a restore made eases from the values drawn at that moment to the new ones (KeyedLevelsTween,
// the shared 160 ms easeOutCubic; Reduce Motion, Animations Off and a hidden surface land it at once). A preset shape
// chosen from a fade's menu eases the same way. Any other change lands at once. The tween runs only while it has
// something to ease, so nothing repaints between edits.

#include "AppUndoManager.h"
#include "ClipFadeGainHandlesGlideState.h"
#include "ClipRowView.h"

namespace synth::ui {

namespace {
TweenLevels toTween(const ClipFadeGainHandles::Values& v) {
    return {(float)v.fadeInBeats, (float)v.fadeOutBeats, (float)v.gainDb, (float)v.fadeInCurve, (float)v.fadeOutCurve};
}
} // namespace

void ClipFadeGainHandles::syncGlide() {
    if (glide_ == nullptr)
        glide_ = std::make_unique<GlideState>(host_.surface());
    auto& state = *glide_;
    auto* undo = host_.undoManager();
    if (undo != state.undo) {
        state.undo = undo;
        state.watch = RestoreWatch(undo != nullptr ? undo->getRestoreSerial() : 0);
    }
    const bool restored = undo != nullptr && state.watch.take(undo->isRestoring(), undo->getRestoreSerial());

    std::map<std::int64_t, Values> now;
    if (const auto* doc = host_.doc(); doc != nullptr)
        for (const auto& row : everyClipRowOf(*doc)) // a take lane's clips too
            for (const auto& clip : *row.clips)
                if (!clip.assetRef.isEmpty())
                    now[clip.id.value] = Values::of(clip);
    for (const auto& [id, values] : now) {
        const auto was = state.seen.find(id);
        if (was == state.seen.end() || was->second == values)
            continue;
        const bool eased = restored || id == easeClip_.value;
        if (id == easeClip_.value)
            easeClip_ = {};
        if (eased)
            state.tween.retarget(id, state.tween.drawnAt(id, toTween(was->second)), toTween(values));
        else
            state.tween.erase(id);
    }
    for (const auto& [id, values] : state.seen)
        if (now.find(id) == now.end())
            state.tween.erase(id);
    state.seen = std::move(now);
}

bool ClipFadeGainHandles::isGliding() const noexcept { return glide_ != nullptr && glide_->tween.isAnimating(); }

void ClipFadeGainHandles::forceGlideForTest(bool on) {
    if (glide_ == nullptr)
        glide_ = std::make_unique<GlideState>(host_.surface());
    glide_->tween.forceAnimateForTest(on);
}

void ClipFadeGainHandles::stepGlideForTest(double ms) {
    if (glide_ != nullptr)
        glide_->tween.stepForTest(ms);
}

ClipFadeGainHandles::Values ClipFadeGainHandles::valuesFor(const synth::Clip& clip) const {
    if (active_ != Handle::None && clip.id == clip_)
        return preview_;
    const Values stored = Values::of(clip);
    if (glide_ == nullptr || !glide_->tween.isAnimating())
        return stored;
    const auto drawn = glide_->tween.drawnAt(clip.id.value, toTween(stored));
    return {(double)drawn.fadeIn, (double)drawn.fadeOut, (double)drawn.gainDb, (double)drawn.fadeInCurve,
            (double)drawn.fadeOutCurve};
}

} // namespace synth::ui
