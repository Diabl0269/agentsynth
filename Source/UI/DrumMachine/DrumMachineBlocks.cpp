// DrumMachineComponent: the blocks a cell's hits are drawn as, and their glides. A block slides to its place when the
// step changes, and eases to its loudness after an undo or redo (a live edit of the loudness lands at once). Both take
// 160 ms on the shared keyed tweens, fade under Reduce Motion and land plain with Animations Off.
// docs/timeline/drum-machine.md#blocks.

#include "DrumCellBorder.h"
#include "DrumHitBlocks.h"
#include "DrumMachineComponent.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <limits>

namespace synth::ui {

namespace {
constexpr double kDenseStepPx = 3.0;
constexpr float kAccentTickHeight = 2.0f;
constexpr float kMinBlockContrast = 3.0f;
constexpr std::int64_t kGridFadeKey = std::numeric_limits<std::int64_t>::min(); // no note has it

juce::Point<float> restingHit(int velocity) {
    return {static_cast<float>(velocity), drumgrid::isAccent(velocity) ? 1.0f : 0.0f};
}
} // namespace

// The corner radius of a cell; a dense grid (a step under a few pixels wide) has square ones.
float DrumMachineComponent::cellRadius(double stepBeats) const {
    return stepBeats * view_.pixelsPerBeat < kDenseStepPx ? 0.0f
                                                          : synth::theme::themeOf(*this).metrics.cornerRadiusSmall;
}

std::vector<drumblocks::Block> DrumMachineComponent::restingBlocks(drumgrid::CellKey key,
                                                                   const drumgrid::CellHits& hits,
                                                                   const synth::DrumCellGrid& cells) const {
    const auto* c = clip();
    const int row = rowOfPitch(static_cast<int>(key / 1000000));
    const int step = static_cast<int>(key % 1000000);
    const double start = cells.start(step);
    if (c == nullptr || row < 0 || cells.step() <= 0.0 || start >= c->lengthBeats)
        return {};
    const double shown = std::min(cells.length(step), c->lengthBeats - start);
    const auto area = cellRectForSpan(row, start, shown).toFloat();
    return drumblocks::layOut(hits, area.getX(), area.getWidth(), cellRadius(cells.step()), shown / cells.step(),
                              barCutsIn(step, cells));
}

//==============================================================================
// Called by rebuildCells with the cells as they were. A note keeps its block, wherever the new cells put it: the block
// slides there from where it is drawn now. Its loudness eases only after an undo or redo. A note that joins a cell
// whose other hits stay rises from nothing; a cell of new notes grows in as a whole instead (hit motion).
void DrumMachineComponent::glideBlocks(const CellIndex& previous, const synth::DrumCellGrid& previousCells) {
    struct Was {
        drumgrid::CellKey cell = 0;
        synth::NoteId id;
        int velocity = 0;
        juce::Rectangle<float> shape;
    };
    std::unordered_map<std::int64_t, Was> before;
    for (const auto& [key, hits] : previous)
        for (const auto& block : restingBlocks(key, hits, previousCells))
            before[block.id.value] = {key, block.id, block.velocity, block.shape};

    const auto region = gridRegion().toFloat();
    const auto onScreen = [&](juce::Rectangle<float> shape) {
        return shape.getRight() >= region.getX() && shape.getX() <= region.getRight();
    };
    for (const auto& [key, hits] : cells_) {
        const auto blocks = restingBlocks(key, hits, shownCells_);
        const auto old = gridChanged_ ? previous.end() : previous.find(key);
        // Restoring a linked clip can give its notes new ids: the same count of notes in the same cell are the same
        // hits.
        const bool sameCount = old != previous.end() && old->second.blocks.size() == blocks.size();
        std::vector<const Was*> was(blocks.size(), nullptr);
        for (size_t i = 0; i < blocks.size(); ++i) {
            auto found = before.find(blocks[i].id.value);
            if (found == before.end() && sameCount)
                found = before.find(old->second.blocks[i].id.value);
            if (found != before.end() && (gridChanged_ || found->second.cell == key))
                was[i] = &found->second;
        }
        const bool joins = std::any_of(was.begin(), was.end(), [](const Was* w) { return w != nullptr; });
        for (size_t i = 0; i < blocks.size(); ++i) {
            const auto& block = blocks[i];
            const auto id = block.id.value;
            if (was[i] == nullptr) {
                if (joins)
                    velocityTween_.retarget(id, {}, restingHit(block.velocity), true);
                continue;
            }
            const auto oldId = was[i]->id.value;
            if (was[i]->shape != block.shape) {
                const auto from = drumblocks::moved(was[i]->shape, blockTween_.offsetFor(oldId));
                if (onScreen(from) || onScreen(block.shape))
                    blockTween_.retarget(id, from, block.shape, true);
                else
                    blockTween_.erase(id);
            }
            if (was[i]->velocity == block.velocity)
                continue; // an unchanged one keeps any glide it is in
            if (glideRestore_)
                velocityTween_.retarget(id, velocityTween_.drawnAt(oldId, restingHit(was[i]->velocity)),
                                        restingHit(block.velocity), true);
            else
                velocityTween_.erase(id);
        }
    }
    const auto kept = drumgrid::noteIds(cells_);
    for (const auto& [id, was] : before)
        if (kept.count(id) == 0) {
            velocityTween_.erase(id);
            blockTween_.erase(id);
        }
}

// The empty cells under the blocks change with the step too: the old ones stay while the new ones fade in over them.
void DrumMachineComponent::startGridFade(const CellIndex& previous, const synth::DrumCellGrid& previousCells) {
    focusStepIn_.reset(); // the step numbers in its keys now mean other cells
    fadingCells_ = previousCells;
    fadingHits_.clear();
    for (const auto& [key, hits] : previous)
        fadingHits_.insert(key);
    if (previousCells.step() > 0.0)
        blockTween_.retarget(kGridFadeKey, {1.0f, 0.0f, 0.0f, 0.0f}, {}, true);
}

// How far the cells of the new grid have faded in: 1 at rest.
float DrumMachineComponent::gridFade() const {
    return blockTween_.alphaFor(kGridFadeKey) * (1.0f - blockTween_.offsetFor(kGridFadeKey).getX());
}

// A live drag of a hit shows its value at once, whatever glide an undo left running on it.
void DrumMachineComponent::forgetVelocityGlides(drumgrid::CellKey key) {
    if (const auto found = cells_.find(key); found != cells_.end())
        for (const auto id : found->second.ids)
            velocityTween_.erase(id.value);
}

// What a hit is drawn from: x its velocity (the block's height), y how strongly the accent tick shows (0 or 1 at rest).
juce::Point<float> DrumMachineComponent::drawnHit(synth::NoteId id, int velocity) const {
    auto drawn = velocityTween_.drawnAt(id.value, restingHit(velocity));
    drawn.y = juce::jlimit(0.0f, 1.0f, drawn.y);
    return drawn;
}

// The strongest accent tick the cell shows.
float DrumMachineComponent::accentTick(const drumgrid::CellHits& hits) const {
    float strongest = 0.0f;
    for (const auto& block : hits.blocks)
        strongest = std::max(strongest, drawnHit(block.id, block.velocity).y);
    return strongest;
}

//==============================================================================
// Draws the blocks and their accent ticks, and returns their outline for the flash. `alpha` is the hit's own;
// `fillAlpha` dims the fill alone. `scaled` is the hit's grow-in or shrink-out.
juce::Path DrumMachineComponent::paintCellBlocks(juce::Graphics& g, const CellPaint& cell,
                                                 const juce::AffineTransform& scaled, float alpha, float fillAlpha) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto colour = drawnRowColour(cell.pitch);
    // A pale row colour on a light theme: a block among several gets a darker edge, so each reads against the cell.
    const auto behind = colors.bg1.overlaidWith(colors.surface);
    const bool edged = !cell.dense && colourContrast(behind.overlaidWith(colour), behind) < kMinBlockContrast;
    const auto edge = readableOn(colour, behind, kMinBlockContrast);
    // Under the changed outline the fill pulls in so its soft edge hides beneath the outline's stroke.
    // A focused hit stands further in still, clear of the ring.
    const float inset = std::max(drumcell::changeFillInset(changedAmount(cell.key)),
                                 drumcell::focusInset(cell.area, focusStepIn_.amount(cell.key)));
    const auto area = cell.area.reduced(inset);
    const float bottom = area.getBottom();
    juce::Path all;
    for (const auto& block :
         drumblocks::layOut(cell.hits, area.getX(), area.getWidth(), std::max(0.0f, cell.radius - inset),
                            cell.shownShare, barCutsIn(cell.step, cellGrid()))) {
        const auto shape = drumblocks::moved(block.shape, blockTween_.offsetFor(block.id.value));
        if (shape.getWidth() <= 0.0f)
            continue;
        const auto drawn = drawnHit(block.id, block.velocity);
        const float shown = alpha * velocityTween_.alphaFor(block.id.value) * blockTween_.alphaFor(block.id.value);
        const float top = bottom - drumblocks::heightOf(area.getHeight() * drawn.x / 127.0f, drawn.x, area.getHeight(),
                                                        shape.getHeight());
        auto path = drumblocks::outline(block, shape, top, bottom);
        path.applyTransform(scaled);
        g.setColour(colour.withMultipliedAlpha(shown * fillAlpha));
        g.fillPath(path);
        if (edged && shape.getHeight() > 0.0f) {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(path);
            g.setColour(edge.withMultipliedAlpha(shown * shape.getHeight()));
            g.strokePath(path, juce::PathStrokeType(2.0f)); // the clip keeps the inner half: one pixel
        }
        if (drawn.y > 0.0f && !cell.dense) {
            // The tick spans the block's whole width from the cell's top edge, clipped to the block's rounded shape, so
            // no lane colour shows above or beside it.
            auto body = drumblocks::outline(block, shape, area.getY(), bottom);
            body.applyTransform(scaled);
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(body);
            g.setColour(juce::Colours::white.withMultipliedAlpha(shown * drawn.y));
            g.fillRect(juce::Rectangle<float>(shape.getX(), area.getY(), shape.getWidth(), kAccentTickHeight)
                           .transformedBy(scaled));
        }
        all.addPath(path);
    }
    return all;
}

//==============================================================================
std::vector<drumblocks::Block> DrumMachineComponent::drawnBlocksForTest(int row, int step) const {
    const int pitch = getLanePitch(row);
    if (pitch < 0)
        return {};
    auto blocks = restingBlocks(drumgrid::cellKey(pitch, step), shownHits(pitch, step), cellGrid());
    for (auto& block : blocks)
        block.shape = drumblocks::moved(block.shape, blockTween_.offsetFor(block.id.value));
    return blocks;
}

float DrumMachineComponent::drawnVelocityForTest(int row, int step) const {
    float loudest = 0.0f;
    for (const auto& block : shownHits(getLanePitch(row), step).blocks)
        loudest = std::max(loudest, drawnHit(block.id, block.velocity).x);
    return loudest;
}

float DrumMachineComponent::velocityAlphaForTest(int row, int step) const {
    float alpha = 1.0f;
    for (const auto& block : shownHits(getLanePitch(row), step).blocks)
        alpha = std::min(alpha, velocityTween_.alphaFor(block.id.value));
    return alpha;
}

float DrumMachineComponent::accentTickForTest(int row, int step) const {
    return accentTick(shownHits(getLanePitch(row), step));
}

} // namespace synth::ui
