// ShapeToolKeys.cpp -- which key picks which tool of the shape window.
#include "ShapeToolKeys.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/AppShortcutRelay.h"
#include <algorithm>

namespace synth::ui {

juce::String ShapeToolKeys::actionId(ShapeTool tool) {
    return "shapeEditorTool" + juce::String(tool ? drawShapeName(*tool) : "Select");
}

juce::KeyPress ShapeToolKeys::defaultKey(ShapeTool tool) {
    // Select takes the timeline's Select digit; the pens follow in flyout order, with no Shift because nothing else
    // in this window reads a digit.
    int digit = 1;
    if (tool)
        digit = 2 + (int)std::distance(kWindowDrawShapes.begin(),
                                       std::find(kWindowDrawShapes.begin(), kWindowDrawShapes.end(), *tool));
    return juce::KeyPress('0' + digit, juce::ModifierKeys::noModifiers, 0);
}

const ShortcutManager* ShapeToolKeys::shortcuts() const {
    return override_ != nullptr ? override_ : shortcutsReachableFrom(anchor_.getComponent());
}

bool ShapeToolKeys::isKeyFor(ShapeTool tool, const juce::KeyPress& key) const {
    const auto* table = shortcuts();
    const auto binding = table != nullptr ? table->getBinding(actionId(tool)) : defaultKey(tool);
    return binding.isValid() && ShortcutManager::keyPressMatches(binding, key);
}

std::optional<ShapeTool> ShapeToolKeys::toolFor(const juce::KeyPress& key) const {
    if (isKeyFor(std::nullopt, key))
        return ShapeTool{};
    for (const auto shape : kWindowDrawShapes)
        if (isKeyFor(shape, key))
            return ShapeTool{shape};
    return std::nullopt;
}

juce::String ShapeToolKeys::hint(ShapeTool tool) const {
    return shortcutHintFor(shortcuts(), actionId(tool), defaultKey(tool));
}

} // namespace synth::ui
