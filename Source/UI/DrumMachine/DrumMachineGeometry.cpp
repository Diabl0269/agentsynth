// DrumMachineComponent: where things are. The beat-to-x mapping is the grid's own (view_), the rows scroll
// vertically by scrollY_, and a cell is the rectangle of one step in one row.

#include "DrumMachineComponent.h"

#include "DrumPatternHost.h"
#include "Transport/TransportService.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/ScrollPolicy.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kZoomWheelSensitivity = 2.0;
constexpr double kScrollPixelsPerWheelUnit = 200.0;
constexpr double kRowScrollPixelsPerWheelUnit = 80.0;
constexpr int kCellInset = 2;
constexpr double kKeyScrollMs = 160.0;
constexpr double kInViewSlackPx = 0.01; // a view that flew here is off by float rounding only
} // namespace

void DrumMachineComponent::setRulerBandHeight(int heightPx) {
    rulerBandHeight_ = std::max(0, heightPx);
    layoutBottom(); // the lanes' room follows the ruler
    layoutRows();
    layoutToolbar();
}

juce::Rectangle<int> DrumMachineComponent::gridRegion() const noexcept {
    return {kLabelColumnWidth, canvasTop(), std::max(0, getWidth() - kLabelColumnWidth), gridHeight()};
}

double DrumMachineComponent::beatToX(double absBeat) const noexcept {
    return static_cast<double>(kLabelColumnWidth) + view_.beatToX(absBeat);
}

double DrumMachineComponent::xToBeat(double x) const noexcept {
    return view_.xToBeat(x - static_cast<double>(kLabelColumnWidth));
}

void DrumMachineComponent::notifyViewChanged() {
    repaint();
    for (auto& band : bands_)
        band.lane->repaint();
    if (onHorizontalViewChanged)
        onHorizontalViewChanged();
}

void DrumMachineComponent::setHorizontalView(double pixelsPerBeat, double firstVisibleBeat) {
    if (!std::isfinite(pixelsPerBeat) || !std::isfinite(firstVisibleBeat))
        return;
    view_.pixelsPerBeat =
        std::clamp(pixelsPerBeat, TimelineViewState::kMinPixelsPerBeat, TimelineViewState::kMaxPixelsPerBeat);
    view_.firstVisibleBeat = std::max(0.0, firstVisibleBeat);
    notifyViewChanged();
}

//==============================================================================
int DrumMachineComponent::rowHeightOf(const LaneSlot& slot) const noexcept {
    // Under Reduce Motion a row fades at its full height; otherwise its height follows the reveal.
    const float factor = prefersReducedMotion() ? (slot.reveal > 0.0f ? 1.0f : 0.0f) : slot.reveal;
    return static_cast<int>(std::lround(static_cast<double>(kRowHeight) * static_cast<double>(factor)));
}

int DrumMachineComponent::slotIndexForRow(int row) const noexcept {
    return row >= 0 && row < static_cast<int>(slots_.size()) ? row : -1;
}

int DrumMachineComponent::rowTop(int slotIndex) const noexcept {
    return slotIndex >= 0 && slotIndex < static_cast<int>(rowTops_.size()) ? rowTops_[(size_t)slotIndex] : canvasTop();
}

double DrumMachineComponent::maxScrollY() const noexcept {
    int total = 0;
    for (const auto& slot : slots_)
        total += rowHeightOf(slot);
    return std::max(0.0, static_cast<double>(total - gridHeight()));
}

bool DrumMachineComponent::setScrollY(double y) {
    const double clamped = juce::jlimit(0.0, maxScrollY(), y);
    if (clamped == scrollY_)
        return false;
    scrollY_ = clamped;
    layoutRows();
    repaint();
    return true;
}

int DrumMachineComponent::stepAtX(double x) const noexcept {
    const auto* c = clip();
    if (c == nullptr)
        return -1;
    const double rel = xToBeat(x) - c->startBeat;
    if (rel < 0.0)
        return -1;
    const int step = cellGrid().cellOf(rel);
    return step < getStepCount() ? step : -1;
}

