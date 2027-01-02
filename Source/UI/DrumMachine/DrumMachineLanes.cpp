// DrumMachineComponent: the lanes under the grid. A row of lane chips (Loudness, Chance, Repeat, Nudge, Condition)
// with a "for <row>" note and that drum's Density and Chance beside it; each chip grows or folds one `DrumHitLane`
// above the chips, the shown lanes stacked under the grid in chip order. Every lane edits the notes of the row picked
// by its name. A lane's gesture (a whole drag, or one key press) is ONE undo step through record().
// docs/timeline/drum-machine.md#lanes-under-the-grid.

#include "DrumMachineComponent.h"

#include "DrumLaneScroller.h"
#include "DrumPatternHost.h"
#include "UI/Layout/FadeVisibility.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

void DrumMachineComponent::setupLanes() {
    addAndMakeVisible(chips_);
    chips_.setComponentID("drumLaneChips");
    juce::StringArray names;
    for (int i = 0; i < kDrumLaneKindCount; ++i)
        names.add(drumLaneSpec(static_cast<DrumLaneKind>(i)).name);
    chips_.setLanes(names);
    chips_.onToggle = [this](int index, bool shown) { setLaneShown(static_cast<DrumLaneKind>(index), shown); };
    chips_.onLeave = [this] { grabKeyboardFocus(); };

    laneScroller_ = std::make_unique<DrumLaneScroller>();
    laneScroller_->setGutterWidth(kLabelColumnWidth);
    laneScroller_->isScrollInverted = [this] { return scrollInverted_; };
    addAndMakeVisible(*laneScroller_);

    for (int i = 0; i < kDrumLaneKindCount; ++i) {
        const auto kind = static_cast<DrumLaneKind>(i);
        auto& band = bands_[(size_t)i];
        band.lane = std::make_unique<DrumHitLane>(kind);
        laneScroller_->addLane(*band.lane, drumLaneSpec(kind).name);
        DrumHitLane::Mapping mapping;
        mapping.gutterWidth = kLabelColumnWidth;
        mapping.stepRange = [this](int step) { return stepXRange(step); };
        mapping.stepAt = [this](int x) { return stepAtX(x); };
        mapping.barCutsAt = [this](int step) { return barCutsIn(step, cellGrid()); };
        mapping.barLineXs = [this] { return barLineXs(); };
        // A bar beside a bar line gives up what the grid's cell does, so a bar and its hit stay the same width.
        mapping.barInsets = [this](int step) {
            const auto& cells = cellGrid();
            const auto range = stepXRange(step);
            return barLineInsets(range.getLength(), 2, cells.start(step), cells.length(step));
        };
        auto* lane = band.lane.get();
        mapping.glideOf = [this](synth::NoteId id) {
            return DrumHitLane::BlockGlide{blockTween_.offsetFor(id.value), blockTween_.alphaFor(id.value)};
        };
        mapping.onDragAt = [this, lane](juce::Point<int> pointer, juce::Point<int> press) {
            trackLaneDrag(*lane, pointer, press);
        };
        mapping.onDragEnd = [this] { stopEdgeScroll(); };
        band.lane->setMapping(std::move(mapping));
        band.lane->onPreviewChanged = [this] { showLanePreview(); };
        band.lane->onHitFocused = [this](int step) { ensureCellVisible({focus_.row, step}, true, false); };
        band.lane->onCommit = [this, kind](const std::vector<DrumHitLane::Hit>& changed) { commitLane(kind, changed); };
    }
    labels_.onRowPressed = [this](int pitch) {
        if (const int row = rowOfPitch(pitch); row >= 0)
            focus_.row = row;
        grabKeyboardFocus();
        repaint();
    };
    labels_.onRowClicked = [this](int pitch) { setSelectedPitch(pitch); };
}

//==============================================================================
void DrumMachineComponent::setSelectedPitch(int pitch) {
    if (pitch < 0 || pitch > 127 || pitch == selectedPitch_)
        return;
    selectedPitch_ = pitch;
    pushRowsToLabels();
    showClipAmounts();
    refreshLane();
    repaint();
    if (host_ != nullptr && host_->changed)
        host_->changed();
}

