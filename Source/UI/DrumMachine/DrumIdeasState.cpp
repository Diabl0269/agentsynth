// DrumIdeasState: the takes of the drum Ideas popover and the one rule that keeps or clears them (see
// DrumIdeasState.h).

#include "DrumIdeasState.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace synth::ui::drumideas {

namespace {

constexpr double kStateTolerance = 1.0e-6;

bool near(double a, double b) { return std::abs(a - b) < kStateTolerance; }

bool sameGrid(const Grid& a, const Grid& b) {
    return near(a.lengthBeats, b.lengthBeats) && near(a.beatsPerBar, b.beatsPerBar) && near(a.stepBeats, b.stepBeats) &&
           a.cells.sameCells(b.cells);
}

bool sameNote(const synth::MidiNote& a, const synth::MidiNote& b) {
    return a.pitch == b.pitch && a.velocity == b.velocity && a.channel == b.channel && a.muted == b.muted &&
           a.chance == b.chance && a.repeat == b.repeat && a.flam == b.flam && a.condHit == b.condHit &&
           a.condOf == b.condOf && near(a.startBeat, b.startBeat) && near(a.lengthBeats, b.lengthBeats) &&
           near(a.nudge, b.nudge) && a.repeatStep == b.repeatStep && a.nudgeStep == b.nudgeStep;
}

} // namespace

bool samePattern(std::vector<synth::MidiNote> a, std::vector<synth::MidiNote> b) {
    const auto order = [](const synth::MidiNote& x, const synth::MidiNote& y) {
        return std::make_tuple(x.startBeat, x.pitch, x.velocity) < std::make_tuple(y.startBeat, y.pitch, y.velocity);
    };
    std::sort(a.begin(), a.end(), order);
    std::sort(b.begin(), b.end(), order);
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), sameNote);
}

DrumIdeasState::DrumIdeasState(std::function<int()> nextSeed)
    : nextSeed_(std::move(nextSeed)) {}

void DrumIdeasState::rebase(SideState& state) {
    state.base = notes_;
    state.baseGrid = grid_;
    state.used = -1;
}

void DrumIdeasState::sync(const Notes& notes, const Grid& grid) {
    notes_ = notes;
    grid_ = grid;
    for (auto& state : sides_) {
        if (!state.takes.empty() && sameGrid(grid, state.baseGrid)) {
            if (samePattern(notes, state.base)) {
                state.used = -1;
                continue;
            }
            const auto at = std::find_if(state.takes.begin(), state.takes.end(),
                                         [&](const Notes& take) { return samePattern(notes, take); });
            if (at != state.takes.end()) {
                state.used = static_cast<int>(at - state.takes.begin());
                continue;
            }
        }
        state.takes.clear();
        rebase(state);
    }
}

void DrumIdeasState::generate(Side side) {
    auto& state = of(side);
    const bool keep = keepsKickAndSnare();
    const double amount = state.amount / 100.0;
    state.takes.clear();
    for (const int seed : state.seeds)
        state.takes.push_back(side == Side::Change ? vary(state.base, grid_, amount, seed, style_).notes
                                                   : randomize(state.base, grid_, amount, keep, seed).notes);
}

void DrumIdeasState::make(Side side) {
    auto& state = of(side);
    if (state.takes.empty() || state.used >= 0)
        rebase(state);
    for (auto& seed : state.seeds)
        seed = nextSeed_();
    generate(side);
}

bool DrumIdeasState::remake(Side side) {
    auto& state = of(side);
    if (state.takes.empty())
        return false;
    if (state.used >= 0)
        rebase(state);
    generate(side);
    return true;
}

} // namespace synth::ui::drumideas
