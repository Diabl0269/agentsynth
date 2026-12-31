#pragma once

// The lane grid of a card plan as data: which cells each lane packs, where every cell sits, and where they would sit
// after a hypothetical move of one cell. Pure functions of the plan (no widgets), so the Edit Layout drag preview, the
// layout reorder and the tests ask the same code the live card lays out with (CardBodyLanes.cpp).
// docs/layout/module-card-layout.md#lane-presentation.

#include "UI/Graph/CardBody/CardBodyLaneGeometry.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include <functional>
#include <vector>

namespace synth::cardbody {

/** One cell a lane packs now, by plan item index. */
struct LanePackedCell {
    std::vector<int> members; ///< The swap group's members, or the one control.
    int sync = -1;            ///< The Sync button at the end of its caption, or -1 (also when it stands on the title).
};

/** The cells plan section `section` packs now, in order: a view, an empty cell and a control a condition hides take no
 *  room and are left out. */
std::vector<LanePackedCell> packedLaneCells(const CardBodyPlan& plan, int section);

/** A cell's place in a view of the grid, in card pixels across and from the grid's top down. */
struct LaneCellView {
    std::vector<juce::String> paramIds; ///< Every member's parameter id, in layout order.
    int section = -1;                   ///< The plan section (lane) it stands in.
    int lane = 0;                       ///< The lane's place in the grid (the Out lane last).
    int column = 0;
    int row = 0;
    juce::Rectangle<int> packed; ///< Before its nudge.
    juce::Rectangle<int> rect;   ///< After its stored nudge as written; the card cuts it with clampFreeNudge.
};

/** A lane's own drawn parts, from the grid's top down; empty for the ones it has not (lane 0's divider). */
struct LaneChromeRects {
    juce::Rectangle<int> divider;
    juce::Rectangle<int> header;
    juce::Rectangle<int> titleRule;
    juce::Rectangle<int> titleSync; ///< The Sync button on the title (laneTitleSyncOf).
    juce::Rectangle<int> titleKey;  ///< The Song key switch on the title (CardBodyPlan::Section::titlePitchKey).
};

struct LaneGridView {
    std::vector<LaneCellView> cells;
    std::vector<juce::Rectangle<int>> slots; ///< Each lane's slot, in grid order.
    std::vector<int> laneSections;           ///< The plan section of each lane, in grid order (empty lanes too).
    std::vector<LaneChromeRects> chrome;     ///< Each lane's divider, title and rule, in grid order.
    int titleBand = 0;
    int band = 0;
    int cardWidth = 0;
};

/** The grid of `plan`'s lane sections laid out in a card whose content is `contentWidth` wide; empty without lanes. */
LaneGridView laneGridView(const CardBodyPlan& plan, int contentWidth);

/** What dropping a cell on a lane slot would do. */
struct LanePreview {
    bool valid = false;  ///< False when the cell, the lane or the slot is not one a drop may use.
    bool widens = false; ///< The lanes would need more than the card has: the card grows to `view.cardWidth`.
    LaneGridView view;   ///< The whole grid after the move, the moved cell without a nudge.
    juce::Rectangle<int> moved;
};

/** How much wider than its share a lane is drawn while a drag from another lane hovers it. */
inline constexpr int kLaneHoverRoom = 32;

/** The grid as it would be after moving the cell of `movedParamId` (with its Sync button and swap group) into plan
 *  section `targetSection` at `visibleSlot` (counted among the cells that lane packs, the moved cell not counted),
 *  in a card whose content is `contentWidth` wide now; the card only ever widens. A control enters the Out lane only
 *  as a small knob; the Out lane itself never moves, but its cells may leave it (drawn at their own size again).
 *  `hoverRoom` only draws the target lane wider: `widens` and the arrangement ignore it. `fitCardWidth`, when set,
 * turns the width the lanes need into the width the drop leaves the card at (its width step), so the preview is the
 * commit. */
LanePreview previewLaneMove(const CardBodyPlan& plan, const juce::String& movedParamId, int targetSection,
                            int visibleSlot, int contentWidth, int hoverRoom = 0,
                            const std::function<int(int)>& fitCardWidth = {});

} // namespace synth::cardbody
