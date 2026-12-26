#pragma once

#include <algorithm>
#include <cmath>

// Pure, headless-testable beat<->pixel mapping shared by the timeline ruler and the lanes grid
// (and, later, track content). No JUCE dependency and no component lifetime: TimelinePanelComponent
// owns the single instance and hands a reference to TimelineRulerComponent (getViewState() exposes
// it), so every consumer maps beats to pixels identically and there is exactly one place
// zoom/scroll/snap state lives.
namespace synth {
class TempoMapData;
}

namespace synth::ui {

struct TimelineViewState {
    // Zoom clamp bounds (pixels per beat). 1.5 keeps a many-minute arrangement scrollable in a
    // panel-width view; 512 is the default ceiling (maxPixelsPerBeat), enough for a note grid.
    static constexpr double kMinPixelsPerBeat = 1.5;
    static constexpr double kMaxPixelsPerBeat = 512.0;

    // The song's bar lines when its time signature changes along the way; null or unchanged means every bar is the
    // `beatsPerBar` a caller passes. Non-owning (the transport's map).
    const synth::TempoMapData* meter = nullptr;
    // True when the song's time signature changes, so bar lines are not a whole number of `beatsPerBar` apart.
    bool barsVary() const noexcept;

    double pixelsPerBeat = 24.0;   // zoom; clamped to [kMinPixelsPerBeat, maxPixelsPerBeat]
    double firstVisibleBeat = 0.0; // scroll; the beat at local x == 0, always clamped >= 0
    // This instance's zoom-in ceiling. Only the timeline raises it (TimelineZoomDepth.h); the piano roll and the drum
    // machine keep the default.
    double maxPixelsPerBeat = kMaxPixelsPerBeat;
    // This instance's zoom-out floor. Only the audio clip editor lowers it, so a long recording fits its width.
    double minPixelsPerBeat = kMinPixelsPerBeat;

    double beatToX(double beat) const noexcept { return (beat - firstVisibleBeat) * pixelsPerBeat; }
    double xToBeat(double x) const noexcept { return firstVisibleBeat + x / pixelsPerBeat; }

    // Zooms by `factor` (> 1 zooms in, < 1 zooms out, 1 is a no-op) while keeping the beat
    // currently under `anchorX` fixed on screen: the anchor beat is read BEFORE pixelsPerBeat
    // changes, then firstVisibleBeat is re-derived so the (possibly clamped) new pixelsPerBeat
    // still maps anchorX back to that same beat. When the firstVisibleBeat >= 0 clamp is what
    // actually engages (deep zoom-out past beat 0 under the cursor), the anchor invariant yields
    // to the clamp by design — there is no valid firstVisibleBeat that satisfies both.
    void zoomAroundX(double factor, double anchorX) noexcept {
        const double anchorBeat = xToBeat(anchorX);
        // A tempo change can lower the ceiling under a zoom already past it: that zoom stays until zoomed out.
        const double ceiling = std::max(maxPixelsPerBeat, pixelsPerBeat);
        pixelsPerBeat = std::clamp(pixelsPerBeat * factor, minPixelsPerBeat, ceiling);
        firstVisibleBeat = std::max(0.0, anchorBeat - anchorX / pixelsPerBeat);
    }

