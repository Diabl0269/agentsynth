#pragma once

#include "UI/Layout/ReorderDrag/ReorderFramePump.h"
#include "UI/Timeline/TimelineViewState.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <utility>

class ShortcutManager;

// TimelineViewFit.h (docs/timeline/view.md#keyboard-zoom-and-grid-commands): "zoom to fit" for the timeline's
// horizontal view -- the whole song, the selected clips (else the Range tool's span) or the loop -- and "previous
// zoom", which swaps back to the view before the last fit. The view glides there over 160 ms like the playhead's locate
// glide; under Reduce Motion, with Animations off or with the panel off screen it lands at once. The clamps stay
// TimelineViewState's: the target comes from viewFitting() and every frame goes through setView(). Owned by
// TimelinePanelComponent, which supplies the Host.
namespace synth::ui {

enum class ViewFitKind { Song, Selection, Loop, Previous };

/** A span of beats to bring into view; `end` > `start`. */
using BeatSpan = std::pair<double, double>;

namespace viewfit {

/** The rebindable action id of `kind` (timelineZoomToSong, ...Selection, ...Loop, timelineZoomPrevious). */
const char* actionIdFor(ViewFitKind kind) noexcept;
/** The kind whose key `key` is under `shortcuts` (the shipped default when null); none for any other key. */
std::optional<ViewFitKind> kindForKey(const ShortcutManager* shortcuts, const juce::KeyPress& key);
/** The toast for a fit that has nothing to fit (no clips, no selection, no loop, no earlier zoom). */
juce::String nothingToFitMessage(ViewFitKind kind);
/** Whether a fit glides: only on screen, and never under Reduce Motion or Animations off. */
bool animates(bool showing, bool reducedMotion, bool animationsOff) noexcept;
/** The view `t` (0 to 1, eased) of the way from `from` to `to` in a view `widthPx` wide: the centre beat moves
 *  linearly and the zoom geometrically, so the picture stays centred while it scales. t = 0 and 1 are exact. */
TimelineViewState::View glideFrame(const TimelineViewState::View& from, const TimelineViewState::View& to,
                                   double widthPx, double t) noexcept;

constexpr double kGlideMs = 160.0; // the playhead's locate glide

} // namespace viewfit

class TimelineViewFit {
public:
    struct Host {
        std::function<TimelineViewState&()> viewState;
        std::function<double()> widthPx;                          // the view's width
        std::function<std::optional<BeatSpan>(ViewFitKind)> span; // what to fit; none = nothing to fit
        std::function<void(double)> refreshCeiling;               // set the zoom ceiling for the tempo at a beat
        std::function<void()> viewChanged;                        // repaint, and stop following the playhead
        std::function<void(const juce::String&)> say;             // a toast
        // The view that fits a span, for a surface that does not use viewFitting()'s margins; empty: viewFitting().
        std::function<std::optional<TimelineViewState::View>(const BeatSpan&)> target = {};
    };

    /** `owner` supplies the vblank and must outlive this. */
    TimelineViewFit(juce::Component& owner, Host host);
    ~TimelineViewFit();

    /** Runs the fit, or says why there is nothing to fit. Always true: the key was answered. */
    bool run(ViewFitKind kind);

    /** Glides (or lands) at `target`, leaving "previous zoom" as it is: a zoom step by key. */
    void glideTo(const TimelineViewState::View& target);
    /** Where the view is heading: the glide's end, or the view as it stands. */
    TimelineViewState::View targetView();
    /** Ends a glide where it is drawn; the hand has taken the view. */
    void stop();
    /** Drops "previous zoom": the view is now of something else. */
    void forgetPrevious() noexcept { previous_.reset(); }

    /** The view the next "previous zoom" goes back to; none before the first fit. */
    std::optional<TimelineViewState::View> previousView() const { return previous_; }
    bool isGliding() const noexcept { return gliding_; }

    /** Test seams: force the glide on or off whatever the owner and the settings say, and step it by hand. */
    void setAnimateForTest(std::optional<bool> animate) { animateForTest_ = animate; }
    void stepForTest(double elapsedMs) { frame(elapsedMs); }

private:
    void goTo(const TimelineViewState::View& target);
    void apply(const TimelineViewState::View& view);
    void frame(double elapsedMs);

    juce::Component& owner_;
    Host host_;
    ReorderFramePump pump_;
    std::optional<TimelineViewState::View> previous_;
    std::optional<bool> animateForTest_;
    bool gliding_ = false;
    TimelineViewState::View from_, to_, lastApplied_;
};

} // namespace synth::ui
