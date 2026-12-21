#pragma once

// MainComponentProjectTemplates.h -- MainComponent's project templates: "Save as Template" (a name and "Keep clips"),
// and "New from Template" (a searchable list, then a new untitled project). Defined in MainComponentFileIO.cpp (the
// save and the load) and MainComponentAddList.cpp (the list); the rules are in docs/architecture/project-bundle.md
// "Project templates". Kept free of heavy includes: the command table and the palette include it.
#include <juce_core/juce_core.h>

class MainComponent;
namespace juce {
class Component;
}
namespace synth {
struct TemplateSaveResult;
}

struct MainComponentProjectTemplates {
    /** Asks for a name and "Keep clips", then saves the open project as a template; Replace is asked on a taken name.
     */
    static void saveAsTemplate(MainComponent& mc);
    /** Opens the searchable template list under `anchor`; a pick starts a new project from that template. */
    static void openPicker(MainComponent& mc, juce::Component& anchor, bool fromKeyboard);
    /** Starts a new untitled project from the template folder `bundle`, asking about unsaved changes first. */
    static void newFromTemplate(MainComponent& mc, const juce::File& bundle);
    /** Whether commands apply: standalone app only (a hosted plugin's document belongs to the host). */
    static bool available(const MainComponent& mc);
    /** The save itself, after the dialog; returns the result so a caller can show why it failed. */
    static synth::TemplateSaveResult saveNow(MainComponent& mc, const juce::File& dir, const juce::String& name,
                                             bool keepClips, bool replace);
};
