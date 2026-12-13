// SaveSnippetDialog.cpp -- the Save Snippet window's contents. The switch is a custom component without a name:
// AlertWindow would draw the name as a heading above it, repeating its label.
#include "UI/Chrome/SaveSnippetDialog.h"
#include "SoundPacks/SoundPackIndex.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

namespace synth::ui {

namespace {
constexpr int kToggleRowWidth = 340;
constexpr int kToggleRowHeight = 24;
} // namespace

juce::String includeRecordingsLabel(const SnippetRecordings& recordings) {
    constexpr juce::int64 kMegabyte = 1000 * 1000;
    const auto size = recordings.bytes < kMegabyte
                          ? juce::String(juce::jmax((juce::int64)1, recordings.bytes / 1000)) + " KB"
                          : synth::soundpacks::formatPackSize(recordings.bytes);
    const auto amount = juce::String(recordings.count) + (recordings.count == 1 ? " file, " : " files, ") + size;
    if (!recordings.tooLarge())
        return "Include recordings (" + amount + ")";
    return "Recordings too large to include (" + amount + "; limit " +
           synth::soundpacks::formatPackSize(SnippetSounds::kMaxRecordingBytes) + ")";
}

SaveSnippetWindow buildSaveSnippetWindow(int moduleCount, const juce::String& suggestedName,
                                         const SnippetRecordings& recordings) {
    SaveSnippetWindow built;
    built.window = std::make_unique<juce::AlertWindow>("Save Snippet",
                                                       "Name this group of " + juce::String(moduleCount) +
                                                           (moduleCount == 1 ? " module:" : " modules:"),
                                                       juce::AlertWindow::NoIcon);
    auto& window = *built.window;
    window.addTextEditor("name", suggestedName, "Snippet name:");
    if (recordings.count > 0) {
        built.includeRecordings = std::make_unique<juce::ToggleButton>();
        auto& toggle = *built.includeRecordings;
        // Text, not a name: AlertWindow draws a custom component's name as a heading above it.
        toggle.setButtonText(includeRecordingsLabel(recordings));
        toggle.getProperties().set(synth::ui::kSwitchToggleProperty, true);
        toggle.setComponentID(kIncludeRecordingsId);
        toggle.setTitle(toggle.getButtonText());
        toggle.setTooltip("On: your recordings are copied into the snippet. Off: the dropped module says which files "
                          "it was saved with.");
        toggle.setEnabled(!recordings.tooLarge());
        toggle.setToggleState(!recordings.tooLarge(), juce::dontSendNotification);
        toggle.setSize(kToggleRowWidth, kToggleRowHeight);
        window.addCustomComponent(&toggle);
    }
    window.addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    window.addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    return built;
}

} // namespace synth::ui