juce::Rectangle<int> DrumMachineComponent::cellBounds(int row, int step) const {
    const auto* c = clip();
    if (c == nullptr || slotIndexForRow(row) < 0 || step < 0 || step >= getStepCount())
        return {};
    const auto& cells = cellGrid();
    const double start = cells.start(step);
    return cellRectForSpan(row, start,
                           std::min(cells.length(step), c->lengthBeats - start)); // the last cell stops with the clip
}

juce::Rectangle<int> DrumMachineComponent::cellRectForSpan(int row, double startBeatInClip, double lengthBeats) const {
    const auto* c = clip();
    if (c == nullptr || slotIndexForRow(row) < 0)
        return {};
    const int x0 = static_cast<int>(std::lround(beatToX(c->startBeat + startBeatInClip)));
    const int x1 = static_cast<int>(std::lround(beatToX(c->startBeat + startBeatInClip + lengthBeats)));
    const int height = rowHeightOf(slots_[(size_t)row]);
    const int inset = std::min(kCellInset, std::max(0, (x1 - x0 - 1) / 2));
    const int vInset = std::min(kCellInset, height / 4);
    const auto [left, right] = barLineInsets(x1 - x0, inset, startBeatInClip, lengthBeats);
    return {x0 + inset + left, rowTop(row) + vInset, std::max(1, x1 - x0 - 2 * inset - left - right),
            std::max(0, height - 2 * vInset)};
}

std::optional<DrumMachineComponent::Cell> DrumMachineComponent::cellAt(juce::Point<int> pos) const {
    if (!gridRegion().contains(pos))
        return std::nullopt;
    const int step = stepAtX(pos.x);
    if (step < 0)
        return std::nullopt;
    for (int row = 0; row < static_cast<int>(slots_.size()); ++row) {
        const int top = rowTop(row);
        if (pos.y >= top && pos.y < top + rowHeightOf(slots_[(size_t)row]))
            return Cell{row, step};
    }
    return std::nullopt;
}

juce::Rectangle<int> DrumMachineComponent::columnStrip(int step) const {
    const auto* c = clip();
    if (c == nullptr || step < 0)
        return {};
    const auto& cells = cellGrid();
    const int x0 = static_cast<int>(std::floor(beatToX(c->startBeat + cells.start(step))));
    const int x1 = static_cast<int>(std::ceil(beatToX(c->startBeat + cells.end(step))));
    return juce::Rectangle<int>(x0, canvasTop(), std::max(1, x1 - x0), gridRegion().getHeight())
        .getIntersection(gridRegion());
}

bool DrumMachineComponent::rowSilenced(int pitch) const {
    const auto* c = clip();
    if (c == nullptr)
        return false;
    if (std::binary_search(c->mutedPitches.begin(), c->mutedPitches.end(), pitch))
        return true;
    return !c->soloPitches.empty() && !std::binary_search(c->soloPitches.begin(), c->soloPitches.end(), pitch);
}

// The view's place on an axis (0 the beats, 1 the rows), in pixels: the scroll tweens' rest and clamp thresholds are
// pixel sizes, so beats convert here.
double DrumMachineComponent::scrollPosition(int axis) const noexcept {
    return axis == 0 ? view_.firstVisibleBeat * view_.pixelsPerBeat : scrollY_;
}

void DrumMachineComponent::scrollAxisBy(int axis, double deltaPx) {
    if (axis != 0) {
        setScrollY(scrollY_ + deltaPx);
        return;
    }
    const double before = view_.firstVisibleBeat;
    view_.scrollBeats(deltaPx / view_.pixelsPerBeat);
    if (view_.firstVisibleBeat != before) // clamped at the start: nothing moved, nothing to repaint
        notifyViewChanged();
}

