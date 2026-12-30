#pragma once

#include <optional>
#include <vector>

namespace synth {

class TempoMapData;

/** A hit this loud is an accent: the grid marks it, and thinning drops it last. */
inline constexpr int kDrumAccentVelocity = 120;

/**
 * Where the cells of a drum clip start and how long they are, in beats from the clip's start: the one list the grid on
 * screen, the ideas and playback share. Cells are one step long. When the bar length changes inside the clip they start
 * again at every bar line, as the timeline's grid lines do, so the last cell of a bar can be shorter.
 * docs/timeline/drum-machine.md#cell-mapping.
 */
class DrumCellGrid {
public:
    struct Bar {
        double start = 0.0; ///< before 0 when the clip starts inside the bar
        double length = 0.0;
    };

    /** No clip: every query answers 0. */
    DrumCellGrid() = default;
    /** Cells of one length from the clip's start. */
    DrumCellGrid(double clipLength, double step) noexcept
        : clipLength_(clipLength)
        , step_(step) {}
    /** A null `meter`, or one with no bar-length change inside the clip, gives cells of one length. */
    DrumCellGrid(double clipStart, double clipLength, double step, const TempoMapData* meter);

    double step() const noexcept { return step_; }
    /** The cells that cover the clip; a partial last one counts. */
    int count() const noexcept;
    /** Cells at or past count() run on, one step each. */
    double start(int cell) const noexcept;
    /** The cell's length as its bar leaves it, not cut by the clip's end. */
    double length(int cell) const noexcept;
    double end(int cell) const noexcept { return start(cell) + length(cell); }
    double shortestLength() const noexcept;
    /** The cell holding `beat`; negative before the clip. */
    int cellOf(double beat) const noexcept;
    /** `beat` counted in cells (2.5 = the middle of the third), and back. */
    double positionOf(double beat) const noexcept;
    double beatAt(double position) const noexcept;

    /** `beat` moved by whole cells, keeping its place in the cell; nothing before the clip or when the cell it lands in
     *  is too short to have that place. */
    std::optional<double> moved(double beat, int cells) const noexcept;
    /** The beat that a pattern of the first `patternCells` cells, repeated along the clip, plays at `beat`. */
    double repeatSource(double beat, int patternCells) const noexcept;
    /** Whether `beat` is the start of a cell swing plays late: every second one, counted from the bar line where cells
     *  start again at bars, else from the clip's start. */
    bool isOffBeat(double beat) const noexcept;
    bool isCellStart(double beat) const noexcept;

    /** True when cells start again at every bar; bars() is empty otherwise. */
    bool restartsAtBars() const noexcept { return !bars_.empty(); }
    const std::vector<Bar>& bars() const noexcept { return bars_; }
    /** The index in bars() of the bar holding `beat`. */
    int barOf(double beat) const noexcept;
    /** The nearest cell after (`direction` > 0) or before `cell` that a bar line starts, or an end of the clip. */
    int barLineCell(int cell, int direction) const noexcept;

    /** Whether every cell both grids have is the same cell; the clip's length may differ. */
    bool sameCells(const DrumCellGrid& other) const noexcept;

private:
    struct Cell {
        double start = 0.0;
        double length = 0.0;
        int indexInBar = 0;
        bool onLine = true; ///< false when the clip starts inside this cell
    };

    double clipLength_ = 0.0;
    double step_ = 0.0;
    std::vector<Cell> cells_; ///< empty for cells of one length
    std::vector<Bar> bars_;
};

} // namespace synth
