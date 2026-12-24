// AudioClipEditorSelection: see the header.

#include "AudioClipEditorSelection.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/RangeWash.h"
#include "UI/Timeline/TimelineZoomDepth.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kRepaintMargin = 2; // the edge lines straddle the rectangle
constexpr int kStripFootGap = 6;  // the strip stands on the lower part of the waveform, clear of the handles on top
} // namespace

AudioClipEditorSelection::AudioClipEditorSelection(juce::Component& owner, Host host,
                                                   std::vector<AudioClipEditorStrip::Action> actions)
    : owner_(owner)
    , host_(std::move(host))
    , updater_(&owner)
    , strip_(std::move(actions)) {
    owner_.addChildComponent(strip_);
    strip_.onFocusLeft = [this] { owner_.grabKeyboardFocus(); };
}

AudioClipEditorSelection::~AudioClipEditorSelection() { driver_.stop(updater_); }

double AudioClipEditorSelection::clamped(double beat) const {
    const auto span = host_.span();
    return std::clamp(beat, span.start, std::max(span.start, span.end));
}

std::optional<AudioClipSpan> AudioClipEditorSelection::part() const {
    if (!range_.hasWidth())
        return std::nullopt;
    return AudioClipSpan{range_.getAnchorTrack(), range_.getStartBeat(), range_.getEndBeat()};
}

bool AudioClipEditorSelection::contains(double beat) const {
    const auto now = part();
    return now.has_value() && beat >= now->start && beat < now->end;
}

std::optional<double> AudioClipEditorSelection::movingEdge() const {
    return range_.hasWidth() ? std::optional<double>(range_.getExtentBeat()) : std::nullopt;
}

// A plain press lets the old selection go at once (it fades) and starts a new one there; with `extend` (Shift) the far
// end stays where it was.
void AudioClipEditorSelection::press(double beat, bool extend) {
    beforePress_ = range_;
    dragging_ = true;
    auto next = range_;
    if (extend && next.hasWidth())
        next.extendTo(next.getAnchorTrack(), clamped(beat));
    else
        next.begin(host_.span().track, clamped(beat));
    set(next);
    strip_.hide();
}

void AudioClipEditorSelection::dragTo(double beat) {
    if (!dragging_)
        return;
    auto next = range_;
    next.extendTo(next.getAnchorTrack(), clamped(beat));
    set(next);
}

void AudioClipEditorSelection::release() {
    if (!dragging_)
        return;
    dragging_ = false;
    if (!range_.hasWidth())
        range_.clear(); // a click that never dragged
    relayout();
}

bool AudioClipEditorSelection::cancelDrag() {
    if (!dragging_)
        return false;
    dragging_ = false;
    set(beforePress_);
    relayout();
    return true;
}

void AudioClipEditorSelection::extendFrom(double anchor, double extent) {
    auto next = range_;
    if (!next.hasWidth())
        next.begin(host_.span().track, clamped(anchor));
    next.extendTo(next.getAnchorTrack(), clamped(extent));
    if (!next.hasWidth())
        next.clear(); // stepped back onto its own start
    set(next);
    relayout();
}

void AudioClipEditorSelection::clear() {
    dragging_ = false;
    set({});
    relayout();
}

void AudioClipEditorSelection::reset() {
    dragging_ = false;
    range_.clear();
    beforePress_.clear();
    driver_.stop(updater_);
    leaving_.reset();
    leavingAlpha_ = 0.0f;
    strip_.hideNow();
}

// Movement inside one snap cell changes nothing and repaints nothing.
void AudioClipEditorSelection::set(const RangeSelectionModel& next) {
    const auto before = part();
    range_ = next;
    const auto after = part();
    if (before == after)
        return;
    repaintPart(before);
    repaintPart(after);
    if (before.has_value() && !after.has_value())
        fadeOut(*before);
    host_.changed();
}

void AudioClipEditorSelection::fadeOut(const AudioClipSpan& part) {
    driver_.stop(updater_);
    repaintPart(leaving_);
    leaving_ = part;
    const auto land = [this] {
        repaintPart(leaving_);
        leaving_.reset();
        leavingAlpha_ = 0.0f;
    };
    if (!FadeVisibility::canAnimateIn(&owner_)) {
        land();
        return;
    }
    leavingAlpha_ = 1.0f;
    driver_.start(
        updater_, motionMs(FadeVisibility::kFadeOutMs, FadeVisibility::kReducedMs), [](float t) { return t; },
        [this](float t) {
            leavingAlpha_ = 1.0f - t;
            repaintPart(leaving_);
        },
        land);
}

juce::Rectangle<int> AudioClipEditorSelection::rectOf(const AudioClipSpan& part) const {
    const auto body = host_.body();
    // Cut to the body before rounding: zoomed in, an edge can be millions of pixels away.
    const auto x = [&](double beat) {
        return (int)std::lround(
            std::clamp(host_.beatToX(beat), (double)body.getX() - 8.0, (double)body.getRight() + 8.0));
    };
    return juce::Rectangle<int>::leftTopRightBottom(x(part.start), body.getY(), x(part.end), body.getBottom());
}

void AudioClipEditorSelection::repaintPart(const std::optional<AudioClipSpan>& part) {
    if (part.has_value())
        owner_.repaint(rectOf(*part).expanded(kRepaintMargin, kRepaintMargin));
}

// The strip shows once the drag is over, while some of the part is on screen, over what is on screen of it.
void AudioClipEditorSelection::relayout() {
    const auto now = part();
    if (!now.has_value() || dragging_) {
        strip_.hide();
        return;
    }
    const auto body = host_.body();
    const auto shown = rectOf(*now).getIntersection(body);
    if (shown.isEmpty())
        strip_.hide();
    else
        strip_.showAt(shown, body.withTrimmedBottom(kStripFootGap));
}

void AudioClipEditorSelection::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(owner_);
    if (leaving_.has_value())
        rangewash::paint(g, paintableRect(rectOf(*leaving_), g.getClipBounds()).toFloat(), theme, leavingAlpha_);
    if (const auto now = part())
        rangewash::paint(g, paintableRect(rectOf(*now), g.getClipBounds()).toFloat(), theme);
}

void AudioClipEditorSelection::completeMotionForTest() {
    driver_.completeForTest();
    strip_.completeForTest();
}

} // namespace synth::ui
