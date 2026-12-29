#include "PlanPlacement.h"
#include "Transport/BarSpan.h"

#include <algorithm>
#include <cmath>
#include <regex>

// Concern: words and bars of PlanPlacement: the kind of part a name means, the choice a request asks for, bar ranges.
namespace synth::planplace {

namespace {

juce::StringArray wordsOf(const juce::String& text) {
    juce::String clean;
    for (auto c : text.toLowerCase())
        clean += juce::CharacterFunctions::isLetterOrDigit(c) ? juce::String::charToString(c) : juce::String(" ");
    return juce::StringArray::fromTokens(clean, " ", {});
}

Role roleOfWord(const juce::String& word) {
    struct Entry {
        const char* start;
        Role role;
    };
    // Longest first where one starts another ("bassdrum" is a drum).
    static const Entry entries[] = {
        {"bassdrum", Role::drums}, {"drum", Role::drums},   {"beat", Role::drums},   {"perc", Role::drums},
        {"kick", Role::drums},     {"snare", Role::drums},  {"hihat", Role::drums},  {"hat", Role::drums},
        {"clap", Role::drums},     {"tom", Role::drums},    {"cymbal", Role::drums}, {"breakbeat", Role::drums},
        {"bass", Role::bass},      {"sub", Role::bass},     {"808", Role::bass},     {"reese", Role::bass},
        {"lead", Role::lead},      {"melod", Role::lead},   {"hook", Role::lead},    {"solo", Role::lead},
        {"pad", Role::pad},        {"atmos", Role::pad},    {"string", Role::pad},   {"chord", Role::chords},
        {"key", Role::chords},     {"piano", Role::chords}, {"stab", Role::chords},  {"organ", Role::chords},
        {"arp", Role::arp},        {"arpeggi", Role::arp}};
    // Short words that start many others ("tomorrow", "keyed", "subtle") have to be the whole word or its plural.
    const auto isWhole = [&word](const juce::String& start) { return word == start || word == start + "s"; };
    for (const auto& entry : entries) {
        const juce::String start(entry.start);
        if (start.length() <= 4 && start != "drum" && start != "bass" && start != "perc" ? isWhole(start)
                                                                                         : word.startsWith(start))
            return entry.role;
    }
    return Role::unknown;
}

bool hasAny(const juce::StringArray& words, std::initializer_list<const char*> wanted) {
    return std::any_of(wanted.begin(), wanted.end(), [&words](const char* w) { return words.contains(w); });
}

// "to my drums", "into the bass", "on Drums": a track in the way, named after a preposition.
bool pointsAtTarget(const juce::StringArray& words, const std::vector<TrackInfo>& targets) {
    for (int i = 0; i + 1 < words.size(); ++i) {
        if (words[i] != "to" && words[i] != "into" && words[i] != "on" && words[i] != "onto")
            continue;
        int at = i + 1;
        if (hasAny(juce::StringArray(words[at]), {"my", "the", "this", "that", "our"}))
            ++at;
        for (int next = at; next < juce::jmin(at + 2, words.size()); ++next)
            for (const auto& track : targets) {
                const auto role = roleOfWord(words[next]);
                if ((role != Role::unknown && role == track.role) || wordsOf(track.name).contains(words[next]))
                    return true;
            }
    }
    return false;
}

} // namespace

Role roleOfName(const juce::String& name) {
    const auto words = wordsOf(name);
    // "Bass drum" is a drum: a drum word anywhere wins over the rest, which are read in order.
    for (const auto& word : words)
        if (roleOfWord(word) == Role::drums)
            return Role::drums;
    for (const auto& word : words)
        if (const auto role = roleOfWord(word); role != Role::unknown)
            return role;
    return Role::unknown;
}

std::optional<Choice> choiceFromWords(const juce::String& text, const std::vector<TrackInfo>& targets) {
    const auto words = wordsOf(text);
    if (hasAny(words, {"replace", "replaces", "replacing", "change", "redo", "rewrite", "instead", "swap"}))
        return Choice::replace;
    const auto joined = " " + words.joinIntoString(" ") + " ";
    if (hasAny(words, {"layer", "layered", "merge"}) || joined.contains(" on top of ") ||
        pointsAtTarget(words, targets))
        return Choice::merge;
    if (hasAny(words, {"new", "another", "second", "extra"}))
        return Choice::newTrack;
    return std::nullopt;
}

juce::String keyOf(Choice choice) {
    return choice == Choice::replace ? "replace" : choice == Choice::merge ? "merge" : "new";
}

std::optional<Choice> choiceForKey(const juce::String& key) {
    for (const auto choice : {Choice::newTrack, Choice::replace, Choice::merge})
        if (keyOf(choice) == key)
            return choice;
    return std::nullopt;
}

std::vector<Span> wholeBars(std::vector<Span> spans, const TempoMapData* meter) {
    std::vector<Span> bars;
    for (auto& span : spans) {
        const bool empty = span.end <= span.start;
        const auto start = synth::bars::startOfBarAt(meter, span.start);
        span.end = empty ? start : synth::bars::endOfBarsCovering(meter, span.start, span.end);
        span.start = start;
    }
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.start < b.start; });
    for (const auto& span : spans) {
        if (span.end <= span.start)
            continue;
        if (!bars.empty() && span.start <= bars.back().end)
            bars.back().end = juce::jmax(bars.back().end, span.end);
        else
            bars.push_back(span);
    }
    return bars;
}

