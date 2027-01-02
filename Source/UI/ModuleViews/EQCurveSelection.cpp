// EQCurveSelection.cpp -- which bands of an EQCurveComponent are selected: the shared PointSelectionModel (keyed by
// band slot), box select on empty space (PointBoxSelect), Shift+arrow extend, select all, delete-selects-next and the
// drag of a whole selection (docs/control/point-editing.md). The curve is declared in EQCurveComponent.h.
//
// The model's keys must run in order along the line, and a band's slot is not its place in frequency (a duplicate lands
// in the lowest free slot), so Shift+arrow and Cmd+A run the model on each band's rank in frequency among the bands
// that are on and translate back.
//
// The solo lives here too, as the selection carries it along: the S key, the headphones button and the Option-click
// start and end it, and the curve that started it ends it. The look of a soloed dot is EQCurveGlide.cpp (the ease) and
// EQCurvePaint.cpp.

#include "EQCurveComponent.h"
#include "EQCurveHoldState.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>

namespace {
using Module = ParametricEQModule;
using synth::ui::PointSelectionModel;
} // namespace

const std::vector<int>& EQCurveComponent::getSelectedBands() const noexcept { return hold_->selection.selected(); }

bool EQCurveComponent::isBandSelected(int band) const { return hold_->selection.contains(band); }

// The bands that are on, lowest frequency first.
std::vector<int> EQCurveComponent::bandsByFrequency() const {
    std::vector<int> bands;
    for (int b = 0; b < Module::kMaxBands; ++b)
        if (lastBands[(size_t)b].enabled)
            bands.push_back(b);
    std::stable_sort(bands.begin(), bands.end(),
                     [this](int a, int b) { return lastBands[(size_t)a].freqHz < lastBands[(size_t)b].freqHz; });
    return bands;
}

std::array<int, Module::kMaxBands> EQCurveComponent::getStackOrder() const {
    std::array<int, Module::kMaxBands> order{};
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [this](int a, int b) { return raisedAt_[(size_t)a] < raisedAt_[(size_t)b]; });
    return order;
}

void EQCurveComponent::raiseBands(std::vector<int> bands, int top) {
    const auto before = getStackOrder();
    std::stable_sort(bands.begin(), bands.end(),
                     [this](int a, int b) { return raisedAt_[(size_t)a] < raisedAt_[(size_t)b]; });
    bands.push_back(top);
    for (const int band : bands)
        if (band >= 0 && band < Module::kMaxBands)
            raisedAt_[(size_t)band] = ++raiseClock_;
    if (getStackOrder() != before)
        repaint();
}

void EQCurveComponent::setSelection(std::vector<int> bands, int cursor, int anchor) {
    cursor = juce::jlimit(-1, Module::kMaxBands - 1, cursor);
    const auto optional = [](int band) { return band < 0 ? std::optional<int>() : std::optional<int>(band); };
    const bool changed = hold_->selection.assign(std::move(bands), optional(cursor), optional(anchor));
    raiseBands(hold_->selection.selected(), cursor); // also when unchanged: picking it again brings it back on top
    if (!changed && cursor == selectedBand)
        return;
    selectedBand = cursor;
    refreshAccessibilityValue();
    if (ownsSolo_ && !hold_->box.isActive())
        followSelectionSolo();
    syncReadouts();
    repaint();
    listeners_.call([](Listener& l) { l.eqCurveChanged(); });
}

void EQCurveComponent::setSelectedBand(int band) {
    band = juce::jlimit(-1, Module::kMaxBands - 1, band);
    setSelection(band < 0 ? std::vector<int>{} : std::vector<int>{band}, band, band);
    revealBand(band);
}

namespace {
// The selection as ranks among `order` (the bands that are on, by frequency); a band that is off has no rank.
struct RankView {
    explicit RankView(const std::vector<int>& orderOf)
        : order(orderOf) {}
    std::optional<int> rankOf(int slot) const {
        const auto it = std::find(order.begin(), order.end(), slot);
        return it == order.end() ? std::nullopt : std::optional<int>((int)(it - order.begin()));
    }
    std::vector<int> pickable() const {
        std::vector<int> ranks(order.size());
        for (size_t i = 0; i < ranks.size(); ++i)
            ranks[i] = (int)i;
        return ranks;
    }
    const std::vector<int>& order;
};
} // namespace

