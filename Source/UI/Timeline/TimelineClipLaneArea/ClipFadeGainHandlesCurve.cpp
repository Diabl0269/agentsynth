// ClipFadeGainHandlesCurve.cpp
//
// The fade curve dots: where each sits (it slides along its fade to the pointer), the drag that bends the curve through
// the pointer, its readout, its keys and the double-click that straightens it. The shape itself is synth::fadeCurveGain
// (Timeline/FadeCurve.h), the one the audio engine plays.

#include "ClipFadeGainHandlesGlideState.h"

#include "Timeline/FadeCurve.h"
#include "UI/Layout/FadeVisibility.h"
#include <cmath>

namespace synth::ui {

ClipFadeGainHandles::Values ClipFadeGainHandles::Values::of(const synth::Clip& clip) noexcept {
    return {clip.fadeInBeats, clip.fadeOutBeats, clip.gainDb, clip.fadeInCurve, clip.fadeOutCurve};
}

double ClipFadeGainHandles::clampCurve(double curve) {
    return synth::clampFadeCurve(std::round(curve / kCurveStep) * kCurveStep);
}

juce::Point<int> ClipFadeGainHandles::curveDotCentre(juce::Rectangle<int> body, double silentX, double fullX,
                                                     double curve, double t) {
    const double y = (double)body.getBottom() - synth::fadeCurveGain(t, curve) * (double)body.getHeight();
    return {(int)std::lround(silentX + t * (fullX - silentX)), (int)std::lround(y)};
}

double ClipFadeGainHandles::restingDotT(juce::Rectangle<int> body, double curve, int minCentreY) {
    constexpr double kStep = 0.01;
    double t = 0.5; // towards the silent end, where the slope is lower
    while (t > kStep && curveDotCentre(body, 0.0, 1.0, curve, t).y < minCentreY)
        t -= kStep;
    return t;
}

double ClipFadeGainHandles::curveThrough(double t, double gain) {
    constexpr double kEdge = 1.0e-4; // a log of 0 or 1 has no answer
    const double exponent =
        std::log(juce::jlimit(kEdge, 1.0 - kEdge, gain)) / std::log(juce::jlimit(kEdge, 1.0 - kEdge, t));
    return clampCurve(-std::log(exponent) / std::log(4.0));
}

std::optional<double> ClipFadeGainHandles::dotTAt(const synth::Clip& clip, juce::Rectangle<int> rect,
                                                  juce::Point<int> pos, bool fadeIn) const {
    const auto body = rect.reduced(1);
    const auto values = valuesFor(clip);
    const double width =
        std::min((fadeIn ? values.fadeInBeats : values.fadeOutBeats) * host_.pixelsPerBeat(), (double)body.getWidth());
    if (!(width > 0.0) || !rect.contains(pos))
        return {};
    const double along = fadeIn ? (double)(pos.x - body.getX()) : (double)(body.getRight() - pos.x);
    if (along < 0.0 || along > width)
        return {};
    return juce::jlimit(kDotMinT, kDotMaxT, along / width);
}

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsAt(const synth::Clip& clip, juce::Rectangle<int> rect,
                                                        juce::Point<int> pos) const {
    return placed(clip, rect, dotTAt(clip, rect, pos, true), dotTAt(clip, rect, pos, false));
}

ClipFadeGainHandles::Rects ClipFadeGainHandles::rectsFor(const synth::Clip& clip, juce::Rectangle<int> rect) const {
    return placed(clip, rect, drawnDotT(clip, rect, true), drawnDotT(clip, rect, false));
}

namespace {
std::int64_t dotKey(synth::ClipId id, bool fadeIn) { return id.value * 2 + (fadeIn ? 0 : 1); }
} // namespace

double ClipFadeGainHandles::drawnDotT(const synth::Clip& clip, juce::Rectangle<int> rect, bool fadeIn) const {
    const auto resting = [&] {
        const auto values = valuesFor(clip);
        return restingDotT(rect.reduced(1), fadeIn ? values.fadeInCurve : values.fadeOutCurve,
                           rect.getY() + host_.handleTop() + size_ / 2);
    };
    if (active_ == (fadeIn ? Handle::CurveIn : Handle::CurveOut) && clip.id == clip_)
        return dragT_;
    if (hover_ == nullptr)
        return resting();
    const auto key = dotKey(clip.id, fadeIn);
    const auto found = hover_->dots.find(key);
    // A dot at rest is worked out afresh: an edit or a key may have moved the curve since the last sync.
    if (found == hover_->dots.end() ||
        (found->second.mode == HoverState::DotMode::resting && hover_->dotTween.offsetFor(key).x == 0.0f))
        return resting();
    return (double)hover_->dotTween.drawnAt(key, {(float)found->second.t, 0.0f}).x;
}

// Where each shown dot belongs now. It tracks a pointer on its fade at once; a change between tracking, dragging and
// resting eases, so it never jumps back when the pointer leaves.
void ClipFadeGainHandles::syncDots() {
    auto& state = *hover_;
    auto ids = shownClips();
    for (const auto& [id, amounts] : state.resting)
        ids.push_back(synth::ClipId{id});
    for (const auto id : ids) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        const auto rect = host_.clipRect(id);
        const auto values = valuesFor(*clip);
        for (const bool fadeIn : {true, false}) {
            const auto key = dotKey(id, fadeIn);
            const bool held = active_ == (fadeIn ? Handle::CurveIn : Handle::CurveOut) && id == clip_;
            const auto tracked = state.pointer ? dotTAt(*clip, rect, *state.pointer, fadeIn) : std::optional<double>();
            HoverState::Dot now;
            now.mode = held ? HoverState::DotMode::held
                            : (tracked ? HoverState::DotMode::tracking : HoverState::DotMode::resting);
            now.t =
                held ? dragT_
                     : tracked.value_or(restingDotT(rect.reduced(1), fadeIn ? values.fadeInCurve : values.fadeOutCurve,
                                                    rect.getY() + host_.handleTop() + size_ / 2));
            const auto [found, added] = state.dots.try_emplace(key, now);
            if (added || (found->second.t == now.t && found->second.mode == now.mode))
                continue;
            const juce::Point<float> was{(float)found->second.t, 0.0f}, to{(float)now.t, 0.0f};
            const bool ease = found->second.mode != now.mode || state.dotTween.offsetFor(key).x != 0.0f;
            if (ease)
                state.dotTween.retarget(key, state.dotTween.drawnAt(key, was), to, false, FadeVisibility::kFadeOutMs);
            found->second = now;
            host_.surface().repaint(host_.drawnClipRect(id).expanded(1));
        }
    }
}

