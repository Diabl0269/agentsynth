#include "FormulaPopover.h"

#include "FormulaPanel.h"
#include "UI/Layout/PopupHost.h"

namespace synth::ui {

FormulaPopover::FormulaPopover()
    : slot_(std::make_unique<PopoverSlot>()) {}
FormulaPopover::~FormulaPopover() = default;
bool FormulaPopover::isOpen() const { return slot_->isOpen(); }

void FormulaPopover::open(FormulaSetup setup, juce::Component& trigger, juce::Component* anchor) {
    setup.memory = memory_;
    if (setup.keysAnchor == nullptr)
        setup.keysAnchor = anchor != nullptr ? anchor : &trigger;
    if (!setup.sketch.isUsable() && memory_->lastUsed.has_value())
        setup.sketch = *memory_->lastUsed;
    slot_->open([&setup] { return std::make_unique<FormulaPanel>(std::move(setup)); }, trigger.getScreenBounds(),
                anchor, {.trigger = &trigger});
}

} // namespace synth::ui
