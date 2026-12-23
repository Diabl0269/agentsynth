#pragma once

// The "Save as Template" window: the name field and the "Keep clips" switch (off by default).

#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

inline constexpr const char* kKeepClipsId = "keepClipsSwitch";

struct SaveTemplateWindow {
    std::unique_ptr<juce::AlertWindow> window;
    std::unique_ptr<juce::ToggleButton> keepClips; ///< Destroy after the window.

    bool wantsClips() const { return keepClips != nullptr && keepClips->getToggleState(); }
};

/** The window, not yet shown: buttons answer 1 (Save) and 0 (Cancel); the name is text editor "name". */
SaveTemplateWindow buildSaveTemplateWindow(const juce::String& suggestedName);

} // namespace synth::ui
