// DrumMachineComponent: selecting several cells. Cmd-drag boxes them, Cmd-click adds or removes one hit, Shift+arrows
// extend from the focus cell. Cells are kept by (pitch, step), never by row, because rows reorder as drums come and go.
// Empty cells in a box stay selected: the box's width is how far a repeat moves. A plain press or arrow, a change of
// clip or grid step, and an undo or redo clear the selection; a row that leaves takes its cells with it.

#include "DrumCellBorder.h"
#include "DrumMachineComponent.h"
#include "DrumSelectionState.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kSelectionFillAlpha = 0.12f;
constexpr float kSelectionStroke = 1.5f;
constexpr float kSelectionRadius = 5.0f;
constexpr int kSelectionReach = 1; // the box stands this far outside its cells

int pitchOfKey(drumgrid::CellKey key) { return static_cast<int>(key / 1000000); }
int stepOfKey(drumgrid::CellKey key) { return static_cast<int>(key % 1000000); }
juce::String hitCountText(int hits) { return juce::String(hits) + (hits == 1 ? " hit" : " hits"); }
} // namespace

int DrumMachineComponent::getSelectedCellCount() const noexcept { return static_cast<int>(selection_->cells.size()); }

bool DrumMachineComponent::isCellSelected(int row, int step) const {
    const int pitch = getLanePitch(row);
    return pitch >= 0 && selection_->cells.count(drumgrid::cellKey(pitch, step)) > 0;
}

// The cells the verbs act on: the selection, else the focus cell.
std::set<drumgrid::CellKey> DrumMachineComponent::actionCells() const {
    if (!selection_->cells.empty())
        return selection_->cells;
    const int pitch = getLanePitch(focus_.row);
    if (pitch < 0)
        return {};
    return {drumgrid::cellKey(pitch, focus_.step)};
}

// A ghost repeat holds no hit of its own, so it never counts.
int DrumMachineComponent::hitCellsIn(const std::set<drumgrid::CellKey>& cells) const {
    return static_cast<int>(std::count_if(cells.begin(), cells.end(), [this](drumgrid::CellKey key) {
        return cells_.count(key) > 0 && !isPastRowEnd(pitchOfKey(key), stepOfKey(key));
    }));
}

