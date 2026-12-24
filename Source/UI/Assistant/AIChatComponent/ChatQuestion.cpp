#include "ChatQuestion.h"

// Concern: telling a question from a request in the user's own words. The message is cut into clauses: the first must
// open like a question, and no clause may ask for something to be made or changed ("why is it muddy? fix it").

namespace synth::chatquestion {

namespace {

using Words = juce::StringArray;

bool isOneOf(const juce::String& word, std::initializer_list<const char*> list) {
    for (const auto* entry : list)
        if (word == entry)
            return true;
    return false;
}

// `words` from `from` on start with one of the phrases.
bool startsWith(const Words& words, std::initializer_list<const char*> phrases) {
    const auto text = words.joinIntoString(" ") + " ";
    for (const auto* phrase : phrases)
        if (text.startsWith(juce::String(phrase) + " "))
            return true;
    return false;
}

bool isAuxiliary(const juce::String& word) {
    return isOneOf(word, {"is",    "are",    "was",    "were",    "do",     "does",  "did",   "can",
                          "could", "will",   "would",  "should",  "has",    "have",  "am",    "might",
                          "isn't", "aren't", "wasn't", "doesn't", "didn't", "can't", "won't", "hasn't"});
}

// What a request for a change or a new thing starts with.
bool isEditVerb(const juce::String& word) {
    return isOneOf(word,
                   {"add",      "remove",    "delete",   "change",   "set",       "increase",   "decrease", "swap",
                    "insert",   "connect",   "modify",   "replace",  "fix",       "tweak",      "adjust",   "mute",
                    "unmute",   "solo",      "lower",    "raise",    "turn",      "make",       "create",   "write",
                    "compose",  "build",     "generate", "produce",  "give",      "put",        "move",     "copy",
                    "double",   "cut",       "boost",    "apply",    "use",       "try",        "do",       "transpose",
                    "shift",    "shorten",   "extend",   "lengthen", "speed",     "slow",       "rename",   "clean",
                    "brighten", "darken",    "widen",    "tighten",  "soften",    "bring",      "let",      "rewrite",
                    "redo",     "undo",      "improve",  "automate", "sidechain", "pan",        "split",    "merge",
                    "arrange",  "humanize",  "quantize", "bypass",   "disable",   "enable",     "switch",   "convert",
                    "take",     "duplicate", "keep",     "start",    "play",      "drop",       "surprise", "design",
                    "program",  "layer",     "wire",     "route",    "patch",     "disconnect", "reduce",   "clear"});
}

// Edit verbs that are as often a noun ("the drop", "this patch"): they ask for an edit only with something to act on.
bool isAlsoANoun(const juce::String& word) {
    return isOneOf(word, {"drop", "start", "patch", "play", "layer",  "sidechain", "slow",
                          "solo", "mute",  "cut",   "pan",  "double", "boost",     "change",
                          "set",  "use",   "route", "copy", "split",  "design",    "program"});
}

// "hey synthy, please ..." says nothing about what follows it.
void dropFillers(Words& words) {
    while (!words.isEmpty() &&
           isOneOf(words[0],
                   {"hey",  "hi",     "hello", "synthy", "ok",      "okay", "so", "and", "but", "also", "then", "now",
                    "just", "please", "pls",   "maybe",  "instead", "well", "um", "or",  "btw", "yes",  "no"}))
        words.remove(0);
}

// "can you explain ..." asks for words; "can you add ..." asks for an edit.
void dropAskingForWords(Words& words) {
    if (words.size() < 3 || !isOneOf(words[0], {"can", "could", "would", "will"}) || words[1] != "you")
        return;
    auto rest = words;
    rest.removeRange(0, 2);
    while (!rest.isEmpty() && isOneOf(rest[0], {"please", "maybe", "just", "quickly", "briefly"}))
        rest.remove(0);
    if (startsWith(rest, {"tell me", "explain", "describe"}))
        words = rest;
}

std::vector<Words> clausesOf(const juce::String& text) {
    // replaceCharacter, not replace: that one also takes a long dash for the curly apostrophe.
    constexpr juce::juce_wchar curlyApostrophe = 0x2019;
    auto clean = text.toLowerCase()
                     .replaceCharacter(curlyApostrophe, '\'')
                     .replace(" - ", ".")
                     .replace("\r", ".")
                     .replace("\n", ".");
    clean = clean.replaceCharacters("?!,;:()", ".......");
    // A long dash of any kind, spaced or not, parts two clauses as a full stop does.
    constexpr juce::juce_wchar firstLongDash = 0x2012, lastLongDash = 0x2015;
    for (auto dash = firstLongDash; dash <= lastLongDash; ++dash)
        clean = clean.replaceCharacter(dash, '.');
    std::vector<Words> clauses;
    for (const auto& piece : juce::StringArray::fromTokens(clean, ".", "")) {
        Words words = juce::StringArray::fromTokens(piece, " \t", "");
        words.removeEmptyStrings();
        // "and" and its kin join two requests in one breath: each side is a clause of its own.
        Words current;
        for (const auto& word : words) {
            if (isOneOf(word, {"and", "then", "but", "&"}) && !current.isEmpty()) {
                clauses.push_back(current);
                current.clear();
            } else {
                current.add(word);
            }
        }
        if (!current.isEmpty())
            clauses.push_back(current);
    }
    for (auto& clause : clauses)
        dropFillers(clause);
    clauses.erase(std::remove_if(clauses.begin(), clauses.end(), [](const Words& w) { return w.isEmpty(); }),
                  clauses.end());
    return clauses;
}

// "can you fix", "you could make": the message asks for it, unless it asks what or how ("what can you add").
bool asksYouTo(const Words& w) {
    if (w[0].startsWith("what") || isOneOf(w[0], {"how", "which", "where"}))
        return false;
    for (int i = 0; i + 2 < w.size(); ++i) {
        const bool pair = (w[i] == "you" && isAuxiliary(w[i + 1])) || (w[i + 1] == "you" && isAuxiliary(w[i]));
        if (pair && isEditVerb(w[i + 2]))
            return true;
    }
    return startsWith(w, {"can you", "could you", "will you", "would you mind", "let's", "lets"});
}

// A clause that asks for something to be made or changed, whatever it opens with.
bool asksForAChange(const Words& clause) {
    const auto text = " " + clause.joinIntoString(" ") + " ";
    for (const auto* phrase : {" make me ", " write me ", " give me a ", " give me an ", " build me ", " create me ",
                               " compose me ", " i want a ", " i need a ", " i'd like ", " i would like "})
        if (text.contains(phrase))
            return true;
    if (asksYouTo(clause))
        return true;
    // "add a crash", but not the tail of "the difference between solo and mute".
    if (clause.size() < 2 || !isEditVerb(clause[0]) || isAuxiliary(clause[1]))
        return false;
    return !isAlsoANoun(clause[0]) || isOneOf(clause[1], {"it", "the", "this", "that", "these", "those", "my", "them",
                                                          "a", "an", "all", "everything", "down", "up"});
}

bool opensLikeAQuestion(const Words& w) {
    if (startsWith(w, {"how about", "what about", "what if", "what's up", "whats up", "what a", "what an", "what the",
                       "what i", "what we", "how i", "why not"}))
        return false;
    // "why don't you add reverb" suggests it; "why don't I hear the reverb" and "why won't the delay sync" ask.
    if (startsWith(w, {"why don't you", "why don't we", "why dont you", "why dont we", "why do not you",
                       "why do not we", "why can't you", "why can't we", "why won't you", "why won't we",
                       "why wouldn't you", "why wouldn't we"}))
        return false;
    const auto& first = w[0];
    const auto second = w.size() > 1 ? w[1] : juce::String();
    if (isOneOf(first, {"explain", "describe"}))
        return w.size() > 1;
    if (startsWith(w, {"tell me"}))
        return w.size() > 2 && isOneOf(w[2], {"about", "what", "what's", "how", "why", "which", "if", "whether",
                                              "where", "when", "who", "more", "the"});
    if (startsWith(w, {"i wonder", "i'm wondering", "any idea why", "any idea what", "any idea how"}))
        return true;
    if (isOneOf(first,
                {"what", "what's", "whats", "which", "why", "why's", "who", "who's", "where's", "when's", "how's"}))
        return true;
    if (first == "how")
        return isAuxiliary(second) || isOneOf(second, {"much", "many", "long", "loud", "fast", "high", "low", "big",
                                                       "come", "deep", "often", "to"});
    if (isOneOf(first, {"when", "where"})) // "when the drop hits, ..." and "where the chorus starts, ..." set a scene
        return isAuxiliary(second);
    if (!isOneOf(first, {"is", "are", "was", "were", "do", "does", "did", "has", "have", "should", "am", "isn't",
                         "aren't", "doesn't", "didn't", "can", "will", "would"}))
        return false;
    // A yes or no question. "have the drums drop out", "do a fill" and "is it possible to add reverb" are requests.
    if (first == "have" && !isOneOf(second, {"i", "you", "we", "they", "any"}))
        return false;
    if (first == "do" && !isOneOf(second, {"i", "you", "we", "they", "the", "these", "those", "my", "any"}))
        return false;
    for (int i = 1; first != "should" && i < w.size(); ++i)
        if (isEditVerb(w[i]) && isOneOf(w[i - 1], {"to", "you", "we", "could", "can", "please", "just"}))
            return false;
    return true;
}

} // namespace

bool isQuestion(const juce::String& text) {
    auto clauses = clausesOf(text);
    if (clauses.empty())
        return false;
    for (auto& clause : clauses)
        dropAskingForWords(clause);
    if (!opensLikeAQuestion(clauses.front()))
        return false;
    for (const auto& clause : clauses)
        if (asksForAChange(clause))
            return false;
    return true;
}

} // namespace synth::chatquestion
