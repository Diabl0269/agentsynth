#include "FormulaPopover.h"

namespace synth::ui {

void FormulaPopover::open(FormulaSetup setup, juce::Component& trigger, juce::Component* anchor) {
    if (setup.text.isEmpty())
        setup.text = *lastUsed_;
    setup.onUse = [use = std::move(setup.onUse), lastUsed = lastUsed_](const synth::shapes::ShapeFormula& formula) {
        *lastUsed = formula.getText();
        if (use)
            use(formula);
    };
    slot_.open([&setup] { return std::make_unique<FormulaPanel>(std::move(setup)); }, trigger.getScreenBounds(), anchor,
               {.trigger = &trigger});
}

} // namespace synth::ui
