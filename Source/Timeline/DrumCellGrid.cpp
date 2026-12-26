// DrumCellGrid: the cells of a drum clip (see DrumCellGrid.h). Cells of one length are computed, never listed, so a
// clip inside one time signature gets exactly n * step.

#include "Timeline/DrumCellGrid.h"

#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {

constexpr double kEpsilon = 1.0e-6;

// Whether the bar length changes strictly inside the clip. A change on either end leaves the clip in one signature.
bool barLengthChangesInside(const TempoMapData& meter, double clipStart, double clipLength) noexcept {
    if (!meter.hasMeterChanges())
        return false;
    for (int i = 1; i < meter.segmentCount(); ++i) {
        const auto& segment = meter.segment(i);
        if (segment.startBeat > clipStart + kEpsilon && segment.startBeat < clipStart + clipLength - kEpsilon &&
            segment.beatsPerBar() != meter.segment(i - 1).beatsPerBar())
            return true;
    }
    return false;
}

} // namespace

// The lines are those of TimelineViewState::onBarGrid: every bar's start plus whole steps, stopped by the next bar.
// The tolerance keeps a step that divides the bar (1/16T in 4/4) from leaving a sliver of a cell at its end.
DrumCellGrid::DrumCellGrid(double clipStart, double clipLength, double step, const TempoMapData* meter)
    : clipLength_(clipLength)
    , step_(step) {
    if (meter == nullptr || !(step > 0.0) || !barLengthChangesInside(*meter, clipStart, clipLength))
        return;
    forEachBar(meter, 4.0, clipStart, clipStart + clipLength, [&](std::int64_t, double barStart, double barLength) {
        const double bar = barStart - clipStart;
        if (bar + barLength <= kEpsilon || bar >= clipLength - kEpsilon)
            return;
        bars_.push_back({bar, barLength});
        for (int i = 0; i * step < barLength - kEpsilon; ++i) {
            const double start = bar + i * step;
            const double end = bar + std::min(barLength, (i + 1) * step);
            if (end <= kEpsilon || start >= clipLength - kEpsilon)
                continue;
            const bool onLine = start > -kEpsilon;
            const double from = std::max(0.0, start);
            cells_.push_back({from, end - from, i, onLine});
        }
    });
}

int DrumCellGrid::count() const noexcept {
    if (!(step_ > 0.0))
        return 0;
    if (!cells_.empty())
        return static_cast<int>(cells_.size());
    return std::max(1, static_cast<int>(std::ceil(clipLength_ / step_ - kEpsilon)));
}

double DrumCellGrid::start(int cell) const noexcept {
    if (cells_.empty() || cell < 0)
        return cell * step_;
    const int listed = static_cast<int>(cells_.size());
    if (cell < listed)
        return cells_[static_cast<std::size_t>(cell)].start;
    return cells_.back().start + cells_.back().length + (cell - listed) * step_;
}

double DrumCellGrid::length(int cell) const noexcept {
    return cell >= 0 && cell < static_cast<int>(cells_.size()) ? cells_[static_cast<std::size_t>(cell)].length : step_;
}

double DrumCellGrid::shortestLength() const noexcept {
    double shortest = step_;
    for (const auto& cell : cells_)
        shortest = std::min(shortest, cell.length);
    return shortest;
}

int DrumCellGrid::cellOf(double beat) const noexcept {
    if (!(step_ > 0.0))
        return 0;
    if (cells_.empty() || beat < -kEpsilon * step_)
        return static_cast<int>(std::floor(beat / step_ + kEpsilon));
    const int listed = static_cast<int>(cells_.size());
    const double past = beat - start(listed);
    if (past >= -kEpsilon * step_)
        return listed + static_cast<int>(std::floor(past / step_ + kEpsilon));
    const auto after = std::upper_bound(cells_.begin(), cells_.end(), beat + kEpsilon * step_,
                                        [](double value, const Cell& cell) { return value < cell.start; });
    return std::max(0, static_cast<int>(after - cells_.begin()) - 1);
}

double DrumCellGrid::positionOf(double beat) const noexcept {
    if (!(step_ > 0.0))
        return 0.0;
    if (cells_.empty())
        return beat / step_;
    const int cell = cellOf(beat);
    return cell + (beat - start(cell)) / length(cell);
}

double DrumCellGrid::beatAt(double position) const noexcept {
    if (cells_.empty())
        return position * step_;
    const int cell = static_cast<int>(std::floor(position + kEpsilon));
    return start(cell) + (position - cell) * length(cell);
}

std::optional<double> DrumCellGrid::moved(double beat, int cells) const noexcept {
    if (cells_.empty()) {
        const double to = beat + cells * step_;
        return to >= 0.0 ? std::optional<double>(to) : std::nullopt;
    }
    if (cells == 0)
        return beat;
    const int from = cellOf(beat);
    const double offset = beat - start(from);
    if (from + cells < 0 || offset >= length(from + cells) - kEpsilon * step_)
        return std::nullopt;
    return start(from + cells) + offset;
}

double DrumCellGrid::repeatSource(double beat, int patternCells) const noexcept {
    const int cell = cellOf(beat);
    if (patternCells <= 0 || cell < patternCells)
        return beat;
    return start(cell % patternCells) + std::max(0.0, beat - start(cell));
}

bool DrumCellGrid::isCellStart(double beat) const noexcept {
    if (!(step_ > 0.0))
        return false;
    if (cells_.empty()) {
        const double index = beat / step_;
        return std::abs(index - std::round(index)) <= kEpsilon;
    }
    const int cell = cellOf(beat);
    const bool onLine = cell < 0 || cell >= static_cast<int>(cells_.size()) || cells_[(std::size_t)cell].onLine;
    return onLine && std::abs(beat - start(cell)) <= kEpsilon * step_;
}

bool DrumCellGrid::isOffBeat(double beat) const noexcept {
    if (!isCellStart(beat))
        return false;
    const int cell = cellOf(beat);
    const bool listed = cell >= 0 && cell < static_cast<int>(cells_.size());
    return ((listed ? cells_[(std::size_t)cell].indexInBar : cell) & 1) != 0;
}

int DrumCellGrid::barOf(double beat) const noexcept {
    int bar = 0;
    while (bar + 1 < static_cast<int>(bars_.size()) && beat >= bars_[(std::size_t)bar + 1].start - kEpsilon)
        ++bar;
    return bar;
}

int DrumCellGrid::barLineCell(int cell, int direction) const noexcept {
    const int last = count();
    for (int i = cell + direction; i > 0 && i < last; i += direction)
        if (cells_.empty() || cells_[(std::size_t)i].indexInBar == 0)
            return i;
    return direction > 0 ? last : 0;
}

bool DrumCellGrid::sameCells(const DrumCellGrid& other) const noexcept {
    if (std::abs(step_ - other.step_) >= 1.0e-12 || cells_.empty() != other.cells_.empty())
        return false;
    const auto shared = std::min(cells_.size(), other.cells_.size());
    return std::equal(cells_.begin(), cells_.begin() + static_cast<std::ptrdiff_t>(shared), other.cells_.begin(),
                      [](const Cell& a, const Cell& b) {
                          return std::abs(a.start - b.start) < kEpsilon && std::abs(a.length - b.length) < kEpsilon &&
                                 a.indexInBar == b.indexInBar;
                      });
}

} // namespace synth
