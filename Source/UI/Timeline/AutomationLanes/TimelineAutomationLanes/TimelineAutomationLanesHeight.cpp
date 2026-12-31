// Concern: TimelineAutomationLanes' per-row height -- the strip on the bottom edge of each lane row and each modulator
// row that resizes just that row by dragging (a drag previews, one doc write and one undo step on release), and the
// taller / shorter / default keys of a focused lane header or modulator row. A lane row's height is
// AutomationLane::heightScale, a modulator row's is its entry in AutomationLane::modulatorHeightScales (by
// modulatorOrderKey), both on top of the shared vertical zoom; the rows below follow through the layout-change path.
// It mirrors the track row's height handle (TimelinePanelTrackHeight.cpp).
#include "AudioEngine/ModulationName.h"
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

#include "AppUndoManager.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr int kHeightHandleThickness = 5; // the strip along a row's bottom edge, as on a track row
constexpr int kEdgeKeptForResize = 4;     // px at a modulator row's bottom edge that stay the strip's over any control

const juce::KeyPress kIncreaseHeightKey('=', juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kDecreaseHeightKey('-', juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kResetHeightKey('0', juce::ModifierKeys::altModifier, 0);
} // namespace

double TimelineAutomationLanes::rowHeightScale(const RowKey& row) const {
    if (heightDragLane_.isValid() && heightDragLane_ == row.first && heightDragKey_ == row.second)
        return heightDragScale_;
    if (const auto tween = heightTweens_.find(row); tween != heightTweens_.end())
        return (double)tween->second.now;
    return storedHeightScale(row);
}

// The scale the doc holds for the row, with no drag or ease on top.
double TimelineAutomationLanes::storedHeightScale(const RowKey& row) const {
    const auto* l = doc_ != nullptr ? doc_->getLane(row.first) : nullptr;
    if (l == nullptr)
        return 1.0;
    return row.second.isEmpty() ? l->heightScale : l->modulatorRowScale(row.second);
}

// The scale at which the row is drawn at its smallest. A modulator row is never drawn shorter than its top line, so at
// a small zoom that is well above the smallest scale the doc takes: anything below it draws the same, and a drag, a key
// or an ease that started from down there would do nothing at first.
int TimelineAutomationLanes::modulatorBaseHeight(const RowKey& row) const {
    const auto it = modulators_.find(row.first);
    if (it != modulators_.end())
        for (const auto& info : it->second.infos)
            if (modulatorOrderKey(info) == row.second)
                return ModulatorRow::baseHeight(info.isLfo);
    return ModulatorRow::kBaseHeight;
}

double TimelineAutomationLanes::smallestHeightScale(const RowKey& row) const {
    if (row.second.isEmpty())
        return synth::AutomationLane::kMinHeightScale;
    return (double)ModulatorRow::kMinHeight / ((double)modulatorBaseHeight(row) * viewState_.rowHeightScale);
}

bool TimelineAutomationLanes::drawnAtSmallest(const RowKey& row, double scale) const {
    const double unit = (double)modulatorBaseHeight(row) * viewState_.rowHeightScale;
    return row.second.isNotEmpty() && std::llround(unit * scale) <= ModulatorRow::kMinHeight;
}

// A modulator row left at its smallest is stored at the smallest scale there is, so it stays the smallest at every
// zoom.
double TimelineAutomationLanes::heightScaleToStore(const RowKey& row, double scale) const {
    return drawnAtSmallest(row, scale) ? synth::AutomationLane::kMinModulatorHeightScale : scale;
}

bool TimelineAutomationLanes::commitRowHeight(const RowKey& row, double scale) {
    return row.second.isEmpty() ? setLaneHeightScaleUndoable(*doc_, undo_, row.first, scale)
                                : setModulatorHeightScaleUndoable(*doc_, undo_, row.first, row.second, scale);
}

// Left and Right on a modulator row. Right goes back to the last height above the smallest this session has seen; with
// none (the project was saved with the row at its smallest) it is the default height, or both lines whole where the
// zoom makes the default shorter than that.
bool TimelineAutomationLanes::setModulatorSmallest(synth::LaneId lane, const ModulatorInfo& info, bool smallest) {
    const RowKey row{lane, modulatorOrderKey(info)};
    if (doc_ == nullptr || doc_->getLane(lane) == nullptr || drawnAtSmallest(row, storedHeightScale(row)) == smallest)
        return false;
    if (smallest)
        return commitRowHeight(row, synth::AutomationLane::kMinModulatorHeightScale);
    const auto had = openScales_.find(info.key());
    const bool known = had != openScales_.end() && !drawnAtSmallest(row, had->second);
    return commitRowHeight(row, known ? had->second : std::max(1.0, 1.0 / viewState_.rowHeightScale));
}

// The strip lies over the bottom of its row, and right over the controls when it stands above a track's own strip:
// there the control gets the click.
bool TimelineAutomationLanes::controlTakesClick(const RowKey& row, juce::Point<int> point) const {
    const auto it = modulators_.find(row.first);
    if (it == modulators_.end())
        return false;
    for (const auto& r : it->second.rows)
        if (modulatorOrderKey(r->getInfo()) == row.second) {
            const auto inRow = point - r->getPosition();
            return inRow.y < r->getHeight() - kEdgeKeptForResize && r->hasControlAt(inRow);
        }
    return false;
}

double TimelineAutomationLanes::laneHeightScale(synth::LaneId lane) const { return rowHeightScale({lane, {}}); }

double TimelineAutomationLanes::modulatorHeightScale(synth::LaneId lane, const juce::String& orderKey) const {
    return orderKey.isEmpty() ? 1.0 : rowHeightScale({lane, orderKey});
}

EdgeResizeHandle* TimelineAutomationLanes::heightHandleFor(synth::LaneId lane) const {
    const auto it = heightHandles_.find({lane, {}});
    return it != heightHandles_.end() ? it->second.get() : nullptr;
}

EdgeResizeHandle* TimelineAutomationLanes::heightHandleFor(synth::LaneId lane, int modulatorIndex) const {
    const auto* row = modulatorRowFor(lane, modulatorIndex);
    if (row == nullptr)
        return nullptr;
    const auto it = heightHandles_.find({lane, modulatorOrderKey(row->getInfo())});
    return it != heightHandles_.end() ? it->second.get() : nullptr;
}

// The row's full height now, px.
int TimelineAutomationLanes::rowFullHeight(const RowKey& row) const {
    if (row.second.isEmpty())
        return laneRowHeight(row.first);
    const auto it = modulators_.find(row.first);
    if (it != modulators_.end())
        for (int i = 0; i < (int)it->second.infos.size(); ++i)
            if (modulatorOrderKey(it->second.infos[(size_t)i]) == row.second)
                return modulatorRowHeight(row.first, i);
    return 0;
}

juce::String TimelineAutomationLanes::heightKeysText() const {
    const auto text = [this](const char* action, const juce::KeyPress& fallback) {
        const auto key = shortcuts_ != nullptr ? shortcuts_->getBinding(action) : fallback;
        return key.isValid() ? key.getTextDescriptionWithIcons() : juce::String("unbound");
    };
    return "Keys on the row: " + text("timelineIncreaseTrackHeight", kIncreaseHeightKey) + " taller, " +
           text("timelineDecreaseTrackHeight", kDecreaseHeightKey) + " shorter, " +
           text("timelineResetTrackHeight", kResetHeightKey) + " default.";
}

// One strip per row, on its bottom edge (past the row's edit tray, where the next row starts). `name` is what the
// screen reader and the tooltip call the row.
void TimelineAutomationLanes::placeHeightHandle(const RowKey& row, const juce::String& name, int rowBottom, int width,
                                                bool visible) {
    auto& slot = heightHandles_[row];
    if (slot == nullptr) {
        slot = std::make_unique<EdgeResizeHandle>(EdgeResizeHandle::Axis::Vertical);
        slot->setComponentID(row.second.isEmpty() ? "laneHeightHandle" : "modulatorHeightHandle");
        slot->onDragStarted = [this, row] { beginRowHeightDrag(row); };
        slot->onDragged = [this, row](int delta) { dragRowHeight(row, delta); };
        slot->onDragEnded = [this, row] { endRowHeightDrag(row); };
        slot->onResetRequested = [this, row] { stepRowHeight(row, 0); };
        if (row.second.isNotEmpty())
            slot->yieldsTo = [this, row, strip = slot.get()](juce::Point<int> p) {
                return controlTakesClick(row, p + strip->getPosition());
            };
        headerParent_.addAndMakeVisible(*slot);
    }
    slot->setTitle("Resize " + name);
    slot->setTooltip("Drag to resize the " + name + " only; double-click for the default height. " + heightKeysText() +
                     (row.second.isEmpty() ? "" : " Left goes to the smallest height, Right back."));
    slot->setVisible(visible);
    slot->setBounds(placingLeft_, rowBottom - kHeightHandleThickness, width, kHeightHandleThickness);
    slot->toFront(false);
}

// The handles of a lane's row and of each of its modulator rows, placed after the rows themselves. The lowest row of a
// track's last lane block shares its bottom edge with the track's own resize strip, so its strip sits just above it:
// one row edge, then the track edge, never two strips on one line.
void TimelineAutomationLanes::placeLaneHeightHandles(const synth::AutomationLane& lane, int laneY, bool lastBlock,
                                                     bool visible, int width) {
    const auto laneName = laneParameterName(lane, host_);
    const int count = modulatorCount(lane.id);
    const int shift = lastBlock ? kHeightHandleThickness : 0;
    const int laneBottom = laneY + laneRowHeight(lane.id) + trayExtentOf(lane.id);
    placeHeightHandle({lane.id, {}}, laneName + " lane", laneBottom - (count == 0 ? shift : 0), width, visible);
    for (int i = 0; i < count; ++i) {
        const auto* row = modulatorRowFor(lane.id, i);
        const int bottom = row->getBottom() + trayExtentOf(lane.id, i) - (i == count - 1 ? shift : 0);
        placeHeightHandle({lane.id, modulatorOrderKey(row->getInfo())},
                          synth::modJoin(row->getInfo().sourceTitle, row->getInfo().sourceOutput) + " mod lane on " +
                              synth::modJoin(row->getInfo().targetTitle, laneName),
                          bottom, width, visible);
    }
    pruneHeightHandles(lane.id);
}

// Drops the strips of the lane's modulator rows that are gone (a routing removed, or re-keyed by Change source).
void TimelineAutomationLanes::pruneHeightHandles(synth::LaneId lane) {
    std::set<juce::String> keys;
    const auto it = modulators_.find(lane);
    if (it != modulators_.end())
        for (const auto& info : it->second.infos)
            keys.insert(modulatorOrderKey(info));
    for (auto h = heightHandles_.lower_bound({lane, {}}); h != heightHandles_.end() && h->first.first == lane;) {
        if (h->first.second.isEmpty() || keys.count(h->first.second) > 0) {
            ++h;
            continue;
        }
        if (heightDragLane_ == lane && heightDragKey_ == h->first.second)
            heightDragLane_ = {}; // its row went mid-drag: the gesture goes with it
        h = heightHandles_.erase(h);
    }
}

void TimelineAutomationLanes::beginRowHeightDrag(const RowKey& row) {
    if (doc_ == nullptr || doc_->getLane(row.first) == nullptr)
        return;
    const double scale = std::max(rowHeightScale(row), smallestHeightScale(row));
    const int full = rowFullHeight(row);
    heightDragLane_ = row.first;
    heightDragKey_ = row.second;
    heightDragStartScale_ = scale;
    heightDragStartPx_ = std::max(1, full);
    heightDragScale_ = scale;
}

// Previews only: a doc write per mouse move would republish the audio snapshot and dirty the project every pixel.
void TimelineAutomationLanes::dragRowHeight(const RowKey& row, int deltaPx) {
    if (!(row.first == heightDragLane_) || row.second != heightDragKey_)
        return;
    heightDragScale_ =
        std::clamp(heightDragStartScale_ * (double)(heightDragStartPx_ + deltaPx) / (double)heightDragStartPx_,
                   smallestHeightScale(row), synth::AutomationLane::kMaxHeightScale);
    if (onLayoutChanged)
        onLayoutChanged();
}

void TimelineAutomationLanes::endRowHeightDrag(const RowKey& row) {
    if (!(row.first == heightDragLane_) || row.second != heightDragKey_)
        return;
    // One undo step, and the preview already shows it, so it eases nothing. A drag back to where it started writes
    // nothing.
    if (doc_ != nullptr && heightDragScale_ != heightDragStartScale_) {
        const double scale = heightScaleToStore(row, heightDragScale_);
        shownHeightScales_[row] = scale;
        commitRowHeight(row, scale);
    }
    heightDragLane_ = {};
    heightDragKey_ = {};
    if (onLayoutChanged)
        onLayoutChanged(); // also when the doc did not change (a drag back to where it started)
}

// Run once per doc change, after the rows are synced: a row whose height scale the doc now holds differently from the
// last layout (a key step, a double-click reset, an undo or redo) eases there on the block clock, from where it is
// drawn now, instead of jumping. A drag's own preview and its commit never ease (the preview already shows it), and a
// project load, Reduce Motion, Animations Off or an off-screen timeline land at once.
void TimelineAutomationLanes::noteRowHeightChanges() {
    const bool loaded =
        doc_->getReplaceCount() != heightReplaceCountSeen_ && (undo_ == nullptr || !undo_->isRestoring());
    heightReplaceCountSeen_ = doc_->getReplaceCount();
    const bool animate = canAnimateBlocks() && !loaded;
    std::map<RowKey, double> now;
    for (const auto& [lane, entry] : modulators_) {
        const auto* l = doc_->getLane(lane);
        if (l == nullptr)
            continue;
        now[{lane, {}}] = l->heightScale;
        for (const auto& info : entry.infos) {
            const RowKey row{lane, modulatorOrderKey(info)};
            now[row] = l->modulatorRowScale(row.second);
            if (!drawnAtSmallest(row, now[row]))
                openScales_[info.key()] = now[row]; // what Right goes back to
        }
    }
    bool started = false;
    for (const auto& [row, scale] : now) {
        const auto shown = shownHeightScales_.find(row);
        if (shown == shownHeightScales_.end() || shown->second == scale)
            continue;
        const auto running = heightTweens_.find(row);
        // Between the heights as drawn: a stored scale under the smallest drawn one would hold the row still at first.
        const auto least = (float)smallestHeightScale(row);
        const float drawn =
            std::max(least, running != heightTweens_.end() ? running->second.now : (float)shown->second);
        const float target = std::max(least, (float)scale);
        if (animate && std::abs(drawn - target) > 1e-6f) {
            heightTweens_[row] = {drawn, target, drawn};
            started = true;
        } else {
            heightTweens_.erase(row);
        }
    }
    for (auto it = heightTweens_.begin(); it != heightTweens_.end();)
        it = now.count(it->first) == 0 ? heightTweens_.erase(it) : std::next(it);
    shownHeightScales_ = now;
    if (started)
        startBlockMotion();
}

bool TimelineAutomationLanes::stepRowHeight(const RowKey& row, int direction) {
    if (doc_ == nullptr || doc_->getLane(row.first) == nullptr)
        return false;
    if (direction == 0)
        return commitRowHeight(row, 1.0);
    const double current = std::max(storedHeightScale(row), smallestHeightScale(row));
    const double scale = direction > 0 ? current * kLaneHeightStepFactor : current / kLaneHeightStepFactor;
    return commitRowHeight(row, heightScaleToStore(row, scale));
}

bool TimelineAutomationLanes::stepLaneHeight(synth::LaneId lane, int direction) {
    return stepRowHeight({lane, {}}, direction);
}

// Taller / Shorter / Default (the track row's keys, rebindable) act on the focused lane header or modulator row only.
bool TimelineAutomationLanes::handleRowHeightKey(const RowKey& row, const juce::KeyPress& key) {
    const auto matches = [this, &key](const char* action, const juce::KeyPress& fallback) {
        return shortcuts_ == nullptr ? key == fallback
                                     : ShortcutManager::keyPressMatches(shortcuts_->getBinding(action), key);
    };
    int step = 2; // none
    if (matches("timelineIncreaseTrackHeight", kIncreaseHeightKey))
        step = 1;
    else if (matches("timelineDecreaseTrackHeight", kDecreaseHeightKey))
        step = -1;
    else if (matches("timelineResetTrackHeight", kResetHeightKey))
        step = 0;
    if (step == 2)
        return false;
    stepRowHeight(row, step);
    return true;
}

bool TimelineAutomationLanes::handleLaneHeightKey(synth::LaneId lane, const juce::KeyPress& key) {
    return handleRowHeightKey({lane, {}}, key);
}

} // namespace synth::ui