void DrumMachineComponent::setSelection(std::set<drumgrid::CellKey> cells, bool animate) {
    auto& s = *selection_;
    if (cells == s.cells)
        return;
    const bool appearing = s.cells.empty();
    const bool vanishing = cells.empty();
    s.fade.stop(vblank_);
    s.leaving = vanishing ? s.cells : std::set<drumgrid::CellKey>();
    s.cells = std::move(cells);
    s.alpha = 1.0f;
    if (animate && (appearing || vanishing) && motionAllowed()) {
        s.alpha = appearing ? 0.0f : 1.0f;
        s.fade.start(
            vblank_, motionMs(kHitMotionMs, kReducedMotionMs), easeOutCubic,
            [this, vanishing](float t) {
                selection_->alpha = vanishing ? 1.0f - t : t;
                repaint();
            },
            [this] {
                selection_->alpha = 1.0f;
                selection_->leaving.clear();
                repaint();
            });
    } else {
        s.leaving.clear();
    }
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

void DrumMachineComponent::clearSelection(bool animate) { setSelection({}, animate); }

// Another clip or a closed grid: nothing of the old selection may show, not even fading. The clipboard stays.
void DrumMachineComponent::resetSelection() {
    auto& s = *selection_;
    s.fade.stop(vblank_);
    s.previewFade.stop(vblank_);
    s.cells.clear();
    s.leaving.clear();
    s.preview.clear();
    s.alpha = s.previewAlpha = 1.0f;
}

void DrumMachineComponent::pruneSelection() {
    std::set<drumgrid::CellKey> kept;
    for (const auto key : selection_->cells)
        if (rowOfPitch(pitchOfKey(key)) >= 0)
            kept.insert(key);
    if (kept.size() != selection_->cells.size())
        setSelection(std::move(kept), false);
}

std::set<drumgrid::CellKey> DrumMachineComponent::cellBox(Cell a, Cell b) const {
    std::set<drumgrid::CellKey> box;
    for (int row = std::min(a.row, b.row); row <= std::max(a.row, b.row); ++row) {
        const int pitch = getLanePitch(row);
        if (pitch < 0)
            continue;
        for (int step = std::min(a.step, b.step); step <= std::max(a.step, b.step); ++step)
            box.insert(drumgrid::cellKey(pitch, step));
    }
    return box;
}

// The cell under `pos` brought inside the grid, so a drag past an edge keeps reaching the outermost cells in view.
DrumMachineComponent::Cell DrumMachineComponent::clampedCellAt(juce::Point<int> pos) const {
    const auto grid = gridRegion();
    const juce::Point<int> inside(juce::jlimit(grid.getX(), std::max(grid.getX(), grid.getRight() - 1), pos.x),
                                  juce::jlimit(grid.getY(), std::max(grid.getY(), grid.getBottom() - 1), pos.y));
    Cell cell{0, stepAtX(inside.x)};
    if (cell.step < 0)
        cell.step = xToBeat(inside.x) <= (clip() != nullptr ? clip()->startBeat : 0.0) ? 0 : getStepCount() - 1;
    for (int row = 0; row < static_cast<int>(slots_.size()); ++row)
        if (inside.y >= rowTop(row))
            cell.row = row;
    return cell;
}

//==============================================================================
void DrumMachineComponent::beginBoxSelect(Cell cell, juce::Point<int> pos, bool additive) {
    gesture_ = {};
    gesture_.kind = Gesture::Kind::BoxSelect;
    gesture_.cell = cell;
    gesture_.startX = pos.x;
    gesture_.startY = pos.y;
    gesture_.shift = additive; // latched: the edge scroll extends the box without modifiers
    selection_->beforeBox = selection_->cells;
}

void DrumMachineComponent::updateBoxSelect(juce::Point<int> pos) {
    if (!gesture_.moved &&
        std::max(std::abs(pos.x - gesture_.startX), std::abs(pos.y - gesture_.startY)) < kVelocityDragThresholdPx)
        return;
    gesture_.moved = true;
    const auto end = clampedCellAt(pos);
    auto box = cellBox(gesture_.cell, end);
    if (gesture_.shift)
        box.insert(selection_->beforeBox.begin(), selection_->beforeBox.end());
    setSelection(std::move(box));
    focus_ = end;
    repaint();
}

// A release without a drag is a Cmd-click: it adds or removes one hit. An Esc gives back what was selected before.
void DrumMachineComponent::endBoxSelect(const Gesture& box, bool commit) {
    if (!commit) {
        setSelection(selection_->beforeBox);
        return;
    }
    const int pitch = getLanePitch(box.cell.row);
    if (pitch < 0)
        return;
    if (!box.moved) {
        const auto key = drumgrid::cellKey(pitch, box.cell.step);
        auto cells = selection_->cells;
        if (cells.erase(key) == 0) {
            if (hitCellsIn({key}) == 0)
                return; // an empty cell has no hit to add
            cells.insert(key);
        }
        setSelection(std::move(cells));
    }
    selection_->anchorPitch = pitch;
    selection_->anchorStep = box.cell.step;
    announceSelection();
    repaint();
}

void DrumMachineComponent::announceSelection() {
    const int cells = getSelectedCellCount();
    if (cells == 0)
        announce("Selection cleared");
    else
        announce(juce::String(cells) + (cells == 1 ? " step" : " steps") + " selected, " +
                 hitCountText(hitCellsIn(selection_->cells)));
}

// Shift+arrow: the box from the cell the extension started on to the focus, which the arrow moves.
bool DrumMachineComponent::extendSelection(int dRow, int dStep) {
    if (slots_.empty())
        return false;
    auto& s = *selection_;
    if (s.cells.empty() || rowOfPitch(s.anchorPitch) < 0) {
        s.anchorPitch = getLanePitch(focus_.row);
        s.anchorStep = focus_.step;
    }
    setFocusCell({focus_.row + dRow, focus_.step + dStep});
    setSelection(cellBox({rowOfPitch(s.anchorPitch), s.anchorStep}, focus_));
    announceSelection();
    return true;
}

bool DrumMachineComponent::handleSelectionKey(const juce::KeyPress& key) {
    const auto shift = juce::ModifierKeys(juce::ModifierKeys::shiftModifier);
    const auto is = [&](const char* action, int code) {
        return matchesAction(key, action, juce::KeyPress(code, shift, 0));
    };
    if (is("drumMachineSelectLeft", juce::KeyPress::leftKey))
        return extendSelection(0, -1);
    if (is("drumMachineSelectRight", juce::KeyPress::rightKey))
        return extendSelection(0, 1);
    if (is("drumMachineSelectUp", juce::KeyPress::upKey))
        return extendSelection(-1, 0);
    if (is("drumMachineSelectDown", juce::KeyPress::downKey))
        return extendSelection(1, 0);
    return false;
}

bool DrumMachineComponent::selectAllCells() {
    if (!clipboardKeysActive() || slots_.empty())
        return false;
    selection_->anchorPitch = getLanePitch(0);
    selection_->anchorStep = 0;
    setSelection(cellBox({0, 0}, {static_cast<int>(slots_.size()) - 1, getStepCount() - 1}));
    announceSelection();
    return true;
}

// Delete or Backspace with a selection: every hit in it goes, in one undo step.
void DrumMachineComponent::removeSelectedHits() {
    std::vector<synth::NoteId> ids;
    int cells = 0;
    for (const auto key : selection_->cells) {
        const auto found = cells_.find(key);
        if (found == cells_.end() || isPastRowEnd(pitchOfKey(key), stepOfKey(key)))
            continue;
        ids.insert(ids.end(), found->second.ids.begin(), found->second.ids.end());
        ++cells;
    }
    clearSelection();
    if (ids.empty())
        return;
    record([this, ids](synth::ClipId) {
        for (const auto id : ids)
            doc_->removeNote(id);
    });
    refreshFromDoc();
    announce("Deleted " + hitCountText(cells));
}

//==============================================================================
// One box around a rectangular selection; cells picked one by one get a box each.
void DrumMachineComponent::paintSelection(juce::Graphics& g) {
    const auto& s = *selection_;
    const auto& cells = s.cells.empty() ? s.leaving : s.cells;
    if (cells.empty())
        return;
    std::vector<juce::Rectangle<int>> rects;
    std::set<int> rows, steps;
    for (const auto key : cells) {
        const int row = rowOfPitch(pitchOfKey(key));
        const auto rect = row < 0 ? juce::Rectangle<int>() : cellBounds(row, stepOfKey(key));
        if (rect.isEmpty())
            continue;
        rects.push_back(rect);
        rows.insert(row);
        steps.insert(stepOfKey(key));
    }
    if (rects.empty())
        return;
    const auto span = [](const std::set<int>& v) { return static_cast<size_t>(*v.rbegin() - *v.begin() + 1); };
    if (rects.size() == span(rows) * span(steps)) {
        auto box = rects.front();
        for (const auto& rect : rects)
            box = box.getUnion(rect);
        rects = {box};
    }
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    for (const auto& rect : rects) {
        const auto box = rect.expanded(kSelectionReach).toFloat();
        g.setColour(accent.withAlpha(kSelectionFillAlpha * s.alpha));
        g.fillRoundedRectangle(box, kSelectionRadius);
        g.setColour(accent.withAlpha(s.alpha));
        drumcell::strokeBorder(g, box, kSelectionRadius, kSelectionStroke);
    }
}

} // namespace synth::ui
