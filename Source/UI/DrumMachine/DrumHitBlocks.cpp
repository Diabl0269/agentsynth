// The blocks a cell's hits are drawn as: where each stands, how tall it is and its outline.

#include "DrumHitBlocks.h"
#include "UI/Timeline/TimelineGridLines.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace synth::ui::drumblocks {

namespace {

// The left edge of each hit on a whole pixel, so a gap stays one crisp pixel. The last few pixels of a wide enough cell
// belong to a hit that starts just before the next cell, or it would be a sliver.
std::vector<float> leftEdges(const drumgrid::CellHits& hits, float x, float width, double shownShare) {
    const float last = x + width - (width >= 2.0f * kMinGappedPx ? kMinGappedPx : 1.0f);
    std::vector<float> lefts;
    for (const auto& block : hits.blocks) {
        const float at = std::round(x + width * static_cast<float>(block.start / shownShare));
        lefts.push_back(block.start <= drumgrid::kBeatEpsilon ? x : std::max(x, std::min(at, last)));
    }
    return lefts;
}

// Of the hits that share a left edge only the loudest shows.
bool isHidden(const drumgrid::CellHits& hits, const std::vector<float>& lefts, size_t i) {
    for (size_t j = 0; j < lefts.size(); ++j)
        if (j != i && lefts[j] == lefts[i] &&
            (hits.blocks[j].velocity > hits.blocks[i].velocity ||
             (hits.blocks[j].velocity == hits.blocks[i].velocity && j < i)))
            return true;
    return false;
}

// The bar line the hit drawn from `left` starts on, or none.
const BarCut* barStartingAt(const drumgrid::CellHits& hits, const std::vector<float>& lefts, float left,
                            const std::vector<BarCut>& bars) {
    for (size_t i = 0; i < lefts.size(); ++i)
        if (lefts[i] == left && !isHidden(hits, lefts, i))
            for (const auto& bar : bars)
                if (std::abs(hits.blocks[i].start - bar.start) < drumgrid::kBeatEpsilon)
                    return &bar;
    return nullptr;
}

// Pulls a block's edges back from a bar line it shares with a neighbour, leaving each at least kMinGappedPx wide.
void partAtBarLines(juce::Rectangle<float>& shape, const BarCut* before, const BarCut* after) {
    constexpr auto margin = static_cast<float>(kBarMarginPx);
    constexpr auto pastLine = static_cast<float>(kBarLinePx + kBarMarginPx);
    if (after != nullptr && shape.getWidth() > 0.0f)
        shape.setWidth(std::min(shape.getWidth(),
                                std::max(after->x - margin - shape.getX(), std::min(shape.getWidth(), kMinGappedPx))));
    if (before != nullptr && shape.getWidth() > 0.0f) {
        const float shift =
            juce::jlimit(0.0f, std::max(0.0f, shape.getWidth() - kMinGappedPx), before->x + pastLine - shape.getX());
        shape = {shape.getX() + shift, shape.getY(), shape.getWidth() - shift, shape.getHeight()};
    }
}

std::vector<float> cutsOf(const drumgrid::HitBlock& hit, float cellX, float stepWidth, juce::Rectangle<float> shape) {
    std::vector<float> cuts;
    const double strike = hit.repeatCells / std::max(1, hit.repeat);
    if (strike * stepWidth < kMinGappedPx)
        return cuts;
    for (int i = 1; i < hit.repeat; ++i) {
        const float at = std::round(cellX + stepWidth * static_cast<float>(hit.start + strike * i));
        if (at > shape.getRight() - 2.0f)
            break;
        if (at - shape.getX() >= 2.0f)
            cuts.push_back((at - shape.getX()) / shape.getWidth());
    }
    return cuts;
}

} // namespace

