#pragma once

#include "Transport/TempoMap.h"
#include <cstdint>
#include <juce_graphics/juce_graphics.h>
#include <vector>

// The ruler's clock times on bar and beat lines: where they go, and how many decimals each needs.
namespace synth::ui {

/** Room for one character of a bar number or a bar's clock time, estimated so layout is the same with every font. */
inline constexpr float kRulerBarCharWidth = 6.5f;

/** Decimals for a clock label `gapSeconds` from its nearest neighbour: milliseconds under a second, else none, so two
 *  neighbours never read the same. */
int clockDecimalsFor(double gapSeconds) noexcept;

/** Decimals for the clock time of `bar` when every `stride`-th bar shows one. */
int barClockDecimals(const synth::TempoMapData& map, double beatsPerBar, std::int64_t bar, std::int64_t stride);

/** The width of the clock time on `bar`'s line when the ruler shows only time. */
float barClockWidth(const synth::TempoMapData& map, double pixelsPerBeat, double beatsPerBar, std::int64_t bar);

/** One clock time in place of a bar number or a "bar.beat", in ruler pixels. */
struct ClockLabel {
    juce::String text;
    double beat = 0.0;
    float x = 0.0f;
    float width = 0.0f;
    bool bar = false; // on a bar line, in the bar numbers' size
};

/** The clock times of a ruler that shows only time, for a view whose left edge is at `leftBeat`: on every so many bars
 *  (powers of two), and on each beat once there is room. `occupied` spans keep their place. No two labels overlap or
 *  read the same. */
std::vector<ClockLabel> layoutClockLabels(const synth::TempoMapData& map, double pixelsPerBeat, double beatsPerBar,
                                          double leftBeat, double widthPx,
                                          const std::vector<juce::Range<float>>& occupied = {});

} // namespace synth::ui
