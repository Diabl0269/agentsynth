#include "FormulaPopover.h"

#include "FormulaPanel.h"

namespace synth::ui {

void FormulaPopover::open(FormulaSetup setup, juce::Component& trigger, juce::Component* anchor) {
    setup.memory = memory_;
    if (setup.keysAnchor == nullptr)
        setup.keysAnchor = anchor != nullptr ? anchor : &trigger;
    if (!setup.sketch.isUsable() && memory_->lastUsed.has_value())
        setup.sketch = *memory_->lastUsed;
    slot_.open([&setup] { return std::make_unique<FormulaPanel>(std::move(setup)); }, trigger.getScreenBounds(), anchor,
               {.trigger = &trigger});
}

} // namespace synth::ui
