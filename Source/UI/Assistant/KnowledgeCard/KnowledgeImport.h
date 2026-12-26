#pragma once

// KnowledgeImport.h -- the Knowledge card's Import...: asks for a notes file, puts its notes in the store as one undo
// step and says in one short line what happened. docs/ai/knowledge.md.
#include "AI/KnowledgeStore.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

struct KnowledgeImportOutcome {
    juce::StringArray addedIds;
    juce::String message;
    bool warning = false; // nothing could be read, or some of it was left out or cut
};

KnowledgeImportOutcome importKnowledgeFile(KnowledgeStore& store, const juce::File& file);

/** Asks for a notes file (`chooser` keeps the dialog alive) and calls `onFile` with it; a cancel calls nothing. */
void requestKnowledgeImport(std::unique_ptr<juce::FileChooser>& chooser, std::function<void(const juce::File&)> onFile);

/** Test and test-mode seam: when set, `prompt` replaces the file dialog and answers with the file to use. */
struct KnowledgeImportSeams {
    std::function<void(std::function<void(const juce::File&)> onFile)> prompt;
};
KnowledgeImportSeams& knowledgeImportSeams();

} // namespace synth::ui
