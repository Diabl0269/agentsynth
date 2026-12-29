#include "UI/Library/ModuleLibraryHelpPopup.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

// In a call-out it sits on the popover's ground; pinned, it is a panel of its own with its own line.
void ModuleLibraryHelpPopup::paint(juce::Graphics& g) {
    if (synth::theme::isInPopover(*this)) {
        synth::theme::fillPopoverContent(g, *this);
        return;
    }
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat();
    const float radius = theme.metrics.cornerRadius;
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), radius, 1.0f);
}

juce::StringArray ModuleLibraryHelpPopup::shortcutLines(const ShortcutManager* manager) {
    juce::StringArray lines;
    for (const auto& entry : curatedShortcuts()) {
        const auto key = shortcutHintFor(manager, entry.actionId, entry.fallback);
        const auto label = ShortcutManager::getActionDescription(entry.actionId);
        lines.add(key.isNotEmpty() ? (label + "  -  " + key) : label);
    }
    return lines;
}

} // namespace synth::ui
