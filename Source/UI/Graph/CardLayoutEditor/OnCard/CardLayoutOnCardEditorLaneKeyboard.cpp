// CardLayoutOnCardEditorLaneKeyboard.cpp -- the keys of a control on a lane card: Alt+Left and Alt+Right move it to the
// previous or next slot (across to the neighbouring lane's end or start at an edge), Alt+Up and Alt+Down to the
// previous or next slot inside its lane, Shift+Alt+arrows nudge it inside its cell and Shift+Alt+0 puts it back at its
// slot. Each is a rebindable action (ShortcutManager, "layoutEditorLane..."); a move is ONE write and one glide, focus
// stays on the control's outline, and every key says what it did through announce().
// docs/layout/module-card-layout.md#accessibility.
#include "CardLayoutOnCardEditor.h"
#include "OnCardLaneMove.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include <algorithm>
#include <utility>

namespace synth::ui {

namespace {

enum class LaneAction { Previous, Next, Up, Down, NudgeLeft, NudgeRight, NudgeUp, NudgeDown, ResetNudge };

struct LaneKey {
    const char* actionId;
    int keyCode;
    int mods;
    LaneAction action;
};

constexpr int kAlt = juce::ModifierKeys::altModifier;
constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;

// The default of each action (ShortcutManagerDefaults.cpp).
const LaneKey kLaneKeys[] = {
    {"layoutEditorLanePrevSlot", juce::KeyPress::leftKey, kAlt, LaneAction::Previous},
    {"layoutEditorLaneNextSlot", juce::KeyPress::rightKey, kAlt, LaneAction::Next},
    {"layoutEditorLaneSlotUp", juce::KeyPress::upKey, kAlt, LaneAction::Up},
    {"layoutEditorLaneSlotDown", juce::KeyPress::downKey, kAlt, LaneAction::Down},
    {"layoutEditorLaneNudgeLeft", juce::KeyPress::leftKey, kShiftAlt, LaneAction::NudgeLeft},
    {"layoutEditorLaneNudgeRight", juce::KeyPress::rightKey, kShiftAlt, LaneAction::NudgeRight},
    {"layoutEditorLaneNudgeUp", juce::KeyPress::upKey, kShiftAlt, LaneAction::NudgeUp},
    {"layoutEditorLaneNudgeDown", juce::KeyPress::downKey, kShiftAlt, LaneAction::NudgeDown},
    {"layoutEditorLaneNudgeReset", '0', kShiftAlt, LaneAction::ResetNudge},
};

struct LaneSpot {
    int section = -1;
    int slot = 0;
    int lane = 0;
};

// The cells of `lane`, and the place of the one holding `key` among them (-1 when it is in another lane).
int cellsIn(const cardbody::LaneGridView& view, int lane) {
    return (int)std::count_if(view.cells.begin(), view.cells.end(),
                              [lane](const cardbody::LaneCellView& cell) { return cell.lane == lane; });
}

int placeIn(const cardbody::LaneGridView& view, const cardbody::LaneCellView& cell) {
    int place = 0;
    for (const auto& other : view.cells) {
        if (&other == &cell)
            return place;
        place += other.lane == cell.lane ? 1 : 0;
    }
    return place;
}

// The slots to try for one step, nearest first: the next place in the lane, else (when it may cross) the end or start
// of each lane in that direction.
std::vector<LaneSpot> spotsFor(const cardbody::LaneGridView& view, const cardbody::LaneCellView& cell, int step,
                               bool crossLanes) {
    std::vector<LaneSpot> spots;
    const int place = placeIn(view, cell);
    const int count = cellsIn(view, cell.lane);
    if (step < 0 ? place > 0 : place < count - 1) {
        spots.push_back({view.laneSections[(size_t)cell.lane], place + step, cell.lane});
        return spots;
    }
    for (int lane = cell.lane + step; crossLanes && lane >= 0 && lane < (int)view.laneSections.size(); lane += step)
        spots.push_back({view.laneSections[(size_t)lane], step < 0 ? cellsIn(view, lane) : 0, lane});
    return spots;
}

} // namespace

// A lane control's own keys; false for any other key or control, which the generic keys then see.
bool CardLayoutOnCardEditor::handleLaneKey(const juce::String& key, const juce::KeyPress& press) {
    const int cell = indexOfCell(key);
    if (cell < 0 || !cells_[(size_t)cell].lane)
        return false;
    for (const auto& laneKey : kLaneKeys) {
        if (!matchesAction(press, laneKey.actionId, juce::KeyPress(laneKey.keyCode, laneKey.mods, 0)))
            continue;
        switch (laneKey.action) {
        case LaneAction::Previous:
            moveLaneByKey(key, -1, true);
            break;
        case LaneAction::Next:
            moveLaneByKey(key, 1, true);
            break;
        case LaneAction::Up:
            moveLaneByKey(key, -1, false);
            break;
        case LaneAction::Down:
            moveLaneByKey(key, 1, false);
            break;
        case LaneAction::NudgeLeft:
            nudgeLaneByKey(key, -1, 0);
            break;
        case LaneAction::NudgeRight:
            nudgeLaneByKey(key, 1, 0);
            break;
        case LaneAction::NudgeUp:
            nudgeLaneByKey(key, 0, -1);
            break;
        case LaneAction::NudgeDown:
            nudgeLaneByKey(key, 0, 1);
            break;
        case LaneAction::ResetNudge:
            resetLaneNudgeOf(key);
            break;
        }
        return true;
    }
    return false;
}

// One step to the previous (-1) or next (+1) slot: the first slot in that direction the lane grid accepts is taken as
// one write. The outline stays, so focus stays with the control.
void CardLayoutOnCardEditor::moveLaneByKey(const juce::String& key, int step, bool crossLanes) {
    flushNudge();
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    const int cell = indexOfCell(key);
    if (body == nullptr || cell < 0 || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    const auto view = laneViewNow();
    const auto* at = laneCellFor(view, key);
    if (at == nullptr)
        return;
    for (const auto& spot : spotsFor(view, *at, step, crossLanes)) {
        const auto moved = moveLaneItem(source_->currentLayout(), body->getPlan(), key, spot.section, spot.slot);
        if (!moved)
            continue;
        const auto where = laneName(spot.section, spot.lane) + ", slot " + juce::String(spot.slot + 1);
        writeLayout(*moved);
        announce(caption + " moved to " + where);
        return;
    }
    announce(caption + (step < 0 ? " has no earlier slot" : " has no later slot"));
}

} // namespace synth::ui
