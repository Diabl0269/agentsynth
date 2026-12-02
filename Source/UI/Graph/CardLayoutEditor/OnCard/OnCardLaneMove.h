#pragma once

// Edit Layout on a lane-grid card: dropping a control on a lane slot reorders the layout (the lane packer then puts the
// cell there), and a small stored nudge moves it a few pixels inside its cell. Pure functions from a layout and the
// card's plan to a changed layout; the editor writes the result through its one undo step.
// docs/layout/module-card-layout.md#lane-presentation.

#include "Modules/CardLayout.h"
#include "UI/Graph/CardBody/CardBodyLaneGeometry.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"
#include <optional>

namespace synth::ui {

/** `layout` with the control `paramId` (and the Sync button before it, and every member of its swap group, kept
 *  together) moved into plan section `targetPlanSection` at `visibleSlot`: counted among the cells that lane packs
 *  now, the moved cell not counted, so cells a condition hides stay where they are. The cell's nudge is reset.
 *  Nullopt when nothing changes (the same slot) or the move is not allowed: the control is not a cell of a visible
 * lane, the target is not a visible lane, the Out lane takes only a single knob (a control leaving the Out lane is
 * drawn at its own size again), or the two lanes are looks of one alternative group (the card shows one at a time). An
 * emptied lane is still a target, the Out lane's included; the lane section itself never moves and stays last. */
std::optional<CardLayout> moveLaneItem(const CardLayout& layout, const CardBodyPlan& plan, const juce::String& paramId,
                                       int targetPlanSection, int visibleSlot);

/** `layout` with the nudge of the lane cell of `paramId` in plan section `planSection` set to `nudge` (each axis cut to
 *  +-`cap`; an offset of zero clears it), written on every member of a swap group. Nullopt when the control is no
 *  cell of that lane or nothing changes. The caller clamps to the cell's slack first (cardbody::clampLaneNudge). */
std::optional<CardLayout> nudgeLaneItem(const CardLayout& layout, const CardBodyPlan& plan, const juce::String& paramId,
                                        int planSection, juce::Point<int> nudge, int cap = cardbody::kLaneNudgeMax);

/** nudgeLaneItem with no offset: the cell back at its packed place. */
std::optional<CardLayout> resetLaneNudge(const CardLayout& layout, const CardBodyPlan& plan,
                                         const juce::String& paramId, int planSection);

} // namespace synth::ui
