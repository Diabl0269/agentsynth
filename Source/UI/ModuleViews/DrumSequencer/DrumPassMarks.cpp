// DrumPassMarks.cpp -- the cross-fade of the hits a pass adds and skips. Time-bounded: it runs when the answer changes
// (a new pass, a moved Density) and repaints only the cells that moved.
#include "DrumPassMarks.h"
#include "UI/Layout/FadeVisibility.h"

namespace synth::ui {

namespace {
constexpr double kMarkMs = 140.0;
constexpr double kReducedMarkMs = 80.0;
constexpr float kSkippedHitAlpha = 0.3f;
} // namespace

DrumPassMarks::DrumPassMarks(juce::Component& owner)
    : owner_(owner)
    , vblank_(&owner) {}

DrumPassMarks::~DrumPassMarks() { anim_.stop(vblank_); }

bool DrumPassMarks::aim(Levels& levels, const std::set<Cell>& cells) {
    bool moves = false;
    for (const auto& cell : cells)
        levels.try_emplace(cell);
    for (auto& [cell, level] : levels) {
        level.from = level.now;
        level.to = cells.count(cell) > 0 ? 1.0f : 0.0f;
        moves = moves || level.from != level.to;
    }
    return moves;
}

void DrumPassMarks::show(std::set<Cell> skipped, std::set<Cell> added) {
    if (skipped == skipped_ && added == added_)
        return;
    skipped_ = std::move(skipped);
    added_ = std::move(added);
    anim_.stop(vblank_);
    const bool skipsMove = aim(skips_, skipped_);
    const bool addsMove = aim(adds_, added_);
    if (!skipsMove && !addsMove)
        return;
    if (!FadeVisibility::canAnimateIn(&owner_)) {
        step(1.0f);
        return;
    }
    anim_.start(
        vblank_, motionMs(kMarkMs, kReducedMarkMs), [](float t) { return t; }, [this](float t) { step(t); },
        [this] { step(1.0f); });
}

void DrumPassMarks::snap(std::set<Cell> skipped, std::set<Cell> added) {
    anim_.stop(vblank_);
    skipped_ = std::move(skipped);
    added_ = std::move(added);
    skips_.clear();
    adds_.clear();
    aim(skips_, skipped_);
    aim(adds_, added_);
    step(1.0f);
}

void DrumPassMarks::step(float t) {
    std::vector<Cell> moved;
    for (auto* levels : {&skips_, &adds_})
        for (auto it = levels->begin(); it != levels->end();) {
            auto& level = it->second;
            const float next = level.from + (level.to - level.from) * t;
            if (next != level.now)
                moved.push_back(it->first);
            level.now = next;
            it = t >= 1.0f && level.to <= 0.0f ? levels->erase(it) : std::next(it);
        }
    rebuildDrawn();
    if (repaintCell)
        for (const auto& cell : moved)
            repaintCell(cell);
}

void DrumPassMarks::rebuildDrawn() {
    drawn_.clear();
    for (const auto& [cell, level] : adds_)
        drawn_.push_back({cell.first, cell.second, level.now});
}

float DrumPassMarks::hitShare(int pitch, int step) const {
    const auto it = skips_.find({pitch, step});
    return it == skips_.end() ? 1.0f : 1.0f - (1.0f - kSkippedHitAlpha) * it->second.now;
}

} // namespace synth::ui
