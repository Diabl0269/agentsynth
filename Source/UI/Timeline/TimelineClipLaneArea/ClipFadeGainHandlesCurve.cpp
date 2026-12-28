// ClipFadeGainHandlesCurve.cpp
//
// The fade curve dots: where each sits, its readout, its keys and the double-click that straightens it. The shape
// itself is synth::fadeCurveGain (Timeline/FadeCurve.h), the one the audio engine plays.

#include "ClipFadeGainHandles.h"

#include "Timeline/FadeCurve.h"
#include <cmath>

namespace synth::ui {

ClipFadeGainHandles::Values ClipFadeGainHandles::Values::of(const synth::Clip& clip) noexcept {
    return {clip.fadeInBeats, clip.fadeOutBeats, clip.gainDb, clip.fadeInCurve, clip.fadeOutCurve};
}

double ClipFadeGainHandles::clampCurve(double curve) {
    return synth::clampFadeCurve(std::round(curve / kCurveStep) * kCurveStep);
}

// Half way along the fade in time, at the height the curve reaches there: the dot rides the drawn slope, so dragging
// it up bows the slope up under the pointer.
juce::Point<int> ClipFadeGainHandles::curveDotCentre(juce::Rectangle<int> body, double silentX, double fullX,
                                                     double curve, int minCentreY) {
    constexpr double kStep = 0.01;
    const auto yAt = [&](double t) {
        return (int)std::lround((double)body.getBottom() - synth::fadeCurveGain(t, curve) * (double)body.getHeight());
    };
    double t = 0.5;
    while (t > kStep && yAt(t) < minCentreY) // towards the silent end, where the slope is lower
        t -= kStep;
    return {(int)std::lround(silentX + t * (fullX - silentX)), yAt(t)};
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
        const auto handle = handleAt(rectsFor(*clip, host_.clipRect(id)), e.getPosition());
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
