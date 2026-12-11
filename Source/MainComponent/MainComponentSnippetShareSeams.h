#pragma once

#include <functional>
#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth {

/** Test/automation seams for a snippet's Export... and Import.... When set, each REPLACES the real async
 *  juce::FileChooser and answers with the file to use (same idiom as MidiExportSeams); never call onFile to cancel. */
struct SnippetShareSeams {
    std::function<void(const juce::String& suggestedName, std::function<void(const juce::File&)> onFile)> exportPrompt;
    std::function<void(std::function<void(const juce::File&)> onFile)> importPrompt;
};

/** The one set of seams; production never sets it. */
SnippetShareSeams& snippetShareSeams();

/** Asks where to write snippet `name` (`chooser` keeps the dialog alive) and copies its file there; `report` gets the
 * result. */
void requestSnippetExport(std::unique_ptr<juce::FileChooser>& chooser, const juce::String& name,
                          std::function<void(const juce::String&)> report);

/** Asks for a snippet file and adds it to the library once it passes the insert checks; `imported` runs after a
 *  file was added, then `report` gets the result. */
void requestSnippetImport(std::unique_ptr<juce::FileChooser>& chooser, std::function<void(const juce::String&)> report,
                          std::function<void()> imported);

} // namespace synth
