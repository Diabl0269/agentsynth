#include "TimelineViewFit.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::ui {

namespace viewfit {

namespace {
struct KindRow {
    ViewFitKind kind;
    const char* actionId;
    juce::KeyPress fallback; // the shipped default, for a panel with no manager
};

// Z zooms to the selection (Logic's and Ableton's key), Shift+Z to the whole song, Alt+Z to the loop, Alt+Shift+Z back.
const std::vector<KindRow>& rows() {
    static const std::vector<KindRow> table = {
        {ViewFitKind::Selection, "timelineZoomToSelection", juce::KeyPress('z', juce::ModifierKeys(), 0)},
        {ViewFitKind::Song, "timelineZoomToSong", juce::KeyPress('z', juce::ModifierKeys::shiftModifier, 0)},
        {ViewFitKind::Loop, "timelineZoomToLoop", juce::KeyPress('z', juce::ModifierKeys::altModifier, 0)},
        {ViewFitKind::Previous, "timelineZoomPrevious",
         juce::KeyPress('z', juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0)}};
    return table;
}
} // namespace

const char* actionIdFor(ViewFitKind kind) noexcept {
    for (const auto& row : rows())
        if (row.kind == kind)
            return row.actionId;
    return "";
}

std::optional<ViewFitKind> kindForKey(const ShortcutManager* shortcuts, const juce::KeyPress& key) {
    // The most specific chord first: a user who moves one member onto a chord of another cannot have the broader one
    // swallow it.
    for (const auto& row : rows()) {
        const auto binding = shortcuts != nullptr ? shortcuts->getBinding(row.actionId) : row.fallback;
        if (ShortcutManager::keyPressMatches(binding, key))
            return row.kind;
    }
    return std::nullopt;
}

juce::String nothingToFitMessage(ViewFitKind kind) {
    switch (kind) {
    case ViewFitKind::Song:
        return "Nothing to zoom to yet: add a clip first";
    case ViewFitKind::Selection:
        return "Select clips or a range to zoom to";
    case ViewFitKind::Loop:
        return "No loop set: drag on the ruler to set one";
    case ViewFitKind::Previous:
        return "No earlier zoom to go back to";
    }
    return {};
}

bool animates(bool showing, bool reducedMotion, bool animationsOff) noexcept {
    return showing && !reducedMotion && !animationsOff;
}

TimelineViewState::View glideFrame(const TimelineViewState::View& from, const TimelineViewState::View& to,
                                   double widthPx, double t) noexcept {
    if (t <= 0.0)
        return from;
    if (t >= 1.0)
        return to;
    const auto centre = [widthPx](const TimelineViewState::View& v) {
        return v.firstVisibleBeat + widthPx / (2.0 * v.pixelsPerBeat);
    };
    const double zoom = from.pixelsPerBeat * std::pow(to.pixelsPerBeat / from.pixelsPerBeat, t);
    const double mid = centre(from) + (centre(to) - centre(from)) * t;
    return {zoom, std::max(0.0, mid - widthPx / (2.0 * zoom))};
}

} // namespace viewfit

TimelineViewFit::TimelineViewFit(juce::Component& owner, Host host)
    : owner_(owner)
    , host_(std::move(host))
    , pump_(owner) {}

TimelineViewFit::~TimelineViewFit() { pump_.stop(); }

bool TimelineViewFit::run(ViewFitKind kind) {
    auto& state = host_.viewState();
    TimelineViewState::View target;
    if (kind == ViewFitKind::Previous) {
        if (!previous_) {
            host_.say(viewfit::nothingToFitMessage(kind));
            return true;
        }
        target = *previous_;
    } else {
        const auto span = host_.span(kind);
        if (!span || !(span->second > span->first)) {
            host_.say(viewfit::nothingToFitMessage(kind));
            return true;
        }
        host_.refreshCeiling(0.5 * (span->first + span->second));
        const auto own = host_.target ? host_.target(*span) : std::nullopt;
        target = own ? *own : state.viewFitting(span->first, span->second, host_.widthPx());
    }
    // A fit begun mid-glide goes from where the view is drawn now, and "previous" keeps that drawn view.
    stop();
    const auto now = state.view();
    const auto close = [](double a, double b) { return std::abs(a - b) <= 1.0e-6 * std::max(1.0, std::abs(a)); };
    if (close(now.pixelsPerBeat, target.pixelsPerBeat) && close(now.firstVisibleBeat, target.firstVisibleBeat))
        return true; // already there: the earlier "previous" stays
    previous_ = now;
    goTo(target);
    return true;
}

void TimelineViewFit::glideTo(const TimelineViewState::View& target) {
    stop();
    if (!(host_.viewState().view() == target))
        goTo(target);
}

TimelineViewState::View TimelineViewFit::targetView() { return gliding_ ? to_ : host_.viewState().view(); }

void TimelineViewFit::stop() {
    gliding_ = false;
    pump_.stop();
}

void TimelineViewFit::goTo(const TimelineViewState::View& target) {
    const bool animate =
        animateForTest_.value_or(viewfit::animates(owner_.isShowing(), prefersReducedMotion(), animationsOff()));
    if (!animate) {
        apply(target);
        return;
    }
    from_ = host_.viewState().view();
    to_ = target;
    lastApplied_ = from_;
    gliding_ = true;
    pump_.runElapsed(viewfit::kGlideMs, [this](double ms) { frame(ms); });
}

void TimelineViewFit::apply(const TimelineViewState::View& view) {
    host_.viewState().setView(view);
    host_.viewChanged();
}

// Anything else that moved the view since the last frame (a wheel zoom, a scroll, a drag) ends the glide: it must not
// fight the hand. The pump's last frames then run as no-ops.
void TimelineViewFit::frame(double elapsedMs) {
    if (!gliding_)
        return;
    auto& state = host_.viewState();
    if (state.view() != lastApplied_) {
        gliding_ = false;
        return;
    }
    const double t = std::clamp(elapsedMs / viewfit::kGlideMs, 0.0, 1.0);
    apply(viewfit::glideFrame(from_, to_, host_.widthPx(), (double)easeOutCubic((float)t)));
    lastApplied_ = state.view();
    if (t >= 1.0)
        gliding_ = false;
}

} // namespace synth::ui
