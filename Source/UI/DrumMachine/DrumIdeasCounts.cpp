// DrumIdeasCounts: the hit counts shown before a take is made (see DrumIdeasCounts.h).

#include "DrumIdeasCounts.h"
#include "DrumGrid.h"
#include "DrumIdeasInternal.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace synth::ui::drumideas {

namespace {

constexpr double kCountTolerance = 1.0e-6;

std::set<std::pair<int, int>> cellsOf(const std::vector<synth::MidiNote>& notes, double stepBeats) {
    std::set<std::pair<int, int>> cells;
    for (const auto& note : notes)
        cells.insert({note.pitch, static_cast<int>(std::floor(note.startBeat / stepBeats + kCountTolerance))});
    return cells;
}

bool sameHits(const std::vector<synth::MidiNote>& a, const std::vector<synth::MidiNote>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
        return x.pitch == y.pitch && x.startBeat == y.startBeat && x.velocity == y.velocity;
    });
}

} // namespace

int expectedHits(const std::vector<synth::MidiNote>& notes, const Grid& grid, double density, bool keepKickAndSnare) {
    density = std::clamp(density, 0.0, 1.0);
    double hits = 0.0;
    if (keepKickAndSnare)
        for (const auto& note : notes)
            hits += isKick(note.pitch) || isSnare(note.pitch) ? 1.0 : 0.0;
    const auto rows = detail::randomRows(density, keepKickAndSnare);
    const int total = drumgrid::stepCount(grid.lengthBeats, grid.stepBeats);
    for (int step = 0; step < total; ++step) {
        const double start = step * grid.stepBeats;
        if (start >= grid.lengthBeats - kCountTolerance)
            break;
        for (const auto& row : rows)
            hits += detail::stepChance(row, grid, start, density);
    }
    return static_cast<int>(std::lround(hits));
}

HitDiff diffHits(const std::vector<synth::MidiNote>& before, const std::vector<synth::MidiNote>& after,
                 double stepBeats) {
    const auto a = cellsOf(before, stepBeats);
    const auto b = cellsOf(after, stepBeats);
    HitDiff diff;
    for (const auto& cell : b)
        diff.added += a.count(cell) == 0 ? 1 : 0;
    for (const auto& cell : a)
        diff.gone += b.count(cell) == 0 ? 1 : 0;
    return diff;
}

void ChangeCounter::reset(const std::vector<synth::MidiNote>& notes, const Grid& grid, std::optional<Style> style) {
    if (style == style_ && grid.lengthBeats == grid_.lengthBeats && grid.beatsPerBar == grid_.beatsPerBar &&
        grid.stepBeats == grid_.stepBeats && sameHits(notes, notes_))
        return;
    notes_ = notes;
    grid_ = grid;
    style_ = style;
    level_ = 0;
    seed_ = 0;
    sum_ = 0;
}

int ChangeCounter::levelFor(double amount) noexcept {
    return std::clamp(static_cast<int>(std::floor(amount * (kLevels - 1) + 1.0e-9)), 0, kLevels - 1);
}

void ChangeCounter::advance() {
    if (notes_.empty() || level_ >= kLevels)
        return;
    const double amount = static_cast<double>(level_) / (kLevels - 1);
    const auto take = detail::varyNotes(notes_, grid_, amount, seed_ + 1, style_);
    const auto diff = diffHits(notes_, take, grid_.stepBeats);
    sum_ += diff.added + diff.gone;
    if (++seed_ < kSeeds)
        return;
    const int average = static_cast<int>(std::lround(static_cast<double>(sum_) / kSeeds));
    table_[level_] = std::max({1, average, level_ > 0 ? table_[level_ - 1] : 0});
    ++level_;
    seed_ = 0;
    sum_ = 0;
}

bool ChangeCounter::ready(double amount) const noexcept { return notes_.empty() || levelFor(amount) < level_; }

int ChangeCounter::at(double amount) const noexcept {
    return !notes_.empty() && ready(amount) ? table_[levelFor(amount)] : 0;
}

int ChangeCounter::rough(double amount) const {
    if (notes_.empty())
        return 0;
    const double level = static_cast<double>(levelFor(amount)) / (kLevels - 1);
    const auto diff = diffHits(notes_, detail::varyNotes(notes_, grid_, level, 1, style_), grid_.stepBeats);
    return std::max(1, diff.added + diff.gone);
}

} // namespace synth::ui::drumideas
