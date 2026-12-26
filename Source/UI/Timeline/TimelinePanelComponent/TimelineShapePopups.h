#pragma once

// TimelineShapePopups.h -- what the timeline's Draw pen can have open: its shape list and the formula box behind the
// list's last row. TimelinePanelComponent holds one.
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPopover.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"

namespace synth::ui {

struct TimelineShapePopups {
    PopoverSlot flyoutSlot;
    juce::Component::SafePointer<DrawShapeFlyout> flyout; // the open list (or the test hook's)
    FormulaPopover formula;
};

} // namespace synth::ui
