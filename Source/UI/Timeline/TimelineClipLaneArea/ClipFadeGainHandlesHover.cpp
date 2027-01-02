// ClipFadeGainHandlesHover.cpp
//
// Which clips show their handles, and how far in each is drawn. One answer (shownClips) serves the paint, the press,
// the cursor, the tooltip, the double-click and the anchors, so a handle that can be seen can always be grabbed and one
// that cannot be seen never takes a press. The handles fade in over 160 ms and out over 110 ms with the shared tween
// (Reduce Motion, Animations Off and a hidden surface land at once); nothing repaints while no amount changes.

#include "ClipFadeGainHandlesGlideState.h"
#include "UI/Layout/FadeVisibility.h"
#include <algorithm>
#include <utility>

namespace synth::ui {

ClipFadeGainHandles::HoverState& ClipFadeGainHandles::hoverState() {
    if (hover_ == nullptr) {
        hover_ = std::make_unique<HoverState>(host_.surface());
        // The clips' own rectangles are repainted, not the whole surface: only they show the amounts.
        hover_->tween.onDirty = [this](juce::Rectangle<int>) {
            for (const auto id : hover_->moving)
                host_.surface().repaint(host_.drawnClipRect(synth::ClipId{id}).expanded(1));
            if (!hover_->tween.isAnimating())
                hover_->moving.clear(); // after the last frame's repaint
        };
        hover_->dotTween.onDirty = [this](juce::Rectangle<int>) {
            for (const auto id : shownClips())
                host_.surface().repaint(host_.drawnClipRect(id).expanded(1));
        };
    }
    return *hover_;
}

// The selected clips first, then the hovered one, then the one a drag holds: where two overlap, the selected one's
// handles answer.
std::vector<synth::ClipId> ClipFadeGainHandles::shownClips() const {
    auto ids = host_.clipsWithHandles();
    for (const auto extra : {hoveredClip(), clip_})
        if (extra.isValid() && std::find(ids.begin(), ids.end(), extra) == ids.end())
            ids.push_back(extra);
    std::erase_if(ids, [this](synth::ClipId id) { return clipWithHandles(id) == nullptr; });
    return ids;
}

void ClipFadeGainHandles::hoverAt(juce::Point<int> pos) {
    hoverState().pointer = pos;
    syncShown();
}

void ClipFadeGainHandles::clearHover() {
    hoverState().pointer.reset();
    syncShown();
}

synth::ClipId ClipFadeGainHandles::hoveredClip() const noexcept {
    return hover_ != nullptr ? hover_->hovered : synth::ClipId{};
}

// Called on every hover change and at the start of each paint: the selection has no change callback, but every change
// of it repaints, and so does a scroll, a zoom, an edit and a tool change.
void ClipFadeGainHandles::syncShown() {
    auto& state = hoverState();
    state.hovered = state.pointer.has_value() ? host_.clipUnder(*state.pointer) : synth::ClipId{};

    std::map<std::int64_t, juce::Point<float>> now;
    for (const auto id : shownClips())
        now[id.value] = {1.0f, host_.isSelected(id) ? 1.0f : 0.0f};
    for (const auto& [id, was] : state.resting) // a clip that lost its handles stays listed while it fades out
        if (now.find(id) == now.end() && clipWithHandles(synth::ClipId{id}) != nullptr &&
            (was.x > 0.0f || state.tween.offsetFor(id) != juce::Point<float>()))
            now[id] = {};
    syncDots();
    if (now == state.resting)
        return;

    const auto before = std::exchange(state.resting, now);
    for (const auto& [id, amounts] : now) {
        const auto found = before.find(id);
        const auto was = found != before.end() ? found->second : juce::Point<float>();
        if (was == amounts)
            continue;
        state.moving.insert(id);
        const bool in = amounts.x > was.x || amounts.y > was.y;
        state.tween.retarget(id, state.tween.drawnAt(id, was), amounts, false,
                             in ? FadeVisibility::kFadeInMs : FadeVisibility::kFadeOutMs);
        host_.surface().repaint(host_.drawnClipRect(synth::ClipId{id}).expanded(1));
    }
    for (const auto& [id, amounts] : before)
        if (now.find(id) == now.end())
            state.tween.erase(id);
}

float ClipFadeGainHandles::shownAmount(synth::ClipId id) const {
    if (hover_ == nullptr)
        return 0.0f;
    const auto found = hover_->resting.find(id.value);
    const auto resting = found != hover_->resting.end() ? found->second : juce::Point<float>();
    return juce::jlimit(0.0f, 1.0f, hover_->tween.drawnAt(id.value, resting).x);
}

// The same for the wide band behind a selected clip's volume line.
float ClipFadeGainHandles::bandAmount(synth::ClipId id) const {
    if (hover_ == nullptr)
        return 0.0f;
    const auto found = hover_->resting.find(id.value);
    const auto resting = found != hover_->resting.end() ? found->second : juce::Point<float>();
    return juce::jlimit(0.0f, 1.0f, hover_->tween.drawnAt(id.value, resting).y);
}

void ClipFadeGainHandles::forceHoverFadeForTest(bool on) {
    hoverState().tween.forceAnimateForTest(on);
    hoverState().dotTween.forceAnimateForTest(on);
}
void ClipFadeGainHandles::stepHoverFadeForTest(double ms) {
    hoverState().tween.stepForTest(ms);
    hoverState().dotTween.stepForTest(ms);
}

} // namespace synth::ui
