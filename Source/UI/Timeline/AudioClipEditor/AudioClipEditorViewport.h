#pragma once

#include "UI/Layout/ScrollTween.h"
#include "UI/Timeline/FollowPlayhead.h"
#include "UI/Timeline/TimelineViewFit.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

class ShortcutManager;

namespace synth {
class TransportService;
}

// AudioClipEditorViewport: how the audio clip editor looks at its span: fit, zoom, scroll, the zoom-to-fit keys and
// following the playhead. The view stays where it was put; only a fit, or a resize while fitted, refits it.
// docs/timeline/clips.md "Zoom and scroll". Message thread only.
namespace synth::ui {

class AudioClipEditorViewport {
public:
    struct Host {
        std::function<BeatSpan()> span;                     // everything the editor shows
        std::function<std::optional<BeatSpan>()> selection; // what "zoom to selection" fits
        std::function<int()> leftPx;                        // the x of the view's first beat
        std::function<int()> fitWidthPx;                    // the width a fit fills
        std::function<synth::TransportService*()> transport;
        std::function<void()> changed; // repaint and tell the ruler
    };

    /** `owner` supplies the vblank and must outlive this, as `view` must. */
    AudioClipEditorViewport(juce::Component& owner, TimelineViewState& view, Host host);

    /** Fits the whole span at once (on open); forgets the previous zoom. */
    void open();
    /** A new width: a fitted view refits, a zoomed one stays. */
    void resized();
    bool isFitted() const noexcept { return fitted_; }

    /** Zooms about the editor x `x` at once (wheel, pinch). */
    void zoomAroundX(double factor, double x);
    /** A zoom by key: glides, about the middle of the view. */
    void zoomStep(double factor);
    void scrollPixels(double px);
    void wheel(juce::Component& surface, const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel);
    void magnify(const juce::MouseEvent& e, float scaleFactor);
    /** A zoom to fit, from a key or the command palette. The view counts as fitted, or as moved by hand, only when
     *  the fit has something to go to; with nothing, it only says so. */
    void fitTo(ViewFitKind kind);
    /** The zoom-to-fit keys the lanes use: song = the whole span, selection = the current piece, loop, previous. */
    bool handleKey(const juce::KeyPress& key, const ShortcutManager* shortcuts);
    TimelineViewFit& fit() noexcept { return fit_; }
    std::function<void(const juce::String&)> say; // a toast: nothing to fit

    void setFollow(bool enabled, FollowMode mode, int pointPercent) noexcept;
    /** The playhead moved: follows it while playing, inside the span, unless the view was scrolled by hand since. */
    void playheadMoved(double beat);
    void setScrollInverted(bool inverted) noexcept { scrollInverted_ = inverted; }
    void setZoomScrollInverted(bool inverted) noexcept { zoomScrollInverted_ = inverted; }

private:
    TimelineViewState::View fittedView(const BeatSpan& span) const;
    std::optional<BeatSpan> spanFor(ViewFitKind kind) const;
    void refreshLimits(double beat);
    void clampScroll() noexcept;
    void byHand();

    TimelineViewState& view_;
    Host host_;
    TimelineViewFit fit_;
    WheelScrollRouter wheel_;
    bool fitted_ = true;
    bool follow_ = true;
    FollowMode followMode_ = FollowMode::Page;
    int followPointPercent_ = kDefaultFollowPointPercent;
    bool followSuspended_ = false;
    bool wasPlaying_ = false;
    bool scrollInverted_ = false;
    bool zoomScrollInverted_ = false;
};

} // namespace synth::ui