void EQCurveComponent::extendSelectionRelative(int direction) {
    const auto order = bandsByFrequency();
    const RankView view(order);
    PointSelectionModel<int> model;
    std::vector<int> ranks;
    for (const int slot : hold_->selection.selected())
        if (const auto r = view.rankOf(slot))
            ranks.push_back(*r);
    const auto cursor = hold_->selection.cursor() ? view.rankOf(*hold_->selection.cursor()) : std::nullopt;
    const auto anchor = hold_->selection.anchor() ? view.rankOf(*hold_->selection.anchor()) : std::nullopt;
    model.assign(ranks, cursor, anchor);
    if (!model.extend(direction, view.pickable(), HoldState::kRules).has_value())
        return; // already at the end of the line
    std::vector<int> slots;
    for (const int r : model.selected())
        slots.push_back(order[(size_t)r]);
    setSelection(std::move(slots), order[(size_t)*model.cursor()],
                 order[(size_t)model.anchor().value_or(*model.cursor())]);
    revealBand(selectedBand);
}

bool EQCurveComponent::selectAllBands() {
    const auto order = bandsByFrequency();
    const RankView view(order);
    PointSelectionModel<int> model;
    std::vector<int> ranks;
    for (const int slot : hold_->selection.selected())
        if (const auto r = view.rankOf(slot))
            ranks.push_back(*r);
    const auto cursor = hold_->selection.cursor() ? view.rankOf(*hold_->selection.cursor()) : std::nullopt;
    model.assign(ranks, cursor, std::nullopt);
    if (!model.selectAll(view.pickable(), HoldState::kRules))
        return false;
    std::vector<int> slots;
    for (const int r : model.selected())
        slots.push_back(order[(size_t)r]);
    setSelection(std::move(slots), order[(size_t)*model.cursor()], order[(size_t)*model.anchor()]);
    return true;
}

// Delete: every selected band (on, or switched off and kept) is deleted in one undo step, and the selection moves to
// the band after them in chip order (else the last one left), like the other editors. After a delete the keys keep a
// band: the next chip along (chip order), else the last one left.
void EQCurveComponent::selectNextAfterRemoval(int removedBand) {
    int next = -1;
    for (int band = 0; band < Module::kMaxBands; ++band) { // the bands that have a chip, in chip order
        if (!lastBands[(size_t)band].shown)
            continue;
        next = band;
        if (band > removedBand)
            break;
    }
    setSelection(next < 0 ? std::vector<int>{} : std::vector<int>{next}, next, next);
}

bool EQCurveComponent::removeSelectedBands(bool selectNext) {
    std::vector<int> doomed;
    for (const int band : hold_->selection.selected())
        if (eqModule.isBandShown(band))
            doomed.push_back(band);
    if (doomed.empty())
        return false;
    const int highest = *std::max_element(doomed.begin(), doomed.end());
    beginGesture();
    for (const int band : doomed)
        eqModule.setBandEnabled(band, false);
    endGesture();
    refreshFromModule();
    if (!selectNext)
        return true;
    selectNextAfterRemoval(highest);
    return true;
}

// Where bands are drawn, so a dot gliding after a move is boxed where it is seen.
std::vector<int> EQCurveComponent::bandsInBox(juce::Rectangle<float> box) const {
    std::vector<int> inside;
    for (int b = 0; b < Module::kMaxBands; ++b)
        if (lastBands[(size_t)b].enabled && box.contains(bandPosition(dotBands_[(size_t)b])))
            inside.push_back(b);
    return inside;
}

// The cursor (the band the keys and the status follow) is the band the box took in last, whichever side it
// grew from (PointBoxSelect::lastEntered), never the one highest in frequency; a box that took in nothing new keeps it.
void EQCurveComponent::dragBoxTo(juce::Point<float> position) {
    const auto next = hold_->box.dragTo(
        position.roundToInt(), [this](juce::Rectangle<float> r) { return bandsInBox(r); },
        [this](const int& band) { return bandPosition(dotBands_[(size_t)band]); });
    if (!next)
        return;
    std::vector<int> bands = *next;
    std::sort(bands.begin(), bands.end());
    bands.erase(std::unique(bands.begin(), bands.end()), bands.end());
    const auto has = [&](int band) { return std::find(bands.begin(), bands.end(), band) != bands.end(); };
    int cursor = hold_->box.lastEntered().value_or(-1);
    if (cursor < 0 || !has(cursor))
        cursor = has(selectedBand) ? selectedBand : (bands.empty() ? -1 : bands.back());
    setSelection(std::move(bands), cursor, -1); // no anchor: Shift+arrow then grows the group from either end
}

