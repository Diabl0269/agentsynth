#pragma once

// KnowledgeNote.h -- one short plain-words note the assistant reads with each request, and the limits that go with
// it (docs/ai/knowledge.md). The text is a plain juce::String that may hold new lines: the card edits and shows it as
// typed, and a request collapses them (lineForRequest).
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::knowledge {

constexpr int kMaxSentNotes = 8;   // at most this many notes ride with one request
constexpr int kMaxNoteChars = 120; // a note is 1 to this many characters
constexpr int kMaxWhyChars = 200;  // a reason is at most this many

/** Where a note applies: every song, or only the project it was written in. */
enum class Reach { Everywhere, ThisSong };

/** Where it came from: the user wrote it ("From you"), the assistant learned it ("Learned"; nothing creates one yet,
 * the value exists so the badge and the file do), or it was read from a notes file ("Imported"). A Learned or Imported
 * note becomes From you once the user edits it. */
enum class Source { FromYou, Learned, Imported };

struct Note {
    juce::String id; // stable for the life of the note, never shown
    juce::String text;
    bool enabled = true;
    Reach reach = Reach::Everywhere;
    Source source = Source::FromYou;
    juce::String why; // the fact the note rests on, one line, may be empty; shown on the card, never sent

    bool operator==(const Note& o) const noexcept {
        return id == o.id && text == o.text && enabled == o.enabled && reach == o.reach && source == o.source &&
               why == o.why;
    }
    bool operator!=(const Note& o) const noexcept { return !(*this == o); }
};

/** The whole of what the card shows and the undo steps swap: the list (global and this song's notes in the order the
 *  card lists them) and the two switches. */
struct State {
    std::vector<Note> notes;
    bool masterOn = true; // "Use my Knowledge": off sends nothing from any song, the list stays
    bool songOn = true;   // "Use Knowledge" for this song, saved with the project

    bool operator==(const State& o) const noexcept {
        return notes == o.notes && masterOn == o.masterOn && songOn == o.songOn;
    }
    bool operator!=(const State& o) const noexcept { return !(*this == o); }
};

/** `text` with its line ends as single "\n"s (each line trimmed, no blank lines), trimmed and cut to kMaxNoteChars
 *  characters (a new line counts as one); empty when nothing is left. */
juce::String cleanNoteText(const juce::String& text);

/** A note's reason as it is kept: one line, runs of white space as one space, trimmed, cut to kMaxWhyChars. */
juce::String cleanWhy(const juce::String& why);

/** The text as the service reads it, one array entry per note: new lines and runs of spaces collapsed to one space,
 *  trimmed, and cut to the service's own limit (120 UTF-16 code units, which an emoji counts twice), never in the
 * middle of a pair. */
juce::String lineForRequest(const juce::String& text);

/** The lines a request carries (a note's words only, never its reason), in list order: notes that are on and apply to
 * this song, when both switches are on, at most kMaxSentNotes, empty lines dropped. Empty when nothing is sent (the
 * request then omits the field). */
juce::StringArray linesToSend(const State& state);

/** Words in those lines, for the card's "about W words" line. */
int wordCount(const juce::StringArray& lines);

/** The card's last line: how many notes ride with each request and about how many words, from `linesToSend`; that only
 *  the first kMaxSentNotes go when more are on, and that reasons stay here when a note has one. */
juce::String summaryLine(const State& state);

/** The note fields as JSON (no reach: the file a note lives in says it). */
juce::var noteToVar(const Note& note);
/** A note from JSON; false (and `out` untouched) unless it has a non-empty text. A missing id is minted. */
bool noteFromVar(const juce::var& v, Reach reach, Note& out);

} // namespace synth::knowledge