// The pointer takes hold of the curve where it is: that point is what the drag moves, so a press never bends it.
void ClipFadeGainHandles::beginCurveDrag(const synth::Clip& clip, juce::Point<int> pos) {
    const bool fadeIn = active_ == Handle::CurveIn;
    const auto rect = host_.clipRect(clip.id);
    pressT_ = dotTAt(clip, rect, pos, fadeIn).value_or(0.5);
    pressGain_ = synth::fadeCurveGain(pressT_, fadeIn ? clip.fadeInCurve : clip.fadeOutCurve);
    dragT_ = pressT_;
}

// Bends the fade so the point taken hold of follows the pointer, both ways (Shift counts a tenth, as every drag).
void ClipFadeGainHandles::dragCurve(const synth::Clip& clip) {
    const bool fadeIn = active_ == Handle::CurveIn;
    const auto body = host_.clipRect(clip.id).reduced(1);
    const double width =
        std::min((fadeIn ? start_.fadeInBeats : start_.fadeOutBeats) * host_.pixelsPerBeat(), (double)body.getWidth());
    preview_ = start_;
    if (!(width > 0.0) || body.getHeight() <= 0)
        return;
    dragT_ = juce::jlimit(kDotMinT, kDotMaxT, pressT_ + (fadeIn ? effectiveXPx_ : -effectiveXPx_) / width);
    if (effectiveXPx_ == 0.0 && effectivePx_ == 0.0)
        return;
    (fadeIn ? preview_.fadeInCurve : preview_.fadeOutCurve) =
        curveThrough(dragT_, pressGain_ - effectivePx_ / (double)body.getHeight());
}

juce::String ClipFadeGainHandles::curveText(double curve) {
    const int percent = (int)std::lround(curve * 100.0);
    if (percent == 0)
        return "Straight";
    return "Curve " + juce::String(percent > 0 ? "+" : "") + juce::String(percent) + "%";
}

// Shift+Alt+Up / Down bend the fade in, Ctrl+Alt+Up / Down the fade out (Ctrl+Alt+Shift off the Mac, like its length
// keys): up bows the slope up. True with `v` bent when `key` is one of them.
bool ClipFadeGainHandles::handleCurveKey(const juce::KeyPress& key, const synth::Clip&, Values& v) const {
    const auto is = [&](const char* action, int code, int mods) {
        return host_.keyMatches(key, action, juce::KeyPress(code, juce::ModifierKeys(mods), 0));
    };
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    constexpr int kCtrlAlt = kFadeOutKeyMods; // the fade out's chord on this platform
    if (is("timelineClipFadeInCurveUp", juce::KeyPress::upKey, kShiftAlt))
        v.fadeInCurve = clampCurve(v.fadeInCurve + kKeyCurveStep);
    else if (is("timelineClipFadeInCurveDown", juce::KeyPress::downKey, kShiftAlt))
        v.fadeInCurve = clampCurve(v.fadeInCurve - kKeyCurveStep);
    else if (is("timelineClipFadeOutCurveUp", juce::KeyPress::upKey, kCtrlAlt))
        v.fadeOutCurve = clampCurve(v.fadeOutCurve + kKeyCurveStep);
    else if (is("timelineClipFadeOutCurveDown", juce::KeyPress::downKey, kCtrlAlt))
        v.fadeOutCurve = clampCurve(v.fadeOutCurve - kKeyCurveStep);
    else
        return false;
    return true;
}

// JUCE sends the second press of a double-click before this, so that press has begun a drag of the dot; it is
// cancelled first, or its release would commit the old curve over the reset.
bool ClipFadeGainHandles::doubleClick(const juce::MouseEvent& e) {
    if (host_.doc() == nullptr)
        return false;
    for (const auto id : shownClips()) {
        const auto* clip = clipWithHandles(id);
        if (clip == nullptr)
            continue;
        const auto handle = handleAt(rectsAt(*clip, host_.clipRect(id), e.getPosition()), e.getPosition());
        if (!isCurve(handle))
            continue;
        if (isDragging())
            cancel();
        if (host_.editRefused(id))
            return true;
        auto v = Values::of(*clip);
        (handle == Handle::CurveIn ? v.fadeInCurve : v.fadeOutCurve) = 0.0;
        commit(id, v);
        host_.surface().repaint();
        return true;
    }
    return false;
}

} // namespace synth::ui