    // The horizontal view as one value (zoom and scroll), for a fit, a glide and "back to the previous zoom".
    struct View {
        double pixelsPerBeat = 24.0;
        double firstVisibleBeat = 0.0;
        bool operator==(const View&) const = default;
    };
    View view() const noexcept { return {pixelsPerBeat, firstVisibleBeat}; }
    // Sets the view through the same clamps as every zoom and scroll (zoom within [min, ceiling], origin >= 0).
    void setView(const View& v) noexcept {
        // As zoomAroundX: a zoom already past a lowered ceiling may stay, never grow.
        pixelsPerBeat = std::clamp(v.pixelsPerBeat, minPixelsPerBeat, std::max(maxPixelsPerBeat, pixelsPerBeat));
        firstVisibleBeat = std::max(0.0, v.firstVisibleBeat);
    }
    // The view that shows [startBeat, endBeat] across `widthPx` with `marginPx` of air each side. The zoom is clamped
    // like every zoom (a span too short for the ceiling is centred at it; one too long stops at the floor), and the
    // origin never goes below beat 0.
    View viewFitting(double startBeat, double endBeat, double widthPx, double marginPx = kFitMarginPx) const noexcept {
        const double span = std::max(endBeat - startBeat, 1.0e-6);
        const double usable = std::max(widthPx - 2.0 * marginPx, 1.0);
        const double zoom = std::clamp(usable / span, minPixelsPerBeat, std::max(maxPixelsPerBeat, minPixelsPerBeat));
        const double centre = 0.5 * (startBeat + endBeat);
        const double first = centre - widthPx / (2.0 * zoom);
        if (first >= 0.0 || zoom <= minPixelsPerBeat)
            return {zoom, std::max(0.0, first)};
        // A span that starts at the very beginning cannot be given air on its left (the origin stops at beat 0): the
        // margin goes to the right edge only, so it still fills the width.
        const double fromZero = std::max(widthPx - marginPx, 1.0) / std::max(endBeat, 1.0e-6);
        return {std::clamp(fromZero, minPixelsPerBeat, std::max(maxPixelsPerBeat, minPixelsPerBeat)), 0.0};
    }
    static constexpr double kFitMarginPx = 12.0;

    // The pixel a line at `x` is drawn on. A line exactly halfway between two pixels would round either way depending
    // on float error in the origin, so a scrolling grid flickered; the nudge makes those ties always round up.
    static long long pixelOf(double x) noexcept { return std::llround(x + 1e-6); }

    void scrollBeats(double deltaBeats) noexcept { firstVisibleBeat = std::max(0.0, firstVisibleBeat + deltaBeats); }

    // ---- Vertical track geometry, shared by the header column and the lanes grid ----
    // rowHeightScale multiplies the themed row height (vertical zoom); trackScrollY is how many
    // pixels of track rows are scrolled off the top. Both live here (not on the panel) for the
    // same reason the horizontal mapping does: the headers and the lanes must read ONE value or
    // their rows drift apart.
    static constexpr double kMinRowHeightScale = 0.5;
    static constexpr double kMaxRowHeightScale = 3.0;
    double rowHeightScale = 1.0;
    double trackScrollY = 0.0; // px, always clamped >= 0

    void scaleRowHeight(double factor) noexcept {
        if (!std::isfinite(factor) || factor <= 0.0)
            return;
        rowHeightScale = std::clamp(rowHeightScale * factor, kMinRowHeightScale, kMaxRowHeightScale);
    }

    // maxScrollPx is (total rows height - visible lanes height), computed by the caller — this
    // struct deliberately knows nothing about track counts or component heights.
    void scrollTracksPx(double deltaPx, double maxScrollPx) noexcept {
        trackScrollY = std::clamp(trackScrollY + deltaPx, 0.0, std::max(0.0, maxScrollPx));
    }

    // Snap division, expressed as a NOTE VALUE (a fraction of a whole note), the way every DAW's
    // grid selector reads: "1" is a whole note (4 beats — a full 4/4 bar), "1/4" is a quarter note
    // (1 beat), "1/16" is a sixteenth (0.25 beat). A beat is always a quarter note here
    // (TransportService's own convention), so these are fixed beat counts; only Snap::Bar consults
    // the time signature.
    // The order is load-bearing: Bar..HundredTwentyEighth are declared COARSEST to FINEST, which is
    // what lets TimelinePanelComponent::cycleSnapValue step the grid with a clamped +-1 on the
    // underlying int instead of carrying a second table that could drift out of sync with this
    // list. The three finest values were appended AFTER Sixteenth rather than inserted in strict
    // note-value order for a reason that outweighs alphabetising the enum: `snap` is persisted as a
    // raw int (see TimelinePanelComponent::kTimelineSnapPropertyKey), so an existing installation's
    // saved value must keep meaning the same division after an upgrade — inserting here would shift
    // every later enumerator's int and silently reinterpret it as a different, unrelated division.
    enum class Snap : int {
        Off = 0,
        Bar,
        Whole,
        Half,
        Quarter,
        Eighth,
        Sixteenth,
        ThirtySecond,
        SixtyFourth,
        HundredTwentyEighth,
        // Triplet and dotted values, appended after every older value so a saved int keeps its meaning. Each
        // group runs Whole..HundredTwentyEighth, coarsest to finest.
        WholeTriplet,
        HalfTriplet,
        QuarterTriplet,
        EighthTriplet,
        SixteenthTriplet,
        ThirtySecondTriplet,
        SixtyFourthTriplet,
        HundredTwentyEighthTriplet,
        WholeDotted,
        HalfDotted,
        QuarterDotted,
        EighthDotted,
        SixteenthDotted,
        ThirtySecondDotted,
        SixtyFourthDotted,
        HundredTwentyEighthDotted
    };
    Snap snap = Snap::Quarter;