std::vector<Block> layOut(const drumgrid::CellHits& hits, float x, float width, float cellRadius, double shownShare,
                          const std::vector<BarCut>& bars) {
    std::vector<Block> blocks;
    if (hits.blocks.empty() || width <= 0.0f)
        return blocks;
    // A hit drawn in a cell that is not its own (one leaving an old grid) takes no line from outside it.
    std::vector<BarCut> inside;
    std::copy_if(bars.begin(), bars.end(), std::back_inserter(inside),
                 [x, width](const BarCut& bar) { return bar.x > x && bar.x < x + width; });
    shownShare = std::max(shownShare, 0.01);
    const auto lefts = leftEdges(hits, x, width, shownShare);
    const auto next = [&](float left) { // the next edge to the right of `left`, or the cell's end
        float found = x + width;
        for (const float other : lefts)
            if (other > left)
                found = std::min(found, other);
        return found;
    };
    for (size_t i = 0; i < hits.blocks.size(); ++i) {
        const auto& hit = hits.blocks[i];
        const float right = next(lefts[i]);
        const float room = right - lefts[i];
        const bool last = right >= x + width;
        const bool gap = !last && room >= kMinGappedPx && next(right) - right >= kMinGappedPx;
        const bool whole = last && lefts[i] <= x;
        const bool lone = hits.blocks.size() == 1 && whole && hit.repeat <= 1;
        Block block;
        block.id = hit.id;
        block.velocity = hit.velocity;
        block.shape = {lefts[i], whole ? cellRadius : std::min(cellRadius, kBlockRadius),
                       isHidden(hits, lefts, i) ? 0.0f : room - (gap ? kGapPx : 0.0f), lone ? 0.0f : 1.0f};
        // The first block of a cell keeps the cell's edge; the rest step off a bar line they start on.
        partAtBarLines(block.shape, lefts[i] > x ? barStartingAt(hits, lefts, lefts[i], inside) : nullptr,
                       last ? nullptr : barStartingAt(hits, lefts, right, inside));
        if (block.shape.getWidth() > 0.0f)
            block.cuts = cutsOf(hit, x, width / static_cast<float>(shownShare), block.shape);
        blocks.push_back(std::move(block));
    }
    return blocks;
}

// A quiet hit among others keeps a height that can be seen; a hit rising from nothing starts at none.
float heightOf(float height, float velocity, float full, float share) {
    const float least = 1.0f + (kMinHeightPx - 1.0f) * juce::jlimit(0.0f, 1.0f, share);
    return std::min(full, std::max({1.0f, least * std::min(1.0f, velocity), height}));
}

juce::Path outline(const Block& block, juce::Rectangle<float> shape, float top, float bottom) {
    juce::Path path;
    const float left = shape.getX(), right = shape.getRight();
    const float height = bottom - top;
    if (block.cuts.empty()) {
        path.addRoundedRectangle(left, top, shape.getWidth(), height, shape.getY());
        return path;
    }
    // A repeated hit is one shape with a slit before each later strike, joined at the foot.
    const float foot = bottom - height * kFootShare;
    const auto cutAt = [&](float cut) { return left + shape.getWidth() * cut; };
    const float radius =
        std::max(0.0f, std::min({shape.getY(), height * 0.5f, cutAt(block.cuts.front()) - kGapPx - left,
                                 right - cutAt(block.cuts.back())}));
    path.startNewSubPath(left, bottom - radius);
    path.lineTo(left, top + radius);
    path.quadraticTo(left, top, left + radius, top);
    for (const float cut : block.cuts) {
        path.lineTo(cutAt(cut) - kGapPx, top);
        path.lineTo(cutAt(cut) - kGapPx, foot);
        path.lineTo(cutAt(cut), foot);
        path.lineTo(cutAt(cut), top);
    }
    path.lineTo(right - radius, top);
    path.quadraticTo(right, top, right, top + radius);
    path.lineTo(right, bottom - radius);
    path.quadraticTo(right, bottom, right - radius, bottom);
    path.lineTo(left + radius, bottom);
    path.quadraticTo(left, bottom, left, bottom - radius);
    path.closeSubPath();
    return path;
}

juce::Rectangle<float> moved(juce::Rectangle<float> shape, juce::Rectangle<float> offset) {
    return {shape.getX() + offset.getX(), shape.getY() + offset.getY(), shape.getWidth() + offset.getWidth(),
            shape.getHeight() + offset.getHeight()};
}

void paintBarLines(juce::Graphics& g, const synth::theme::Theme& theme, const std::vector<float>& xs, float top,
                   float bottom) {
    g.setColour(synth::ui::gridLineColourFor(synth::ui::GridLineLevel::Bar, theme.colors.border, theme.colors.bg1));
    for (const float x : xs)
        g.fillRect(x, top, static_cast<float>(kBarLinePx), bottom - top);
}

juce::String loudnessList(const drumgrid::CellHits& hits) {
    juce::StringArray values;
    for (const auto& block : hits.blocks)
        values.add(juce::String(block.velocity));
    const auto last = values.isEmpty() ? juce::String() : values[values.size() - 1];
    values.remove(values.size() - 1);
    return values.isEmpty() ? last : values.joinIntoString(", ") + " and " + last;
}

} // namespace synth::ui::drumblocks
