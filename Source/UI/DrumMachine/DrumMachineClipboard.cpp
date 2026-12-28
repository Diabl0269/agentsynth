// DrumMachineComponent: copying hits. Option-drag, paste and repeat (Cmd+D) share one path: capture a block of whole
// notes (so every per-hit setting travels), plan where it lands, then write it as one undo step. The capture is taken
// before anything is cleared, so a copy may overlap its source. A copy replaces the hits of the cells it lands on
// and never stacks on them; an empty copied cell leaves its target alone; a cell past a drum's end takes nothing.
// Paste moves the block by the rows the focus has moved since the copy, so paste and repeat leave the focus on its row:
// moving it to the placed block would shift the next paste.

#include "DrumCellBorder.h"
#include "DrumMachineComponent.h"
#include "DrumSelectionState.h"

#include "UI/Layout/DragCursor.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace synth::ui {

namespace {
constexpr float kPreviewAlpha = 0.55f;
constexpr float kPreviewStroke = 1.5f;
constexpr float kPreviewRadius = 4.0f;
constexpr double kBeatSlack = 1.0e-6;
#if JUCE_MAC
constexpr const char* kCopyHint = "Option-drag: copy";
#else
constexpr const char* kCopyHint = "Alt-drag: copy";
#endif

int copyPitchOf(drumgrid::CellKey key) { return static_cast<int>(key / 1000000); }
int copyStepOf(drumgrid::CellKey key) { return static_cast<int>(key % 1000000); }
juce::String copiedText(const juce::String& verb, int hits) {
    return verb + " " + juce::String(hits) + (hits == 1 ? " hit" : " hits");
}
} // namespace

// A header control with the focus keeps the clipboard keys away from the cells behind it.
bool DrumMachineComponent::clipboardKeysActive() const {
    return clipId_.isValid() && clip() != nullptr && tabWalk_->focusedStop() == nullptr;
}

bool DrumMachineComponent::canCopySelection() const { return clipboardKeysActive() && hitCellsIn(actionCells()) > 0; }

bool DrumMachineComponent::canPasteSelection() const {
    return clipboardKeysActive() && selection_->clipboard.has_value();
}

bool DrumMachineComponent::isCopyDragging() const noexcept {
    return gesture_.kind == Gesture::Kind::CopyDrag && gesture_.moved;
}

DrumCopyBlock DrumMachineComponent::captureBlock(const std::set<drumgrid::CellKey>& cells) const {
    DrumCopyBlock block;
    const auto* c = clip();
    if (c == nullptr || cells.empty())
        return block;
    const auto& grid = cellGrid();
    int first = std::numeric_limits<int>::max(), last = 0;
    for (const auto key : cells) {
        first = std::min(first, copyStepOf(key));
        last = std::max(last, copyStepOf(key));
    }
    block.leftBeat = grid.start(first);
    block.widthBeats = grid.end(last) - block.leftBeat;
    for (const auto key : cells)
        block.cells.emplace_back(copyPitchOf(key), grid.start(copyStepOf(key)) - block.leftBeat);
    for (const auto& note : c->notes) {
        const int step = grid.cellOf(note.startBeat);
        if (cells.count(drumgrid::cellKey(note.pitch, step)) == 0 || isPastRowEnd(note.pitch, step))
            continue;
        auto copy = note;
        copy.startBeat -= block.leftBeat;
        block.notes.push_back(copy);
    }
    return block;
}