// Scrolls just far enough that the cell is whole inside the grid, on both axes. The view flies there, as every view
// jump does (docs/layout/animation.md#motion-rules); a key pressed mid-flight measures from where the view will rest,
// so a held arrow scrolls as far as separate presses.
void DrumMachineComponent::ensureCellVisible(Cell cell, bool horizontal, bool vertical) {
    const auto* c = clip();
    if (c == nullptr || slotIndexForRow(cell.row) < 0)
        return;
    if (host_ != nullptr) { // every row is in view, and the steps come in pages
        if (const int page = cell.step / getStepsPerPage(); horizontal && page != page_) {
            if (host_->pageTurnedByKeys)
                host_->pageTurnedByKeys();
            showPage(page);
        }
        return;
    }
    const auto grid = gridRegion();
    const bool flying = flyGoal_.has_value() && wheel_.isActive();
    const juce::Point<double> from = flying ? *flyGoal_ : juce::Point<double>(scrollPosition(0), scrollPosition(1));
    auto goal = from;
    const auto& cells = cellGrid();
    const double left = (c->startBeat + cells.start(cell.step)) * view_.pixelsPerBeat;
    const double right = left + cells.length(cell.step) * view_.pixelsPerBeat;
    if (horizontal && left < from.x - kInViewSlackPx)
        goal.x = left;
    else if (horizontal && right > from.x + grid.getWidth() + kInViewSlackPx)
        goal.x = std::max(0.0, right - grid.getWidth());

    const int top = rowTop(cell.row) + static_cast<int>(std::lround(scrollY_) - std::lround(from.y));
    const int height = rowHeightOf(slots_[(size_t)cell.row]);
    if (vertical && top < grid.getY())
        goal.y = from.y - (grid.getY() - top);
    else if (vertical && top + height > grid.getBottom())
        goal.y = from.y + (top + height - grid.getBottom());
    goal.y = juce::jlimit(0.0, maxScrollY(), goal.y);
    if (goal == from)
        return; // already in view, or on its way there

    wheel_.settle();
    const auto delta = goal - juce::Point<double>(scrollPosition(0), scrollPosition(1));
    flyGoal_ = goal;
    if (prefersReducedMotion() || animationsOff() ||
        !wheel_.tween().flyBy(
            *this, delta.x, delta.y, kKeyScrollMs, [this](int axis) { return scrollPosition(axis); },
            [this](int axis, double px) { scrollAxisBy(axis, px); })) {
        flyGoal_.reset();
        scrollAxisBy(0, delta.x);
        scrollAxisBy(1, delta.y);
    }
}

//==============================================================================
void DrumMachineComponent::zoomHorizontalAroundX(double factor, double anchorGridX) {
    if (!std::isfinite(factor) || factor <= 0.0)
        return;
    view_.zoomAroundX(factor, anchorGridX);
    notifyViewChanged();
}

void DrumMachineComponent::zoomHorizontal(double factor) {
    zoomHorizontalAroundX(factor, static_cast<double>(gridRegion().getWidth()) * 0.5);
}

// The rows have one fixed height, so there is nothing to zoom vertically.
void DrumMachineComponent::zoomVertical(double factor) { juce::ignoreUnused(factor); }

void DrumMachineComponent::mouseMagnify(const juce::MouseEvent& e, float scaleFactor) {
    if (host_ != nullptr) {
        juce::Component::mouseMagnify(e, scaleFactor); // the canvas zooms
        return;
    }
    if (!std::isfinite(scaleFactor) || scaleFactor <= 0.0f)
        return;
    zoomHorizontalAroundX(static_cast<double>(scaleFactor),
                          std::max(0.0, static_cast<double>(e.getPosition().x - kLabelColumnWidth)));
}

// Cmd+wheel zooms around the pointer; Shift+wheel (or a sideways trackpad swipe) scrolls the beats; a plain wheel
// scrolls the rows. A mouse-wheel notch eases; a trackpad is paced once per display frame (WheelScrollRouter).
void DrumMachineComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (host_ != nullptr) {
        juce::Component::mouseWheelMove(e, wheel); // the canvas pans
        return;
    }
    if (e.mods.isCommandDown()) {
        wheel_.settle();
        const bool zoomIn = wheelGestureIsUpward(wheel) != zoomScrollInverted_;
        const double magnitude = std::abs(dominantWheelDelta(wheel)) * kZoomWheelSensitivity;
        zoomHorizontalAroundX(std::exp(zoomIn ? magnitude : -magnitude),
                              std::max(0.0, static_cast<double>(e.getPosition().x - kLabelColumnWidth)));
        return;
    }
    const bool eased = !wheel.isSmooth && !wheel.isInertial;
    const bool horizontal = e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
    int axis = 1;
    double amount = 0.0;
    if (horizontal) {
        const float delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        axis = 0;
        amount = static_cast<double>(scrollAmount(delta, scrollInverted_)) * kScrollPixelsPerWheelUnit;
    } else if (wheel.deltaY != 0.0f) {
        amount = static_cast<double>(scrollAmount(dominantWheelDelta(wheel), scrollInverted_)) *
                 kRowScrollPixelsPerWheelUnit;
    }
    if (amount == 0.0)
        return;
    flyGoal_.reset();
    if (wheel_.route(
            *this, axis, amount, eased, [this](int a) { return scrollPosition(a); },
            [this](int a, double px) { scrollAxisBy(a, px); }))
        return;
    scrollAxisBy(axis, amount);
}