// A drag of one of several selected bands: the dragged band follows the pointer and the others move by the same
// number of octaves and dB (each stops at its own limit).
void EQCurveComponent::dragSelectionTo(juce::Point<float> position) {
    float anchorFreq = 0.0f, anchorGain = 0.0f;
    for (const auto& [band, place] : dragStart_)
        if (band == dragBand) {
            anchorFreq = place.x;
            anchorGain = place.y;
        }
    if (anchorFreq <= 0.0f)
        return;
    moveBandsFrom(dragStart_, std::log2(freqAtX(position.x) / anchorFreq), gainAtY(position.y) - anchorGain);
    refreshFromModule();
}

bool EQCurveComponent::moveBandsFrom(const std::vector<std::pair<int, juce::Point<float>>>& start, float octaves,
                                     float db) {
    bool moved = false;
    std::vector<int> movedBands;
    for (const auto& [band, place] : start) {
        const float freq = juce::jlimit(Module::kMinFreq, Module::kMaxFreq, place.x * std::pow(2.0f, octaves));
        const float gain = juce::jlimit(-Module::kMaxGainDb, Module::kMaxGainDb, place.y + db);
        const auto& now = lastBands[(size_t)band];
        if (freq == now.freqHz && gain == now.gainDb)
            continue;
        holdBand(band);
        eqModule.setBandFreq(band, freq);
        eqModule.setBandGain(band, gain);
        moved = true;
        movedBands.push_back(band);
    }
    if (moved) // the dragged or cursor band stays above the rest of its group
        raiseBands(std::move(movedBands), dragBand >= 0 ? dragBand : selectedBand);
    if (moved && start.size() == 1)
        holdReadout(start.front().first); // one band moved: its value shows; a group shows none
    return moved;
}

// The selected bands that sound; the ones that are off have no region to hear.
std::uint32_t EQCurveComponent::soloableSelection() const {
    std::uint32_t bands = 0;
    for (const int band : getSelectedBands())
        if (eqModule.isBandEnabled(band))
            bands |= Module::bandBit(band);
    return bands;
}

bool EQCurveComponent::isSelectionSoloed() const {
    const auto& picked = getSelectedBands();
    return std::any_of(picked.begin(), picked.end(), [this](int band) { return isBandSoloed(band); });
}

// The module keeps one solo for all the curves on it; `ownsSolo_` marks the one this curve started, which is the only
// one it ends on its own (Escape, a selection that has no band to follow, its destruction).
void EQCurveComponent::startSolo(std::uint32_t bands) {
    if (bands == 0)
        return;
    eqModule.setSoloBands(bands);
    ownsSolo_ = true;
    ownedSolo_ = bands;
    syncSolo();
}

void EQCurveComponent::endSolo() {
    ownsSolo_ = false;
    eqModule.clearSolo();
    syncSolo();
}

// With nothing to solo the key still ends the solo this curve started.
bool EQCurveComponent::toggleSoloSelection() {
    const auto bands = soloableSelection();
    if (bands == 0) {
        if (!ownsSolo_)
            return false;
        endSolo();
        return true;
    }
    if (eqModule.getSoloBands() == bands)
        endSolo();
    else
        startSolo(bands);
    return true;
}

// A solo this curve started follows a selection that grows, shrinks or loses a band. Picking other bands altogether
// ends it, so the next band is heard in the mix first. A box passes through selections nobody asked for (none, then
// one band at a time), so its result counts once, on release.
void EQCurveComponent::followSelectionSolo() {
    const auto bands = soloableSelection();
    if ((bands & ownedSolo_) == 0)
        endSolo();
    else if (bands != ownedSolo_ || bands != eqModule.getSoloBands())
        startSolo(bands);
}