// `rowDelta` moves every hit that many rows on screen; zero keeps each hit's own drum, shown or not, and so does a hit
// whose drum has no row here.
DrumCopyPlan DrumMachineComponent::planCopies(const DrumCopyBlock& block, double anchorBeat, int rowDelta) const {
    DrumCopyPlan plan;
    const auto* c = clip();
    if (c == nullptr)
        return plan;
    const auto& grid = cellGrid();
    const auto targetPitch = [&](int pitch) {
        if (rowDelta == 0)
            return pitch;
        const int row = rowOfPitch(pitch);
        return row < 0 ? pitch : getLanePitch(row + rowDelta);
    };
    const auto lands = [&](int pitch, double beat) {
        return pitch >= 0 && beat > -kBeatSlack && beat < c->lengthBeats - kBeatSlack &&
               !isPastRowEnd(pitch, grid.cellOf(beat));
    };
    std::set<drumgrid::CellKey> pastRows;
    for (const auto& note : block.notes) {
        const int pitch = targetPitch(note.pitch);
        const double start = anchorBeat + note.startBeat;
        if (pitch < 0)
            pastRows.insert(drumgrid::cellKey(note.pitch, grid.cellOf(start)));
        if (!lands(pitch, start))
            continue;
        auto copy = note;
        copy.pitch = pitch;
        copy.startBeat = std::max(0.0, start);
        copy.lengthBeats = std::min(note.lengthBeats, c->lengthBeats - copy.startBeat);
        plan.notes.push_back(copy);
        plan.hitCells.insert(drumgrid::cellKey(pitch, grid.cellOf(copy.startBeat)));
    }
    for (const auto& [sourcePitch, offset] : block.cells) {
        const int pitch = targetPitch(sourcePitch);
        if (lands(pitch, anchorBeat + offset))
            plan.selection.insert(drumgrid::cellKey(pitch, grid.cellOf(anchorBeat + offset)));
    }
    plan.selection.insert(plan.hitCells.begin(), plan.hitCells.end());
    plan.droppedPastRows = static_cast<int>(pastRows.size());
    return plan;
}

// How many rows the focus has moved since the clipboard was filled; none when the drum it stood on has no row now.
int DrumMachineComponent::pasteRowDelta(const DrumCopyBlock& block) const {
    const int copiedRow = rowOfPitch(block.focusPitch);
    return copiedRow < 0 ? 0 : focus_.row - copiedRow;
}

// A clip opens with the focus on the drum the clipboard was copied on, so pasting without moving keeps the drums.
void DrumMachineComponent::focusCopiedDrum() {
    if (!selection_->clipboard.has_value())
        return;
    const int row = rowOfPitch(selection_->clipboard->focusPitch);
    if (row < 0)
        return;
    focus_.row = row;
    const int below = rowTop(row) + rowHeightOf(slots_[(size_t)row]) - gridRegion().getBottom();
    setScrollY(scrollY_ + std::max(0, below)); // the view is opening: no fly-in
}

// One undo step, then the copy is selected and focused so the same key can repeat it. A dropped drag preview is
// already on screen, so its hits brighten to full strength where paste and repeat grow theirs in.
int DrumMachineComponent::applyCopies(const DrumCopyPlan& plan, bool fromDrag) {
    if (plan.notes.empty())
        return 0;
    std::vector<synth::NoteId> removed;
    std::set<drumgrid::CellKey> replaced;
    for (const auto key : plan.hitCells)
        if (const auto found = cells_.find(key); found != cells_.end()) {
            removed.insert(removed.end(), found->second.ids.begin(), found->second.ids.end());
            replaced.insert(key);
        }
    const auto id = clipId_;
    const auto notes = plan.notes;
    if (fromDrag)
        settledKeys_ = plan.hitCells; // set before the write: record() refreshes the grid from inside
    record([this, id, removed, notes] {
        for (const auto noteId : removed)
            doc_->removeNote(noteId);
        for (const auto& note : notes)
            doc_->addNote(id, note);
    });
    refreshFromDoc();
    settledKeys_.clear();
    // A cell that already held a hit is not "new" to rebuildCells(), so its copy would pop in without this.
    for (const auto key : plan.hitCells) {
        const auto found = cells_.find(key);
        if (found == cells_.end())
            continue;
        if (fromDrag) {
            beginHitMotion(key, true, found->second);
            if (auto motion = hitMotions_.find(key); motion != hitMotions_.end())
                motion->second.settling = true;
        } else if (replaced.count(key) > 0) {
            beginHitMotion(key, true, found->second);
        }
    }
    selectPlacedCopy(plan, !fromDrag);
    return static_cast<int>(plan.hitCells.size());
}

