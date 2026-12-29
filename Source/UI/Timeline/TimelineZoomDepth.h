#pragma once

#include "Transport/TempoMap.h"
#include "UI/Timeline/TransportReadout.h"
#include <cstdint>
#include <functional>
#include <juce_graphics/juce_graphics.h>
#include <vector>

// How deep the timeline zooms, and what that depth needs: a zoom ceiling defined in samples, ruler and grid ticks
// finer than a beat, and the rule that keeps painted geometry near the visible span.
namespace synth::ui {

/** The timeline's zoom-in ceiling: this many pixels per audio sample, so single samples can be told apart. */
inline constexpr double kTimelineMaxPixelsPerSample = 8.0;

/** The ceiling in pixels per beat where the tempo is what it is at `atBeat`; never below the shared default. */
double timelineMaxPixelsPerBeat(const synth::TempoMap& tempo, double atBeat) noexcept;

/** What the ticks between beats count: ticks of a beat (960 each, as in BAR.BEAT.TICKS), or milliseconds of the song.
 */
enum class FineUnit { Ticks, Milliseconds };

/** The step of the ticks drawn between beats; `step` 0 means none (not zoomed past the default ceiling). */
struct FineTickPlan {
    double step = 0.0; // one step, in `unit`
    FineUnit unit = FineUnit::Ticks;
};

/** The finest round step whose ticks are far enough apart for a label each: musical in Bars and Both, clock time in
 *  Time. Zooming never changes the unit; past one tick the ticks only spread out. */
FineTickPlan fineTickPlanFor(TimeDisplayMode mode, double pixelsPerBeat, double bpm) noexcept;

struct FineTick {
    double beat = 0.0;   // where the tick is
    double amount = 0.0; // in the plan's unit: past the bar or beat line before it, or from the song's start for time
    bool onLine = false; // it lands on a bar or beat line, which is drawn already
};

/** A bar or beat line as the ruler draws it: beats count from the bar's own start, which is not a whole beat after a
 *  bar of 7/8. */
struct RulerLine {
    double beat = 0.0;
    double next = 1.0; // the line after it
    std::int64_t bar = 0;
    int beatInBar = 0;
};
RulerLine rulerLineAtOrBefore(const synth::TempoMapData& map, double beatsPerBar, double beat);

/** Every fine tick in [startBeat, endBeat], each beat with its own plan so a millisecond stays wide enough on both
 *  sides of a tempo change and along a ramp. The ruler and the lane grid both draw these. */
void forEachFineTick(const synth::TempoMapData& map, TimeDisplayMode mode, double pixelsPerBeat, double beatsPerBar,
                     double startBeat, double endBeat,
                     const std::function<void(const FineTick&, const FineTickPlan&)>& fn);

/** "+120", the ticks past the line before it; the clock time ("00:01.050", finer when the step is) for a time tick. */
juce::String fineTickLabel(const FineTick& tick, const FineTickPlan& plan);

/** One label of the ruler finer than a beat, in ruler pixels. */
struct FineRulerLabel {
    juce::String text;
    float x = 0.0f;
    float width = 0.0f; // the room kept for the text, from its character count
    float alpha = 1.0f;
    bool header = false; // the pinned "2.3 \u00b7 ticks" position; the ruler draws no number under it
    bool clock = false;  // a clock time
};

/** The labels of a ruler whose left edge is at `leftBeat`, headers first; empty when not zoomed past the default
 *  ceiling. `occupied` are the x spans the labels must stay out of (the tempo flags). No two labels overlap. In Both
 *  the pinned position carries its clock time, `clockAmount` of it while that fades. */
std::vector<FineRulerLabel> layoutFineRulerLabels(const synth::TempoMapData& map, TimeDisplayMode mode,
                                                  double pixelsPerBeat, double beatsPerBar, double leftBeat,
                                                  double widthPx, const std::vector<juce::Range<float>>& occupied = {},
                                                  float clockAmount = 1.0f);

/** How much of the fine labels shows at this zoom: 0 at the default ceiling, 1 a little past it. */
float fineLabelZoomAmount(double pixelsPerBeat) noexcept;

/** How far past the painted area a shape keeps its own edge, so a rounded corner never shows at the cut. */
inline constexpr int kPaintOverhangPx = 32;

/** `rect` cut to the painted area (plus the overhang) horizontally. Draw shapes and paths through this: at full zoom a
 *  clip can be millions of pixels wide, past what a float holds exactly or the rasteriser can take. */
juce::Rectangle<int> paintableRect(juce::Rectangle<int> rect, juce::Rectangle<int> paintArea) noexcept;

} // namespace synth::ui
