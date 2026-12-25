#include "AudioClipEditorViewport.h"

#include "Transport/TransportService.h"
#include "UI/Timeline/ScrollPolicy.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kZoomWheelSensitivity = 2.0; // the lanes' and the roll's wheel and scroll pace
constexpr double kScrollPixelsPerWheelUnit = 200.0;
} // namespace

AudioClipEditorViewport::AudioClipEditorViewport(juce::Component& owner, TimelineViewState& view, Host host)
    : view_(view)
    , host_(std::move(host))
    , fit_(owner,
           {[this]() -> TimelineViewState& { return view_; }, [this] { return (double)host_.fitWidthPx(); },
            [this](ViewFitKind kind) { return spanFor(kind); }, [this](double beat) { refreshLimits(beat); },
            [this] { host_.changed(); },
            [this](const juce::String& text) {
                if (say)
                    say(text);
            },
            [this](const BeatSpan& span) -> std::optional<TimelineViewState::View> { return fittedView(span); }}) {}

// What a fit of `kind` brings into view; none for "previous zoom", which is a view, not a span.
std::optional<BeatSpan> AudioClipEditorViewport::spanFor(ViewFitKind kind) const {
    if (kind == ViewFitKind::Song)
        return host_.span();
    if (kind == ViewFitKind::Selection)
        return host_.selection();
    auto* transport = host_.transport();
    if (kind != ViewFitKind::Loop || transport == nullptr)
        return std::nullopt;
    const auto s = transport->getPositionSnapshot();
    return BeatSpan{s.loopStartPpq, s.loopEndPpq};
}

// The span across the fit width, its start on the view's left edge: the framing the editor opens with.
TimelineViewState::View AudioClipEditorViewport::fittedView(const BeatSpan& span) const {
    const double length = span.second - span.first;
    const double width = std::max(1, host_.fitWidthPx());
    return {length > 0.0 ? width / length : view_.pixelsPerBeat, std::max(0.0, span.first)};
}

// Zoom in as far as the lanes do; zoom out as far as the lanes do, or further when the whole span needs it.
void AudioClipEditorViewport::refreshLimits(double beat) {
    const auto span = host_.span();
    const double fitted = span.second > span.first ? fittedView(span).pixelsPerBeat : view_.pixelsPerBeat;
    synth::ConstantTempoMap tempo;
    if (auto* transport = host_.transport()) {
        const auto snap = transport->getPositionSnapshot();
        if (snap.sampleRate > 0.0)
            tempo = {transport->getTempoMap().bpmAtBeat(beat), snap.sampleRate};
    }
    view_.minPixelsPerBeat = std::min(TimelineViewState::kMinPixelsPerBeat, fitted);
    view_.maxPixelsPerBeat = std::max(timelineMaxPixelsPerBeat(tempo, beat), fitted);
}

// The view cannot leave the audio: zoomed in it stays within the span, zoomed out the whole span stays on screen.
void AudioClipEditorViewport::clampScroll() noexcept {
    const auto span = host_.span();
    const double end = span.second - (double)host_.fitWidthPx() / view_.pixelsPerBeat;
    const double low = std::max(0.0, std::min(span.first, end));
    view_.firstVisibleBeat = std::clamp(view_.firstVisibleBeat, low, std::max({low, span.first, end}));
}

void AudioClipEditorViewport::open() {
    fit_.stop();
    fit_.forgetPrevious();
    followSuspended_ = false;
    fitted_ = true;
    const auto span = host_.span();
    refreshLimits(span.first);
    view_.setView(fittedView(span));
    host_.changed();
}

void AudioClipEditorViewport::resized() {
    const auto span = host_.span();
    if (!(span.second > span.first))
        return;
    const auto before = view_.view();
    fit_.stop();
    refreshLimits(span.first);
    if (fitted_)
        view_.setView(fittedView(span));
    else
        clampScroll();
    if (!(view_.view() == before))
        host_.changed();
}

void AudioClipEditorViewport::byHand() {
    fitted_ = false;
    auto* transport = host_.transport();
    if (transport != nullptr && transport->getPositionSnapshot().playing)
        followSuspended_ = true; // until play starts again or follow is switched back on
}

void AudioClipEditorViewport::zoomAroundX(double factor, double x) {
    if (!std::isfinite(factor) || factor <= 0.0)
        return;
    fit_.stop();
    const double local = x - (double)host_.leftPx();
    refreshLimits(view_.xToBeat(local));
    view_.zoomAroundX(factor, local);
    clampScroll();
    fitted_ = false;
    host_.changed();
}