// A dropped drag takes the focus to the block's top row, where the pointer put it; paste and repeat keep the row.
void DrumMachineComponent::selectPlacedCopy(const DrumCopyPlan& plan, bool keepRow) {
    setSelection(plan.selection);
    if (plan.selection.empty())
        return;
    int row = std::numeric_limits<int>::max(), step = std::numeric_limits<int>::max();
    for (const auto key : plan.selection) {
        if (const int at = rowOfPitch(copyPitchOf(key)); at >= 0)
            row = std::min(row, at);
        step = std::min(step, copyStepOf(key));
    }
    if (keepRow)
        row = focus_.row;
    if (row == std::numeric_limits<int>::max())
        return;
    selection_->anchorPitch = getLanePitch(row);
    selection_->anchorStep = step;
    setFocusCell({row, step});
}

bool DrumMachineComponent::copySelection() {
    if (!canCopySelection())
        return false;
    const auto cells = actionCells();
    selection_->clipboard = captureBlock(cells);
    selection_->clipboard->focusPitch = getLanePitch(focus_.row);
    announce(copiedText("Copied", hitCellsIn(cells)));
    return true;
}

bool DrumMachineComponent::cutSelection() {
    if (!copySelection())
        return false;
    const int hits = hitCellsIn(actionCells());
    if (selection_->cells.empty())
        removeHits(getLanePitch(focus_.row), focus_.step);
    else
        removeSelectedHits();
    announce(copiedText("Cut", hits));
    return true;
}

// The block lands with its left edge on the focused step, moved as many drums as the focus was.
bool DrumMachineComponent::pasteSelection() {
    if (!canPasteSelection())
        return false;
    const auto& block = *selection_->clipboard;
    const int rowDelta = pasteRowDelta(block);
    const auto plan = planCopies(block, cellGrid().start(focus_.step), rowDelta);
    const int hits = applyCopies(plan, false);
    const juce::String edge = rowDelta < 0 ? "past the first row" : "past the last row";
    if (hits == 0) {
        announce(plan.droppedPastRows > 0 ? "Nothing pasted: the hits would land " + edge + " or outside the clip"
                                          : juce::String("Nothing pasted: no hit fits at this step"));
        return false;
    }
    auto text = copiedText("Pasted", hits);
    if (plan.droppedPastRows > 0)
        text << ", " << plan.droppedPastRows << " left out " << edge;
    announce(text);
    return true;
}

// The next copy starts where the block ends.
bool DrumMachineComponent::duplicateSelection() {
    if (!canCopySelection())
        return false;
    const auto block = captureBlock(actionCells());
    const int hits = applyCopies(planCopies(block, block.leftBeat + block.widthBeats, 0), false);
    if (hits == 0) {
        announce("No room to duplicate");
        return false;
    }
    announce(copiedText("Duplicated", hits));
    return true;
}

//==============================================================================
// An Option press inside the selection carries all of it; on a hit outside it, that hit alone.
void DrumMachineComponent::beginCopyDrag(Cell cell, juce::Point<int> pos) {
    const int pitch = getLanePitch(cell.row);
    const auto key = drumgrid::cellKey(pitch, cell.step);
    if (selection_->cells.count(key) == 0) {
        clearSelection();
        selection_->drag = captureBlock({key});
    } else {
        selection_->drag = captureBlock(selection_->cells);
    }
    selection_->previewFade.stop(vblank_);
    selection_->preview.clear();
    selection_->previewAlpha = 1.0f;
    gesture_ = {};
    gesture_.kind = Gesture::Kind::CopyDrag;
    gesture_.cell = cell;
    gesture_.pitch = pitch;
    gesture_.startX = pos.x;
    gesture_.startY = pos.y;
}

// Where a copy drag puts the block's left edge: the pressed cell lands on the start of the cell under the pointer and
// the rest keep their distance in beats, so a drag over a short cell never shifts the hits against each other.
double DrumMachineComponent::copyDragBeat(const Gesture& drag) const {
    const auto& grid = cellGrid();
    return selection_->drag.leftBeat + grid.start(drag.cell.step + drag.dStep) - grid.start(drag.cell.step);
}

