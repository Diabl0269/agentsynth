#pragma once

// FormulaPopover.h -- the "Draw or type" box as an opener owns it: one at a time, starting from the shape it last
// used, with the pen and the grid as they were left.
#include "FormulaSetup.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

class FormulaPopover {
public:
    /** Opens the box pointing at `trigger`, which gets the keys back on Escape; closes it when it is open. An empty
     *  `setup.sketch` starts from the shape last used here. `anchor` as for launchPopover. */
    void open(FormulaSetup setup, juce::Component& trigger, juce::Component* anchor);
    bool isOpen() const { return slot_.isOpen(); }

private:
    PopoverSlot slot_;
    std::shared_ptr<FormulaBoxMemory> memory_ = std::make_shared<FormulaBoxMemory>();
};

} // namespace synth::ui