// Hands every lane the hits of the picked row (the value each lane shows is the first note's of its cell).
void DrumMachineComponent::refreshLane() {
    std::vector<std::pair<int, const drumgrid::CellHits*>> cells;
    const int length =
        getRowLength(selectedPitch_); // hits stored past the drum's end do not play, so the lanes skip them
    for (const auto& [key, cell] : cells_)
        if (static_cast<int>(key / 1000000) == selectedPitch_ && !cell.empty() &&
            (length <= 0 || static_cast<int>(key % 1000000) < length))
            cells.emplace_back(static_cast<int>(key % 1000000), &cell);
    std::sort(cells.begin(), cells.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto row = drumLaneFor(kitRows(), selectedPitch_);
    for (int i = 0; i < kDrumLaneKindCount; ++i) {
        const auto kind = static_cast<DrumLaneKind>(i);
        std::vector<DrumHitLane::Hit> hits;
        for (const auto& [step, cell] : cells)
            hits.push_back({step, drumLaneValueOf(kind, *cell), *cell});
        // Loudness follows each note; the other lanes follow a step, which is another place on another grid.
        const bool glide = glideRestore_ && (kind == DrumLaneKind::Loudness || !gridChanged_);
        bands_[(size_t)i].lane->setHits(std::move(hits), row.name, drawnRowColour(selectedPitch_), glide,
                                        !gridChanged_);
    }
    linkGridDragToLane();
    repaint(forBounds_);
}

// One lane gesture as ONE undo step: every changed cell's notes get the lane's value (Loudness: its loudest hit does,
// and the others move with it).
void DrumMachineComponent::commitLane(DrumLaneKind kind, const std::vector<DrumHitLane::Hit>& changed) {
    std::vector<std::pair<drumgrid::CellHits, int>> edits;
    for (const auto& hit : changed) {
        const auto it = cells_.find(drumgrid::cellKey(selectedPitch_, hit.step));
        if (it != cells_.end() && drumLaneValueOf(kind, it->second) != hit.value)
            edits.emplace_back(it->second, hit.value);
    }
    if (edits.empty() || clip() == nullptr)
        return;
    record([this, kind, edits](synth::ClipId) {
        for (const auto& [hits, value] : edits)
            applyDrumLaneValue(*doc_, kind, hits, value);
    });
    refreshFromDoc();
}

juce::Range<int> DrumMachineComponent::stepXRange(int step) const {
    const auto* c = clip();
    if (c == nullptr || step < 0)
        return {};
    const auto& cells = cellGrid();
    const int x0 = static_cast<int>(std::lround(beatToX(c->startBeat + cells.start(step))));
    const int x1 = static_cast<int>(std::lround(beatToX(c->startBeat + cells.end(step))));
    return {x0, std::max(x0 + 1, x1)};
}

//==============================================================================
// Each shown lane is `laneUnitHeight()` tall (`kLaneHeight`, less when the panel is short so the rows keep their room)
// times its reveal. The band under the rows is the lanes' window, then the chips row. The window is as tall as the
// lanes, up to the cap; past that they scroll inside it.
int DrumMachineComponent::laneViewportCap() const noexcept {
    if (host_ != nullptr)
        return kLaneHeight * kDrumLaneKindCount; // the card grows with its lanes, so they never scroll
    const int room = getHeight() - canvasTop() - LaneChipRow::kHeight - 2 * kBottomPad;
    return DrumLaneScroller::viewportCap(room, kMinGridHeight, kMinLaneHeight, kRowHeight);
}

int DrumMachineComponent::laneUnitHeight() const noexcept {
    float shown = 0.0f;
    for (const auto& band : bands_)
        shown += band.reveal;
    if (shown <= 0.0f)
        return kLaneHeight;
    const int fits = static_cast<int>(std::floor(static_cast<float>(laneViewportCap()) / shown));
    return juce::jlimit(kMinLaneHeight, kLaneHeight, fits);
}

int DrumMachineComponent::laneViewportHeight() const noexcept {
    int lanes = 0;
    for (int i = 0; i < kDrumLaneKindCount; ++i)
        lanes += laneHeightOf(static_cast<DrumLaneKind>(i));
    return std::min(lanes, laneViewportCap());
}

int DrumMachineComponent::laneHeightOf(DrumLaneKind kind) const noexcept {
    return static_cast<int>(std::lround(static_cast<double>(laneUnitHeight()) * bands_[(size_t)kind].reveal));
}

int DrumMachineComponent::bottomBandHeight() const noexcept {
    return LaneChipRow::kHeight + 2 * kBottomPad + laneViewportHeight() + (host_ != nullptr ? kDrumHostFieldsRow : 0);
}

int DrumMachineComponent::gridHeight() const noexcept {
    return std::max(0, getHeight() - canvasTop() - bottomBandHeight());
}

void DrumMachineComponent::layoutBottom() {
    const int chipsTop = getHeight() - LaneChipRow::kHeight - kBottomPad - (host_ != nullptr ? kDrumHostFieldsRow : 0);
    chips_.setBounds(kBottomPad, chipsTop, std::max(0, getWidth() - 2 * kBottomPad), LaneChipRow::kHeight);
    const int viewport = laneViewportHeight();
    laneScroller_->setGridHeightForState(gridHeight());
    const auto was = laneScroller_->getBounds();
    laneScroller_->setBounds(0, chipsTop - kBottomPad - viewport, getWidth(), viewport);
    if (laneScroller_->getBounds() != was)
        repaint(); // the window's edge is painted outside its bounds (paintOverChildren)
    std::vector<int> heights;
    for (int i = 0; i < kDrumLaneKindCount; ++i)
        heights.push_back(laneHeightOf(static_cast<DrumLaneKind>(i)));
    laneScroller_->setLaneHeights(heights);
    const int chipsRight =
        chips_.getNumChips() > 0 ? chips_.getX() + chips_.getChip(chips_.getNumChips() - 1)->getRight() : 0;
    // Only as wide as its chips (and a focus ring): it lies over the fields beside them, and would take their clicks.
    chips_.setBounds(chips_.getBounds().withRight(std::min(chips_.getRight(), chipsRight + 4)));
    layoutLaneFields({chipsRight + 8, chipsTop, std::max(0, getWidth() - chipsRight - 16), LaneChipRow::kHeight});
}

void DrumMachineComponent::setLaneShown(DrumLaneKind kind, bool shown) {
    chips_.setShown(static_cast<int>(kind), shown);
    for (auto& band : bands_)
        band.from = band.reveal; // a lane already moving carries on from where it is
    bands_[(size_t)kind].to = shown ? 1.0f : 0.0f;
    if (shown)
        laneScroller_->beginOpening(static_cast<int>(kind)); // scrolls into view on the frames it grows in
    startLaneMotion();
}

// The lanes grow under the grid (and fold back) over 160 ms; the rows' viewport follows each frame. They land at once
// when the grid is off screen or Animations is Off.
void DrumMachineComponent::startLaneMotion() {
    laneAnim_.stop(vblank_);
    const auto settle = [this] {
        for (auto& band : bands_)
            band.reveal = band.from = band.to;
        tellHost(host_, DrumHeightStage::landed);
        layoutBottom();
        laneScroller_->followOpening(1.0f);
        layoutRows();
        repaint();
    };
    if (!motionAllowed()) {
        settle();
        return;
    }
    tellHost(host_, DrumHeightStage::starting);
    laneAnim_.start(
        vblank_, motionMs(kLaneMotionMs, kReducedMotionMs), easeOutCubic,
        [this](float t) {
            for (auto& band : bands_)
                band.reveal = band.from + (band.to - band.from) * t;
            tellHost(host_, DrumHeightStage::moving);
            layoutBottom();
            laneScroller_->followOpening(t);
            layoutRows();
            repaint();
        },
        settle);
}

} // namespace synth::ui
