#pragma once

// FormulaPopover.h -- the formula box as an opener owns it: one at a time, starting from the formula it last used.
#include "FormulaPanel.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

class FormulaPopover {
public:
    /** Opens the box pointing at `trigger`, which gets the keys back on Escape; closes it when it is open. An empty
     *  `setup.text` starts from the formula last used here. `anchor` as for launchPopover. */
    void open(FormulaSetup setup, juce::Component& trigger, juce::Component* anchor);
    bool isOpen() const { return slot_.isOpen(); }

private:
    PopoverSlot slot_;
    std::shared_ptr<juce::String> lastUsed_ = std::make_shared<juce::String>();
};

} // namespace synth::ui