void AudioClipEditorViewport::zoomStep(double factor) {
    if (!std::isfinite(factor) || factor <= 0.0)
        return;
    const double half = 0.5 * (double)host_.fitWidthPx();
    refreshLimits(view_.xToBeat(half));
    const auto now = view_.view();
    // Presses in a row compound: each zooms from where the last one is heading.
    view_.setView(fit_.targetView());
    view_.zoomAroundX(factor, half);
    clampScroll();
    const auto target = view_.view();
    view_.setView(now);
    fitted_ = false;
    fit_.glideTo(target);
}

void AudioClipEditorViewport::scrollPixels(double px) {
    fit_.stop();
    const double before = view_.firstVisibleBeat;
    view_.scrollBeats(px / view_.pixelsPerBeat);
    clampScroll();
    if (view_.firstVisibleBeat == before)
        return;
    byHand();
    host_.changed();
}

// Cmd+wheel zooms about the pointer; any other wheel or swipe scrolls the audio (there is nothing to scroll up and
// down). A mouse-wheel notch eases; a trackpad is paced once per display frame (WheelScrollRouter).
void AudioClipEditorViewport::wheel(juce::Component& surface, const juce::MouseEvent& e,
                                    const juce::MouseWheelDetails& wheel) {
    if (e.mods.isCommandDown()) {
        wheel_.settle();
        if (e.mods.isShiftDown())
            return; // one row: no vertical zoom here
        const bool zoomIn = wheelGestureIsUpward(wheel) != zoomScrollInverted_;
        const double magnitude = std::abs(dominantWheelDelta(wheel)) * kZoomWheelSensitivity;
        zoomAroundX(std::exp(zoomIn ? magnitude : -magnitude), e.position.x);
        return;
    }
    const float delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
    const double amount = (double)scrollAmount(delta, scrollInverted_) * kScrollPixelsPerWheelUnit;
    if (amount == 0.0)
        return;
    const auto read = [this](int) { return view_.firstVisibleBeat * view_.pixelsPerBeat; };
    const auto scroll = [this](int, double px) { scrollPixels(px); };
    const bool eased = !wheel.isSmooth && !wheel.isInertial;
    if (!wheel_.route(surface, 0, amount, eased, read, scroll))
        scrollPixels(amount);
}

void AudioClipEditorViewport::magnify(const juce::MouseEvent& e, float scaleFactor) {
    if (std::isfinite(scaleFactor) && scaleFactor > 0.0f)
        zoomAroundX((double)scaleFactor, e.position.x);
}

bool AudioClipEditorViewport::handleKey(const juce::KeyPress& key, const ShortcutManager* shortcuts) {
    const auto kind = viewfit::kindForKey(shortcuts, key);
    if (!kind)
        return false;
    fitTo(*kind);
    return true;
}

void AudioClipEditorViewport::fitTo(ViewFitKind kind) {
    const auto span = spanFor(kind);
    const bool target = kind == ViewFitKind::Previous ? fit_.previousView().has_value()
                                                      : span.has_value() && span->second > span->first;
    if (target) {
        if (kind != ViewFitKind::Song)
            byHand();
        fitted_ = kind == ViewFitKind::Song;
        if (fitted_)
            followSuspended_ = false;
    }
    fit_.run(kind); // says why when there is nothing to fit
}

void AudioClipEditorViewport::setFollow(bool enabled, FollowMode mode, int pointPercent) noexcept {
    if (enabled && !follow_)
        followSuspended_ = false;
    follow_ = enabled;
    followMode_ = mode;
    followPointPercent_ = clampFollowPointPercent(pointPercent);
}

void AudioClipEditorViewport::playheadMoved(double beat) {
    auto* transport = host_.transport();
    const bool playing = transport != nullptr && transport->getPositionSnapshot().playing;
    if (playing && !wasPlaying_)
        followSuspended_ = false;
    wasPlaying_ = playing;
    const auto span = host_.span();
    if (!playing || !follow_ || followSuspended_ || fit_.isGliding() || beat < span.first || beat > span.second)
        return;
    const double visible = (double)host_.fitWidthPx() / view_.pixelsPerBeat;
    if (visible >= (span.second - span.first) * (1.0 - 1.0e-6))
        return; // all of it is on screen already
    const double origin = followViewOrigin(followMode_, followPointPercent_, beat, view_.firstVisibleBeat, visible);
    const double before = view_.firstVisibleBeat;
    view_.firstVisibleBeat = origin;
    clampScroll();
    if (std::abs(view_.firstVisibleBeat - before) * view_.pixelsPerBeat < 0.5) {
        view_.firstVisibleBeat = before;
        return;
    }
    host_.changed();
}

} // namespace synth::ui
