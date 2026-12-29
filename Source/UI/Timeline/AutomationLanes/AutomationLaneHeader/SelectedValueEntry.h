#pragma once

#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/LaneValueReadout.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"

// The value box of a row's selected points: pressing the row's value slot opens it there, so it works with the points
// scrolled out of view. Shared by the automation lane header and a modulator row. Message thread only.
namespace synth::ui {

class SelectedValueEntry {
public:
    // `row` holds `readout`, and both outlive this.
    SelectedValueEntry(juce::Component& row, LaneValueReadout& readout);

    /** The selection's typed edit, asked when the slot is pressed. */
    std::function<std::optional<LaneTypedEdit>()> begin;

    void open();
    PointValueField& getFieldForTest() noexcept { return field_; }

private:
    LaneValueReadout& readout_;
    PointValueField field_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SelectedValueEntry)
};

} // namespace synth::ui