void DrumMachineComponent::updateCopyDrag(juce::Point<int> pos) {
    if (!gesture_.moved &&
        std::max(std::abs(pos.x - gesture_.startX), std::abs(pos.y - gesture_.startY)) < kVelocityDragThresholdPx)
        return;
    gesture_.moved = true;
    showDragCursor(*this, true);
    const auto at = clampedCellAt(pos);
    gesture_.dRow = at.row - gesture_.cell.row;
    gesture_.dStep = at.step - gesture_.cell.step;
    selection_->pointer = pos;
    selection_->preview.clear();
    if (const auto* c = clip(); c != nullptr && (gesture_.dRow != 0 || gesture_.dStep != 0)) {
        synth::Clip landed = *c;
        landed.notes = planCopies(selection_->drag, copyDragBeat(gesture_), gesture_.dRow).notes;
        for (auto& [key, hits] : drumgrid::buildCellIndex(landed, cellGrid(), beatsPerBar()))
            selection_->preview.emplace(key, std::move(hits));
    }
    repaint();
}

void DrumMachineComponent::endCopyDrag(const Gesture& drag, bool commit) {
    endDragCursor(*this);
    if (!commit) {
        fadeOutCopyPreview();
        return;
    }
    selection_->preview.clear();
    if (!drag.moved || (drag.dRow == 0 && drag.dStep == 0)) {
        repaint();
        return; // dropped where it started: nothing to undo
    }
    const int hits = applyCopies(planCopies(selection_->drag, copyDragBeat(drag), drag.dRow), true);
    if (hits > 0)
        announce(copiedText("Copied", hits));
    repaint();
}

void DrumMachineComponent::fadeOutCopyPreview() {
    auto& s = *selection_;
    const auto finish = [this] {
        selection_->preview.clear();
        selection_->previewAlpha = 1.0f;
        repaint();
    };
    if (s.preview.empty() || !motionAllowed()) {
        finish();
        return;
    }
    s.previewFade.start(
        vblank_, motionMs(kHitMotionMs, kReducedMotionMs), easeOutCubic,
        [this](float t) {
            selection_->previewAlpha = 1.0f - t;
            repaint();
        },
        finish);
}

// The copy where it would land: faded hits, each with an outline, over the cells they would replace.
void DrumMachineComponent::paintCopyPreview(juce::Graphics& g) {
    const auto& s = *selection_;
    if (s.preview.empty())
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const double stepLen = getStepBeats();
    g.beginTransparencyLayer(s.previewAlpha);
    for (const auto& [key, hits] : s.preview) {
        const int row = rowOfPitch(copyPitchOf(key));
        CellPaint cell;
        cell.key = cell.hitKey = -1; // no cell of the grid: no motion, mark or flash is looked up for it
        cell.pitch = copyPitchOf(key);
        cell.step = copyStepOf(key);
        cell.area = row < 0 ? juce::Rectangle<float>() : cellBounds(row, cell.step).toFloat();
        if (cell.area.isEmpty())
            continue;
        cell.radius = cellRadius(stepLen);
        cell.dense = cell.radius <= 0.0f;
        cell.hits = hits;
        g.setColour(colors.surface);
        g.fillRoundedRectangle(cell.area, cell.radius);
        g.beginTransparencyLayer(kPreviewAlpha);
        paintCellHit(g, cell);
        g.endTransparencyLayer();
        g.setColour(colors.accent.withAlpha(kPreviewAlpha));
        drumcell::strokeBorder(g, cell.area.expanded(1.0f), kPreviewRadius, kPreviewStroke);
    }
    g.endTransparencyLayer();
}

// Says what the drag does, beside the pointer and inside the component.
void DrumMachineComponent::paintCopyHint(juce::Graphics& g) {
    if (!isCopyDragging())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const juce::Font font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain);
    const int width = juce::GlyphArrangement::getStringWidthInt(font, kCopyHint) + 12;
    const int height = static_cast<int>(std::ceil(font.getHeight())) + 6;
    auto box = juce::Rectangle<int>(selection_->pointer.x + 14, selection_->pointer.y + 16, width, height)
                   .constrainedWithin(getLocalBounds());
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(box.toFloat(), 4.0f);
    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(box.toFloat().reduced(0.5f), 4.0f, 1.0f);
    g.setColour(theme.colors.textPrimary);
    g.setFont(font);
    g.drawText(kCopyHint, box, juce::Justification::centred, false);
}

} // namespace synth::ui
