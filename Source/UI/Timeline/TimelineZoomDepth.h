#pragma once

#include "Transport/TempoMap.h"
#include <cstdint>
#include <juce_graphics/juce_graphics.h>
#include <vector>

// How deep the timeline zooms, and what that depth needs: a zoom ceiling defined in samples, ruler and grid ticks
// finer than a beat, and the rule that keeps painted geometry near the visible span.
namespace synth::ui {

/** The timeline's zoom-in ceiling: this many pixels per audio sample, so single samples can be told apart. */
inline constexpr double kTimelineMaxPixelsPerSample = 8.0;

/** The ceiling in pixels per beat where the tempo is what it is at `atBeat`; never below the shared default. */
double timelineMaxPixelsPerBeat(const synth::TempoMap& tempo, double atBeat) noexcept;

/** The step of the ticks drawn between beats; `stepBeats` 0 means none (not zoomed past the default ceiling). */
struct FineTickPlan {
    double stepBeats = 0.0;
    double stepAmount = 0.0; // one step, in the unit the labels count
    bool inSamples = false;  // labels count samples, else milliseconds
};

/** A 1-2-5 step (milliseconds, then samples) whose ticks are far enough apart for a label each. */
FineTickPlan fineTickPlanFor(double pixelsPerBeat, double bpm, double sampleRate) noexcept;

struct FineTick {
    double beat = 0.0;          // where the tick is
    std::int64_t wholeBeat = 0; // the beat it counts from
    int step = 0;               // steps past that beat, 1 or more
};

/** Every tick of `plan` in [startBeat, endBeat]; whole beats are left to the beat lines. */
std::vector<FineTick> fineTicksIn(const FineTickPlan& plan, double startBeat, double endBeat);

/** "2.3 +100 ms" or "2.3 +64 smp": the bar.beat it counts from, so one label says where the view is. */
juce::String fineTickLabel(const FineTick& tick, const FineTickPlan& plan, double beatsPerBar,
                           const synth::TempoMapData* meter = nullptr);

/** How far past the painted area a shape keeps its own edge, so a rounded corner never shows at the cut. */
inline constexpr int kPaintOverhangPx = 32;

/** `rect` cut to the painted area (plus the overhang) horizontally. Draw shapes and paths through this: at full zoom a
 *  clip can be millions of pixels wide, past what a float holds exactly or the rasteriser can take. */
juce::Rectangle<int> paintableRect(juce::Rectangle<int> rect, juce::Rectangle<int> paintArea) noexcept;

} // namespace synth::ui
