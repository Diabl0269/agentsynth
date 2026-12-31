// ClipLoudMark.h -- which parts of an audio clip play above full scale, and the mark that says so: the wave's tips warm
// to red there and the clip's own edge turns a thin, dim red above and below them. The level is the one that plays:
// the clip's gain times its fades, crossfades included (docs/timeline/clips.md, "Louder than full scale").
#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "WaveformLevel.h"
#include <juce_graphics/juce_graphics.h>
#include <utility>
#include <vector>

namespace synth::ui {

// The level a clip plays at, by how far along it (0 = its left edge, 1 = its right).
struct ClipLevelAlong {
    double gain = 1.0;
    double fadeIn = 0.0, fadeOut = 0.0; // shares of the clip; above 1 for a fade longer than the clip
    double curveIn = 0.0, curveOut = 0.0;

    // Of a clip as drawn, whose gain and fades are the ones that play (ClipFadeGainHandles::asPlayed).
    static ClipLevelAlong of(const synth::Clip& clip);
    double at(double share) const;
};

inline constexpr float kLoudEdgeAlpha = 0.6f;    // the edge at its strongest: dimmer than the clip's own colours
inline constexpr float kLoudEdgeFullDb = 1.0f;   // it grows in over the first dB above full scale
inline constexpr int kLoudEdgeSolidPx = 3;       // how far a hot column lights the edge fully to each side
inline constexpr int kLoudEdgeFeatherPx = 5;     // and over how many more it dies away
inline constexpr float kLoudEdgeMaxWidth = 1.5f; // thinner than a selected clip's outline
// How many columns past the painted ones can still light one of them.
inline constexpr int kLoudEdgeReach = kLoudEdgeSolidPx + kLoudEdgeFeatherPx;

// How strongly each column lights the edge, 0..1. `columns` are the (min, max) of the pixel columns from
// `firstColumn` of `width`. Hot columns close together light one stretch.
std::vector<float> loudEdgeStrengths(const std::vector<std::pair<float, float>>& columns, int firstColumn, int width,
                                     const ClipLevelAlong& level);

// The part of `bounds` a wave drawn through `drawn` reaches only above full scale, between columns `x0` and `x1`: the
// bands above and below the height full scale is drawn at, which a fade pushes out of the clip.
juce::Path overLevelArea(juce::Rectangle<int> bounds, int x0, int x1, const WaveformLevel& drawn,
                         const ClipLevelAlong& level);

// The same for a clip too narrow for columns, drawn as one bar as tall as its loudest peak: the end of the bar the
// loudest part that plays reaches above full scale, empty when none does.
juce::Path overLevelBarArea(juce::Rectangle<int> bounds, const std::vector<std::pair<float, float>>& columns,
                            const WaveformLevel& drawn, const ClipLevelAlong& level);

// The wave's tint above full scale: `ink` at the clip's edge, fading into the wave towards full scale.
juce::ColourGradient overLevelTint(juce::Rectangle<int> bounds, juce::Colour ink, const WaveformLevel& drawn);

// Recolours the top and bottom of a clip's outline (`body`, its corners and line width) along `strengths`, whose first
// is the column at `x`.
void paintLoudEdge(juce::Graphics& g, juce::Rectangle<float> body, float corner, float lineWidth, int x,
                   const std::vector<float>& strengths, juce::Colour ink);

} // namespace synth::ui
