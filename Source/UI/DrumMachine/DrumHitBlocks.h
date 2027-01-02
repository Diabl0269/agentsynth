#pragma once

#include "DrumGrid.h"
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace synth::theme {
struct Theme;
}

// How the hits of one cell are drawn, shared by the grid's cells and the Loudness lane's bars: one block per hit, from
// where it starts to where the next one does, as tall as it is loud. docs/timeline/drum-machine.md#blocks.
namespace synth::ui::drumblocks {

constexpr float kGapPx = 1.0f;
constexpr float kMinGappedPx = 3.0f; ///< narrower blocks touch
constexpr float kBlockRadius = 2.0f;
constexpr float kMinHeightPx = 3.0f;
constexpr float kFootShare = 0.3f; ///< the part of a repeated hit's height its strikes stay joined at

struct Block {
    synth::NoteId id;
    int velocity = 0;
    /** x and width in pixels; y is the corner radius and height how much this is one block among several, 0 (a lone hit
     *  that fills its cell) to 1. All four glide together when the grid changes. Zero width: hidden behind a louder hit
     *  with the same start. */
    juce::Rectangle<float> shape;
    std::vector<float> cuts; ///< where a repeat's later strikes begin, 0..1 along the block
};

constexpr int kBarLinePx = 1;   ///< a bar line, [x, x + 1) as the timeline and the piano roll draw theirs
constexpr int kBarMarginPx = 2; ///< clear on each side of a bar line, between cells and between two hits of one

/** A bar line inside a cell. */
struct BarCut {
    double start = 0.0; ///< where in the step, as HitBlock::start
    float x = 0.0f;     ///< where on screen
};

/** The blocks of `hits` in a cell of `width` px from `x`. `shownShare` is how much of its step the cell shows (less
 * than 1 for one the clip's end cuts); `bars` the bar lines inside it. */
std::vector<Block> layOut(const drumgrid::CellHits& hits, float x, float width, float cellRadius,
                          double shownShare = 1.0, const std::vector<BarCut>& bars = {});

/** A line at each of `xs` from `top` to `bottom`, in the colour of the timeline's bar lines. */
void paintBarLines(juce::Graphics& g, const synth::theme::Theme& theme, const std::vector<float>& xs, float top,
                   float bottom);

/** The height a block is drawn at in a cell `full` px tall, when its loudness alone would make it `height`. `share` is
 *  its shape's fourth value. */
float heightOf(float height, float velocity, float full, float share);

/** The outline of `block` drawn at `shape`, standing on `bottom`. */
juce::Path outline(const Block& block, juce::Rectangle<float> shape, float top, float bottom);

/** `shape` with a glide's running `offset` added, value by value. */
juce::Rectangle<float> moved(juce::Rectangle<float> shape, juce::Rectangle<float> offset);

/** "100 and 60": how loud each hit of the cell is, earliest first. */
juce::String loudnessList(const drumgrid::CellHits& hits);

} // namespace synth::ui::drumblocks
