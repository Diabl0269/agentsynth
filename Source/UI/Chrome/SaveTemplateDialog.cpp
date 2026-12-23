// SaveTemplateDialog.cpp -- the Save as Template window's contents. The switch is a custom component without a name:
// AlertWindow would draw the name as a heading above it, repeating its label.
#include "UI/Chrome/SaveTemplateDialog.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

namespace synth::ui {

namespace {
constexpr int kTemplateToggleRowWidth = 340;
constexpr int kTemplateToggleRowHeight = 24;
} // namespace

SaveTemplateWindow buildSaveTemplateWindow(const juce::String& suggestedName) {
    SaveTemplateWindow built;
    built.window = std::make_unique<juce::AlertWindow>(
        "Save as Template", "New projects can start from this template:", juce::AlertWindow::NoIcon);
    auto& window = *built.window;
    window.addTextEditor("name", suggestedName, "Template name:");
    built.keepClips = std::make_unique<juce::ToggleButton>();
    auto& toggle = *built.keepClips;
    toggle.setButtonText("Keep clips and recordings");
    toggle.getProperties().set(synth::ui::kSwitchToggleProperty, true);
    toggle.setComponentID(kKeepClipsId);
    toggle.setTitle(toggle.getButtonText());
    toggle.setTooltip("Off: the template keeps tracks, channels, tempo and settings, and no clips. On: clips and the "
                      "audio files they play are copied into the template too.");
    toggle.setToggleState(false, juce::dontSendNotification);
    toggle.setSize(kTemplateToggleRowWidth, kTemplateToggleRowHeight);
    window.addCustomComponent(&toggle);
    window.addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window.addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    return built;
}

} // namespace synth::ui