    enum class SnapKind { straight, triplet, dotted };
    static constexpr Snap kLastSnap = Snap::HundredTwentyEighthDotted;

    // True for a note value (Whole and finer, in any kind); false for Off and Bar.
    static constexpr bool isNoteValue(Snap value) noexcept { return (int)value >= (int)Snap::Whole; }
    static constexpr SnapKind kindOf(Snap value) noexcept {
        if ((int)value >= (int)Snap::WholeDotted)
            return SnapKind::dotted;
        return (int)value >= (int)Snap::WholeTriplet ? SnapKind::triplet : SnapKind::straight;
    }
    // The bottom number of a note value (1 for Whole ... 128); 0 for Off and Bar.
    static constexpr int denominatorOf(Snap value) noexcept {
        if (!isNoteValue(value))
            return 0;
        const int base = kindOf(value) == SnapKind::dotted    ? (int)Snap::WholeDotted
                         : kindOf(value) == SnapKind::triplet ? (int)Snap::WholeTriplet
                                                              : (int)Snap::Whole;
        return 1 << ((int)value - base);
    }
    // The note value of a kind and a bottom number (a power of two from 1 to 128); Off for any other number.
    static constexpr Snap noteValue(SnapKind kind, int denominator) noexcept {
        for (int i = 0; i < 8; ++i)
            if ((1 << i) == denominator)
                return (Snap)((kind == SnapKind::dotted    ? (int)Snap::WholeDotted
                               : kind == SnapKind::triplet ? (int)Snap::WholeTriplet
                                                           : (int)Snap::Whole) +
                              i);
        return Snap::Off;
    }
    // One step finer (direction > 0) or coarser, staying in the value's own kind and clamped at both ends. Straight
    // values include Bar as their coarsest stop; Off stays Off.
    static constexpr Snap stepWithinKind(Snap value, int direction) noexcept {
        if (value == Snap::Off || direction == 0)
            return value;
        const SnapKind kind = kindOf(value);
        const int first = kind == SnapKind::dotted    ? (int)Snap::WholeDotted
                          : kind == SnapKind::triplet ? (int)Snap::WholeTriplet
                                                      : (int)Snap::Bar;
        const int last = kind == SnapKind::dotted    ? (int)Snap::HundredTwentyEighthDotted
                         : kind == SnapKind::triplet ? (int)Snap::HundredTwentyEighthTriplet
                                                     : (int)Snap::HundredTwentyEighth;
        const int stepped = (int)value + (direction > 0 ? 1 : -1);
        return (Snap)(stepped < first ? first : (stepped > last ? last : stepped));
    }
    // True when a grid of this many beats puts lines between the beat lines: finer than a beat, or a longer step that
    // is not a whole number of beats (a dotted quarter).
    static bool linesFallOffBeats(double divisionBeats) noexcept {
        return divisionBeats > 0.0 &&
               (divisionBeats < 1.0 - 1e-9 || std::abs(divisionBeats - std::round(divisionBeats)) > 1e-9);
    }
    // A note value's length as the exact fraction num/den of a beat (a triplet is two thirds of the straight value, a
    // dotted one 3/2 of it). False for Off and Bar, whose length depends on the time signature.
    static constexpr bool exactStep(Snap value, long long& num, long long& den) noexcept {
        if (!isNoteValue(value))
            return false;
        const long long d = denominatorOf(value);
        switch (kindOf(value)) {
        case SnapKind::triplet:
            num = 8;
            den = 3 * d;
            break;
        case SnapKind::dotted:
            num = 12;
            den = 2 * d;
            break;
        default:
            num = 4;
            den = d;
            break;
        }
        return true;
    }

