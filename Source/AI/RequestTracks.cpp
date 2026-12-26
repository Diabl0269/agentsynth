#include "RequestTracks.h"
#include "PlanRevert/PlanPlacement.h"

#include <algorithm>
#include <optional>

namespace synth::requesttracks {

namespace {

enum class Part { bass, drums, pad, lead, stab };

bool isWordChar(juce::juce_wchar c) { return juce::CharacterFunctions::isLetterOrDigit(c); }

// Where `name` starts in `text` as its own word(s) at or after `from`; -1 when it does not.
int findName(const juce::String& text, const juce::String& name, int from) {
    for (;;) {
        const int at = text.indexOfIgnoreCase(from, name);
        if (at < 0)
            return -1;
        const int end = at + name.length();
        if ((at == 0 || !isWordChar(text[at - 1])) && (end >= text.length() || !isWordChar(text[end])))
            return at;
        from = at + 1;
    }
}

juce::StringArray wordsOf(const juce::String& text) {
    juce::String clean;
    for (auto c : text.toLowerCase())
        clean += isWordChar(c) ? juce::String::charToString(c) : juce::String(" ");
    auto words = juce::StringArray::fromTokens(clean, " ", {});
    words.removeEmptyStrings();
    return words;
}

// Whole words only. planplace::roleOfName reads a track's name, where "Percussion" and "Keys" are parts; in a sentence
// the same reading would take "50 percent" for drums and "change the key" for chords.
std::optional<Part> partOfWord(const juce::String& word) {
    if (word == "bass" || word == "bassline")
        return Part::bass;
    if (word == "drum" || word == "drums")
        return Part::drums;
    if (word == "pad" || word == "pads")
        return Part::pad;
    if (word == "lead" || word == "leads")
        return Part::lead;
    if (word == "stab" || word == "stabs")
        return Part::stab;
    return std::nullopt;
}

planplace::Role roleOf(Part part) {
    switch (part) {
    case Part::bass:
        return planplace::Role::bass;
    case Part::drums:
        return planplace::Role::drums;
    case Part::pad:
        return planplace::Role::pad;
    case Part::lead:
        return planplace::Role::lead;
    case Part::stab:
        break;
    }
    return planplace::Role::chords;
}

// Every word of the name counts, so "Lead Pad" fits both and leaves "the pad" open beside a "Dark Pad". A drum word
// settles it alone: "Bass drum" is no bass. Stabs share their role with pianos and chords, so there the word decides.
bool fits(const juce::String& name, Part part) {
    const auto words = wordsOf(name);
    const auto isStab = [](const juce::String& word) { return partOfWord(word) == Part::stab; };
    if (part == Part::stab)
        return std::any_of(words.begin(), words.end(), isStab);
    if (planplace::roleOfName(name) == planplace::Role::drums)
        return part == Part::drums;
    return std::any_of(words.begin(), words.end(),
                       [part](const juce::String& word) { return planplace::roleOfName(word) == roleOf(part); });
}

std::set<Part> partsIn(const juce::String& text) {
    std::set<Part> parts;
    const auto words = wordsOf(text);
    for (int i = 0; i < words.size(); ++i) {
        const auto part = partOfWord(words[i]);
        const bool bassDrum = words[i] == "bass" && partOfWord(words[i + 1]) == Part::drums;
        if (part.has_value() && !bassDrum)
            parts.insert(*part);
    }
    return parts;
}

// Longest names first, so "Bass" does not break up "Reese Bass" before it is found.
juce::String withoutNames(juce::String text, const std::vector<Track>& tracks) {
    std::vector<juce::String> names;
    for (const auto& track : tracks)
        if (track.name.trim().isNotEmpty())
            names.push_back(track.name.trim());
    std::sort(names.begin(), names.end(),
              [](const juce::String& a, const juce::String& b) { return a.length() > b.length(); });
    for (const auto& name : names)
        for (int at = findName(text, name, 0); at >= 0; at = findName(text, name, at + 1))
            text = text.replaceSection(at, name.length(), " ");
    return text;
}

// Takes a block the chat put before the user's words out of `text` and returns it; empty when there is none.
juce::String takeBlock(juce::String& text, const juce::String& header, const juce::String& end) {
    if (!text.startsWith(header))
        return {};
    const int at = text.indexOf("\n" + end + "\n");
    if (at < 0)
        return {};
    const auto block = text.substring(0, at);
    text = text.substring(at + end.length() + 2);
    return block;
}

} // namespace

bool namesTrack(const juce::String& request, const juce::String& name) {
    const auto trimmed = name.trim();
    return trimmed.isNotEmpty() && findName(request, trimmed, 0) >= 0;
}

// The blocks nest in this order: the card replied to, the quoted words, the selection. A quote is the assistant's text;
// the reply under it is the user's.
juce::String typedWords(const juce::String& request) {
    auto text = request;
    takeBlock(text, "[Reply to earlier card: ", "[End reply context]");
    takeBlock(text, "[Song plan waiting to be built: ", "[End reply context]");
    juce::StringArray replies;
    for (const auto& line :
         juce::StringArray::fromLines(takeBlock(text, "[Replies to quoted words]", "[End quoted replies]")))
        if (line.startsWith("Reply: "))
            replies.add(line.fromFirstOccurrenceOf("Reply: ", false, false));
    takeBlock(text, "[Selected in the project]", "[End selection]");
    replies.add(text.upToLastOccurrenceOf("\n\n[Your previous plan could not be applied: ", false, false));
    return replies.joinIntoString("\n");
}

std::set<juce::String> tracksMeantByRole(const juce::String& request, const std::vector<Track>& tracks) {
    std::set<juce::String> meant;
    for (const auto part : partsIn(withoutNames(typedWords(request), tracks))) {
        std::set<juce::String> fitting;
        for (const auto& track : tracks)
            if (fits(track.name, part))
                fitting.insert(track.id);
        // A "Drums" group and the kick inside it are one answer, the group.
        std::vector<juce::String> outermost;
        for (const auto& track : tracks)
            if (fitting.count(track.id) != 0 &&
                std::none_of(track.ancestors.begin(), track.ancestors.end(),
                             [&fitting](const juce::String& id) { return fitting.count(id) != 0; }))
                outermost.push_back(track.id);
        if (outermost.size() == 1)
            meant.insert(outermost.front());
    }
    return meant;
}

} // namespace synth::requesttracks
