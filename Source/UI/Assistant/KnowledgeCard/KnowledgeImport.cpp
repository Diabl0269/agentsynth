#include "UI/Assistant/KnowledgeCard/KnowledgeImport.h"
#include "AI/KnowledgeNotesFile.h"

namespace synth::ui {

namespace {

// "Added 5 notes, skipped 3 you have": one line that fits the card's toast. With several things to tell, each is short.
juce::String messageFor(const knowledge::NotesFile& file, const KnowledgeStore::ImportResult& result) {
    const int added = result.addedIds.size();
    if (added == 0 && result.noRoom > 0)
        return "Your list is full (" + juce::String(KnowledgeStore::kMaxGlobalNotes) + " notes)";
    if (added == 0)
        return result.alreadyHere == 1 ? juce::String("You already have that note")
                                       : "You already have all " + juce::String(result.alreadyHere) + " notes";

    struct Extra {
        int count;
        juce::String alone, among;
    };
    const auto n = [](int count) { return juce::String(count); };
    juce::StringArray alone, among;
    for (const auto& extra : {
             Extra{result.alreadyHere, "skipped " + n(result.alreadyHere) + " you have",
                   "skipped " + n(result.alreadyHere)},
             Extra{result.noRoom, "no room for " + n(result.noRoom), "no room " + n(result.noRoom)},
             Extra{file.cutShort, "cut " + n(file.cutShort) + " to fit", "cut " + n(file.cutShort)},
             Extra{file.unreadable, n(file.unreadable) + " had no words", "empty " + n(file.unreadable)},
         })
        if (extra.count > 0) {
            alone.add(extra.alone);
            among.add(extra.among);
        }
    if (alone.size() > 1)
        return "Added " + n(added) + ", " + among.joinIntoString(", ");
    return "Added " + n(added) + (added == 1 ? " note" : " notes") + (alone.isEmpty() ? "" : ", " + alone[0]);
}

} // namespace

KnowledgeImportOutcome importKnowledgeFile(KnowledgeStore& store, const juce::File& file) {
    const auto read = knowledge::readNotesFile(file);
    if (!read.ok())
        return {{}, read.error, true};
    const auto result = store.importNotes(read.notes);
    return {result.addedIds, messageFor(read, result), result.noRoom + read.cutShort + read.unreadable > 0};
}

KnowledgeImportSeams& knowledgeImportSeams() {
    static KnowledgeImportSeams seams;
    return seams;
}

void requestKnowledgeImport(std::unique_ptr<juce::FileChooser>& chooser,
                            std::function<void(const juce::File&)> onFile) {
    auto picked = [onFile = std::move(onFile)](const juce::File& file) {
        if (file != juce::File{})
            onFile(file);
    };
    if (knowledgeImportSeams().prompt) {
        knowledgeImportSeams().prompt(picked);
        return;
    }
    chooser = std::make_unique<juce::FileChooser>(
        "Import notes", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.json");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [picked](const juce::FileChooser& fc) { picked(fc.getResult()); });
}

} // namespace synth::ui
