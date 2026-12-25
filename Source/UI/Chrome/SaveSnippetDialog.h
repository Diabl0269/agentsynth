#pragma once

// The "Save Snippet" window: the name field and, when the selection holds the user's own recordings, the
// "Include recordings" switch (on by default).

#include "SnippetManager/SnippetSounds.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

inline constexpr const char* kIncludeRecordingsId = "includeRecordingsSwitch";

struct SaveSnippetWindow {
    std::unique_ptr<juce::AlertWindow> window;
    std::unique_ptr<juce::ToggleButton> includeRecordings; ///< Null with no recordings; destroy after the window.

    bool wantsRecordings() const { return includeRecordings != nullptr && includeRecordings->getToggleState(); }
};

/** "Include recordings (3 files, 12 MB)", or why they cannot be included. */
juce::String includeRecordingsLabel(const SnippetRecordings& recordings);

/** The window, not yet shown: buttons answer 1 (Save) and 0 (Cancel); the name is text editor "name". */
SaveSnippetWindow buildSaveSnippetWindow(int moduleCount, const juce::String& suggestedName,
                                         const SnippetRecordings& recordings);

} // namespace synth::ui
