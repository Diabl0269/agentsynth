#pragma once

// The title strip of a lane grid: which Sync button stands on a lane's title, how high the strip is, and where the
// title, that button and the rule under them go. docs/layout/module-card-layout.md#lane-presentation.

#include "UI/Graph/CardBody/CardBodyLaneGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardBody/CardBodyPlan.h"

namespace synth::cardbody {

/** The Sync button standing at the right end of lane `section`'s title (an item index), or -1. A titled lane's button
 *  that switches several controls belongs to the lane; one that switches a single control stays in its caption. */
int laneTitleSyncOf(const CardBodyPlan& plan, int section);

/** The width of a lane's Sync button, wherever it stands. */
int laneSyncWidth(const CardBodyItem& button);

/** What a centred title `titleWidth` wide needs so a button `syncWidth` wide at the lane's right end clears it. */
int laneTitleWidthWithSync(int titleWidth, int syncWidth);

/** The width of a title of `letters` letters, `titleWidth` wide in the regular weight, at the lane's left end, and the
 *  Song key switch at its right end. The same on every platform. */
int laneTitleWidthWithKey(int titleWidth, int letters);

/** Where lane `index` draws its divider, title, title button (`syncWidth` 0: none) or Song key switch (`key`) and rule:
 *  the one place the live card and the Edit Layout preview read them from. */
LaneChromeRects laneChromeRectsOf(const LaneGridPlace& place, int index, bool titled, int syncWidth, bool key = false);

} // namespace synth::cardbody