//==============================================================================
// Bar lines: a bar line must read as more than the gap between two hits, so cells on either side of one stand further
// apart, two hits of one cell on either side are pulled apart (drumblocks::layOut), and the line is drawn over what
// still crosses it. Drawing only: cells, notes and hit-testing stay where they are.
// docs/timeline/drum-machine.md#bar-lines.

namespace {
constexpr int kMinCellPx = 3; // a cell never gets narrower than this for a bar line's sake
constexpr double kBarEpsilon = 1.0e-6;
} // namespace

// Clip-relative and strictly inside the clip, from the song's meter map: the lines the timeline's grid draws, whether
// or not the cells start again at them.
const std::vector<double>& DrumMachineComponent::barLineBeats() const {
    cellGrid(); // drops the cache when the clip or the meter changed
    auto& cached = gridCache_.barLines;
    // A change of the song's one signature leaves the tempo map's revision alone, so the bar length is checked too.
    if (gridCache_.barLinesBeatsPerBar != beatsPerBar())
        cached.reset();
    gridCache_.barLinesBeatsPerBar = beatsPerBar();
    if (cached.has_value())
        return *cached;
    cached.emplace();
    const auto* c = clip();
    if (c == nullptr)
        return *cached;
    const auto* meter = transport_ != nullptr ? &transport_->getTempoMap() : nullptr;
    synth::forEachBar(meter, beatsPerBar(), c->startBeat, c->startBeat + c->lengthBeats,
                      [&](std::int64_t, double barStart, double) {
                          const double line = barStart - c->startBeat;
                          if (line > kBarEpsilon && line < c->lengthBeats - kBarEpsilon)
                              cached->push_back(line);
                      });
    return *cached;
}

bool DrumMachineComponent::isBarLine(double beatInClip) const {
    const auto& lines = barLineBeats();
    return std::any_of(lines.begin(), lines.end(),
                       [beatInClip](double line) { return std::abs(line - beatInClip) < kBarEpsilon; });
}

// The extra pixels a span `width` wide gives up at each end that is a bar line, beyond its usual `inset`.
std::pair<int, int> DrumMachineComponent::barLineInsets(int width, int inset, double startBeatInClip,
                                                        double lengthBeats) const {
    int room = std::max(0, width - 2 * inset - kMinCellPx);
    const auto take = [&room](bool onLine, int wanted) {
        const int extra = onLine ? std::clamp(wanted, 0, room) : 0;
        room -= extra;
        return extra;
    };
    // The line takes the pixel after the boundary, so only the span after it steps past the line itself.
    const int left = take(isBarLine(startBeatInClip), drumblocks::kBarLinePx + drumblocks::kBarMarginPx - inset);
    return {left, take(isBarLine(startBeatInClip + lengthBeats), drumblocks::kBarMarginPx - inset)};
}

// The bar lines strictly inside one cell of `cells`, for the blocks of its hits.
std::vector<drumblocks::BarCut> DrumMachineComponent::barCutsIn(int step, const synth::DrumCellGrid& cells) const {
    std::vector<drumblocks::BarCut> cuts;
    const auto* c = clip();
    if (c == nullptr || !(cells.step() > 0.0))
        return cuts;
    const double start = cells.start(step);
    for (const double line : barLineBeats())
        if (line > start + kBarEpsilon && line < start + cells.length(step) - kBarEpsilon)
            cuts.push_back(
                {(line - start) / cells.step(), static_cast<float>(std::lround(beatToX(c->startBeat + line)))});
    return cuts;
}

std::vector<float> DrumMachineComponent::barLineXs() const {
    std::vector<float> xs;
    if (const auto* c = clip())
        for (const double line : barLineBeats())
            xs.push_back(static_cast<float>(std::lround(beatToX(c->startBeat + line))));
    return xs;
}

} // namespace synth::ui