bool overlaps(const std::vector<Span>& a, const std::vector<Span>& b) {
    for (const auto& x : a)
        for (const auto& y : b)
            if (x.start < y.end && y.start < x.end)
                return true;
    return false;
}

juce::String barsText(const std::vector<Span>& bars, const TempoMapData* meter) {
    juce::StringArray runs;
    bool several = bars.size() > 1;
    for (const auto& run : bars) {
        const auto first = (juce::int64)synth::bars::numberAt(meter, run.start);
        const auto last = (juce::int64)synth::bars::lastNumber(meter, run.start, run.end);
        several = several || last > first;
        runs.add(last > first ? juce::String(first) + "-" + juce::String(last) : juce::String(first));
    }
    if (runs.size() > 3) {
        const int more = runs.size() - 2;
        runs.removeRange(2, more);
        runs.add(juce::String(more) + " more places");
    }
    const auto lastRun = runs[runs.size() - 1];
    if (runs.size() > 1)
        runs.remove(runs.size() - 1);
    return (several ? "bars " : "bar ") + runs.joinIntoString(", ") +
           (bars.size() > 1 ? " and " + lastRun : juce::String());
}

// Names are in quotes and stay as they are. A place that starts or ends inside a bar names that whole bar, as the
// clear operation's own line does.
juce::String beatsAsBars(const juce::String& line, const TempoMapData* meter) {
    static const std::regex places(
        R"(\b(?:at beat (\d+(?:\.\d+)?)|(?:over beats|at) (\d[\d.]*-\d+(?:\.\d+)?(?:, \d[\d.]*-\d+(?:\.\d+)?)*)))");
    juce::String out;
    bool quoted = false;
    for (const auto& piece : juce::StringArray::fromTokens(line, "\"", {})) {
        if (out.isNotEmpty() || quoted)
            out << "\"";
        auto rest = piece.toStdString();
        for (std::smatch match; !quoted && std::regex_search(rest, match, places); rest = match.suffix().str()) {
            std::vector<Span> spans;
            for (const auto& range :
                 juce::StringArray::fromTokens(juce::String(match[1].str() + match[2].str()), ",", {})) {
                const auto start = range.upToFirstOccurrenceOf("-", false, false).getDoubleValue();
                const auto end = range.fromFirstOccurrenceOf("-", false, false).getDoubleValue();
                spans.push_back({start, juce::jmax(end, start + 0.001)}); // a single beat lies in the bar it starts
            }
            out << juce::String(match.prefix().str()) << "in " << barsText(wholeBars(spans, meter), meter);
        }
        out << juce::String(rest);
        quoted = !quoted;
    }
    return out;
}

juce::String nameList(const std::vector<juce::String>& names) {
    juce::StringArray shown;
    const int count = (int)names.size();
    const int kept = count > 3 ? 2 : count;
    for (int i = 0; i < kept; ++i)
        shown.add(names[(size_t)i]);
    if (kept < count)
        shown.add(juce::String(count - kept) + " more");
    if (shown.size() < 2)
        return shown.joinIntoString({});
    const auto last = shown[shown.size() - 1];
    shown.remove(shown.size() - 1);
    return shown.joinIntoString(", ") + " and " + last;
}

} // namespace synth::planplace
