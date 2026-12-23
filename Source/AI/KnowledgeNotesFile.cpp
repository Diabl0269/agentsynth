#include "AI/KnowledgeNotesFile.h"

namespace synth::knowledge {

namespace {
NotesFile failed(const char* error) {
    NotesFile result;
    result.error = error;
    return result;
}
} // namespace

NotesFile parseNotesFile(const juce::String& json) {
    juce::var root;
    if (juce::JSON::parse(json, root).failed())
        return failed("That file isn't a list of notes");
    const auto list = root.isArray() ? root : root.getProperty("notes", {});
    const auto* entries = list.getArray();
    if (entries == nullptr)
        return failed("That file isn't a list of notes");

    NotesFile result;
    for (const auto& entry : *entries) {
        const auto words = entry.isObject() ? entry.getProperty("text", {}) : entry;
        Note note;
        if (words.isString())
            note.text = cleanNoteText(words.toString());
        if (note.text.isEmpty()) {
            ++result.unreadable;
            continue;
        }
        if (words.toString().trim().length() > kMaxNoteChars && note.text.length() >= kMaxNoteChars - 1)
            ++result.cutShort;
        if (entry.isObject())
            note.why = cleanWhy(entry.getProperty("why", {}).toString());
        result.notes.push_back(std::move(note));
    }
    if (result.notes.empty())
        return failed("That file has no notes in it");
    return result;
}

NotesFile readNotesFile(const juce::File& file) {
    if (!file.existsAsFile())
        return failed("That file can't be read");
    if (file.getSize() > kMaxNotesFileBytes)
        return failed("That file is too big for a list of notes");
    return parseNotesFile(file.loadFileAsString());
}

} // namespace synth::knowledge
