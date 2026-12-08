#include "AI/KnowledgeNote.h"

namespace synth::knowledge {

namespace {
constexpr int kMaxUtf16Units = 120; // the service's limit on one line

int utf16Units(juce::juce_wchar c) { return c > 0xFFFF ? 2 : 1; }
} // namespace

juce::String cleanNoteText(const juce::String& text) {
    // Line ends become one "\n"; each line is trimmed and blank lines are dropped, so a note is its lines
    // and nothing else (the card shows them as typed).
    juce::StringArray lines;
    for (const auto& line : juce::StringArray::fromLines(text))
        if (const auto trimmed = line.trim(); trimmed.isNotEmpty())
            lines.add(trimmed);
    auto clean = lines.joinIntoString("\n").trim();
    if (clean.length() > kMaxNoteChars)
        clean = clean.substring(0, kMaxNoteChars).trim();
    return clean;
}

juce::String lineForRequest(const juce::String& text) {
    juce::String collapsed;
    bool lastSpace = true; // drops leading white space
    for (auto c : text) {
        const bool space = juce::CharacterFunctions::isWhitespace(c);
        if (space && lastSpace)
            continue;
        collapsed += space ? juce::juce_wchar(' ') : c;
        lastSpace = space;
    }
    collapsed = collapsed.trim();

    juce::String out;
    int units = 0;
    for (auto c : collapsed) {
        units += utf16Units(c);
        if (units > kMaxUtf16Units)
            break;
        out += c;
    }
    return out.trim();
}

juce::StringArray linesToSend(const State& state) {
    juce::StringArray lines;
    if (!state.masterOn || !state.songOn)
        return lines;
    for (const auto& note : state.notes) {
        if (!note.enabled)
            continue; // every note in the list applies to the open song: another song's notes are not in it
        const auto line = lineForRequest(note.text);
        if (line.isEmpty())
            continue;
        lines.add(line);
        if (lines.size() == kMaxSentNotes)
            break;
    }
    return lines;
}

int wordCount(const juce::StringArray& lines) {
    int words = 0;
    for (const auto& line : lines) {
        juce::StringArray parts;
        parts.addTokens(line, " ", "");
        parts.removeEmptyStrings();
        words += parts.size();
    }
    return words;
}

juce::var noteToVar(const Note& note) {
    auto* obj = new juce::DynamicObject();
    obj->setProperty("id", note.id);
    obj->setProperty("text", note.text);
    obj->setProperty("enabled", note.enabled);
    obj->setProperty("source", note.source == Source::Learned ? "learned" : "you");
    return juce::var(obj);
}

bool noteFromVar(const juce::var& v, Reach reach, Note& out) {
    if (!v.isObject())
        return false;
    const auto text = cleanNoteText(v.getProperty("text", {}).toString());
    if (text.isEmpty())
        return false;
    Note note;
    note.id = v.getProperty("id", {}).toString();
    if (note.id.isEmpty())
        note.id = juce::Uuid().toString();
    note.text = text;
    note.enabled = !v.hasProperty("enabled") || static_cast<bool>(v.getProperty("enabled", true));
    note.reach = reach;
    note.source = v.getProperty("source", {}).toString() == "learned" ? Source::Learned : Source::FromYou;
    out = std::move(note);
    return true;
}

juce::String summaryLine(const State& state) {
    const auto lines = linesToSend(state);
    const int words = wordCount(lines);
    const juce::String tail = " Nothing else leaves your computer.";
    if (lines.isEmpty())
        return "Sent with each request: no notes." + tail;
    const juce::String notes =
        lines.size() == 1 ? juce::String("the 1 note") : "the " + juce::String(lines.size()) + " notes";
    return "Sent with each request: " + notes + " switched on that " + (lines.size() == 1 ? "applies" : "apply") +
           " to this song, about " + juce::String(words) + (words == 1 ? " word." : " words.") + tail;
}

} // namespace synth::knowledge
