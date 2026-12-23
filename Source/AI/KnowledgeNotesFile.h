#pragma once

// KnowledgeNotesFile.h -- reads a notes file: a small JSON text file listing notes for the Knowledge card, each with an
// optional reason (docs/ai/knowledge.md "A notes file"):
//   {"notes": [{"text": "Slow, dark pads", "why": "The pads in your last songs open slowly"}, {"text": "No
//   distortion"}]}
// The list may also stand alone, and an entry may be just its words.
#include "AI/KnowledgeNote.h"
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::knowledge {

constexpr int kMaxNotesFileBytes = 1024 * 1024; // a longer file is not a list of short notes

struct NotesFile {
    std::vector<Note> notes; // text and why are set; the store decides the rest
    int cutShort = 0;        // notes longer than kMaxNoteChars, kept up to there
    int unreadable = 0;      // entries with no words
    juce::String error;      // plain words when the file is no notes file, else empty

    bool ok() const noexcept { return error.isEmpty(); }
};

NotesFile parseNotesFile(const juce::String& json);
NotesFile readNotesFile(const juce::File& file);

} // namespace synth::knowledge