    // The last non-Off division that was chosen, so "cycle the grid finer/coarser" has somewhere
    // musical to land when the current value is Off — see cycleSnapValue's from-Off rule.
    // Deliberately NOT persisted: it is a within-session convenience, and a fresh launch that
    // restored Snap::Off should re-enter the cycle at the documented default rather than at
    // whatever division a session weeks ago happened to end on.
    Snap lastMusicalSnap = Snap::Quarter;

    // The one writer for `snap` that keeps lastMusicalSnap in step. Direct assignment to `snap`
    // stays legal (tests and the doc-load path set it wholesale), it just doesn't feed the cycle's
    // memory — which is exactly right for a value the user never picked.
    void setSnap(Snap value) noexcept {
        snap = value;
        if (value != Snap::Off)
            lastMusicalSnap = value;
    }

    // Master snap switch, toggled by the piano roll's Q button and the panel-wide Q key. When off,
    // divisionBeats()/snapBeat() behave exactly like Snap::Off (no grid, raw beats pass through)
    // while `snap` keeps the chosen division, so toggling back on restores it. divisionBeatsRaw()
    // ignores this switch — that is what a one-shot "quantise now" action wants.
    bool snapEnabled = true;

    // The chosen division in beats regardless of snapEnabled (0.0 only for Snap::Off). beatsPerBar
    // is only consulted for Snap::Bar (pass TransportService's tsNum * 4 / tsDen). Factored out of
    // snapBeat() so a caller that needs the raw grid size — PianoRollComponent's quantise-now
    // action, which feeds TimelineDoc::quantiseNotes a gridBeats value rather than snapping a
    // single beat — doesn't duplicate this switch.
    double divisionBeatsRaw(double beatsPerBar) const noexcept {
        long long num = 0;
        long long den = 1;
        if (exactStep(snap, num, den))
            return (double)num / (double)den;
        return snap == Snap::Bar ? beatsPerBar : 0.0;
    }

    // The EFFECTIVE snap division (0.0 when snap is off — either Snap::Off or snapEnabled false).
    // Every magnetic edit and every grid paint reads this one.
    double divisionBeats(double beatsPerBar) const noexcept {
        return snapEnabled ? divisionBeatsRaw(beatsPerBar) : 0.0;
    }

    // Nearest multiple of the snap division; beatsPerBar is only consulted for Snap::Bar (pass
    // TransportService's tsNum * 4 / tsDen). Off passes `beat` through unchanged. Ties (exactly
    // halfway between two grid lines) round up (toward +infinity) — deterministic and simple;
    // beats are never negative in practice so this is also "away from zero".
    double snapBeat(double beat, double beatsPerBar) const noexcept { return onGrid(beat, beatsPerBar, 0.5); }

    // The grid line at or before / at or after `beat` (a beat a rounding error short of a line is on it). Off passes
    // `beat` through.
    double floorToGrid(double beat, double beatsPerBar) const noexcept {
        return onGrid(beat, beatsPerBar, kLineTolerance);
    }
    double ceilToGrid(double beat, double beatsPerBar) const noexcept {
        return onGrid(beat, beatsPerBar, 1.0 - kLineTolerance);
    }

private:
    static constexpr double kLineTolerance = 1e-9;

    // floor(beat / step + offset) * step, with the step an exact fraction of a beat when it has one so a triplet
    // step (a third of a beat) never drifts.
    // onGrid under a meter change: the grid restarts at every bar line, and never steps past the next one.
    double onBarGrid(double beat, double offset) const noexcept;

    double onGrid(double beat, double beatsPerBar, double offset) const noexcept {
        if (!snapEnabled)
            return beat;
        if (barsVary() && snap != Snap::Off)
            return onBarGrid(beat, offset);
        long long num = 0;
        long long den = 1;
        if (exactStep(snap, num, den))
            return std::floor(beat * (double)den / (double)num + offset) * (double)num / (double)den;
        const double division = divisionBeats(beatsPerBar);
        if (division <= 0.0)
            return beat;
        return std::floor(beat / division + offset) * division;
    }
};

} // namespace synth::ui
