// DrumMachineComponent: the marks on a cell that say what its hit does beyond its loudness (chance, repeat, flam,
// condition, and where a swung or nudged hit really plays). docs/timeline/drum-machine.md#grid-marks.

#include "DrumMachineComponent.h"
#include "Timeline/GrooveMath.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kMarkAlpha = 0.8f;
constexpr float kFlamTickHeight = 6.0f;
constexpr float kPlayTickInset = 3.0f;
constexpr float kMarkFontHeight = 8.0f;
constexpr float kDotSize = 3.0f;
constexpr float kConditionTextWidth = 26.0f;
} // namespace

int DrumMachineComponent::getStackedHitCount(int row, int step) const {
    const int pitch = getLanePitch(row);
    const auto it = pitch < 0 ? cells_.end() : cells_.find(drumgrid::cellKey(pitch, step));
    return it != cells_.end() && it->second.ids.size() > 1 ? static_cast<int>(it->second.ids.size()) : 0;
}

DrumCellMarks DrumMachineComponent::getCellMarks(int row, int step) const {
    const int pitch = getLanePitch(row);
    const int source = ghostSourceStep(row, step);
    const int from = source >= 0 ? source : step;
    if (pitch < 0 || cells_.count(drumgrid::cellKey(pitch, from)) == 0)
        return {};
    auto hits = shownHits(pitch, from);
    if (source >= 0)
        drumgrid::dropHitsPast(hits, cellGrid().length(step) / cellGrid().step());
    if (hits.empty())
        return {};
    return marksOf(pitch, step, hits);
}

// The marks of a cell. Its settings are its first note's; every note of it that plays off its start gets its own tick.
DrumCellMarks DrumMachineComponent::marksOf(int pitch, int step, const drumgrid::CellHits& hits) const {
    auto marks = describeCellMarks(hits, swungCells(pitch, step, hits.offset));
    if (hits.blocks.size() > 1) {
        marks.playTicks.clear();
        for (const auto& block : hits.blocks)
            if (const double moved = swungCells(pitch, step, block.start) + block.nudged; std::abs(moved) > 1.0e-9)
                marks.playTicks.push_back(block.start + moved);
    }
    return marks;
}

// How late swing makes a hit that starts `offset` steps into cell `step`, in steps: the same maths as playback, on the
// grid the swing was written on.
double DrumMachineComponent::swungCells(int pitch, int step, double offset) const {
    const auto* c = clip();
    if (c == nullptr)
        return 0.0;
    const double stepLen = getStepBeats();
    const auto row = std::find_if(c->drumRows.begin(), c->drumRows.end(), [pitch](const synth::Clip::DrumRow& r) {
        return r.pitch == pitch && r.swing >= 0.0;
    });
    const bool own = row != c->drumRows.end();
    return synth::groove::swingDelayBeats(own ? row->swing : c->swing, cellGrid().start(step) + offset * stepLen,
                                          cellsOf(ownStepBeats(own ? row->swingStep : c->swingStep)), c->lengthBeats) /
           stepLen;
}

// Draws `marks` inside `area` (the cell, already in the hit's scaled space). Nothing on a dense grid: the cells are too
// small to hold them.
void DrumMachineComponent::paintCellMarks(juce::Graphics& g, juce::Rectangle<float> area, const DrumCellMarks& marks,
                                          float alpha, const CellPaint& cell, float inset) {
    if (cell.dense || !marks.any())
        return;
    // Marks follow a hit that stands in from the ring; whether a condition fits as text is judged on the whole cell.
    const float cellWidth = area.getWidth();
    area = area.reduced(inset);
    const auto ink = juce::Colours::white.withMultipliedAlpha(kMarkAlpha * alpha);
    g.setColour(ink);
    if (marks.flam)
        g.fillRect(juce::Rectangle<float>(area.getX() + 1.5f, area.getCentreY() - kFlamTickHeight * 0.5f, 2.0f,
                                          kFlamTickHeight));
    for (const double tick : marks.playTicks) {
        const float x = juce::jlimit(area.getX(), area.getRight() - 2.0f,
                                     area.getX() + static_cast<float>(tick / cell.shownShare) * area.getWidth() - 1.0f);
        g.setColour(juce::Colours::white.withMultipliedAlpha(0.45f * alpha));
        g.fillRect(juce::Rectangle<float>(x, area.getY() + kPlayTickInset, 2.0f,
                                          std::max(1.0f, area.getHeight() - 2.0f * kPlayTickInset)));
    }
    g.setColour(ink);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), kMarkFontHeight, juce::Font::plain));
    const auto corner = area.reduced(2.0f, 1.0f).removeFromBottom(kMarkFontHeight + 1.0f);
    if (marks.dimmed)
        g.drawText("%", corner, juce::Justification::bottomLeft, false);
    if (marks.condition.isEmpty())
        return;
    if (cellWidth >= kConditionTextWidth)
        g.drawText(marks.condition, corner, juce::Justification::bottomRight, false);
    else
        g.fillEllipse(area.getRight() - kDotSize - 2.0f, area.getBottom() - kDotSize - 2.0f, kDotSize, kDotSize);
}

} // namespace synth::ui
