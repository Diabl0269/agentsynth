#pragma once

#include <cmath>
#include <juce_core/juce_core.h>
#include <optional>
#include <utility>
#include <vector>

namespace synth::selectionctx {

/** The kinds of selection a message can carry (`automation`: selected points of automation lanes; `marker`: the
 * timeline marker pressed last; `control`: the knob, fader or switch touched last, which follows the user until it is
 * sent or removed; `pinned`: a part the user asked about by name, a knob or a strip; `point`: a numbered box the user
 * drew over the project, up to nine, in number order; `preset`, `sample`: one the user added from the + menu, in the
 * order added; `project`: the whole project), in the order their chips and block lines appear. */
enum class Kind {
    cards,
    clips,
    bars,
    tracks,
    notes,
    automation,
    sections,
    marker,
    control,
    pinned,
    point,
    preset,
    sample,
    project
};

/** True for what the user adds from the + menu (a preset, a sample, the whole project): outside the live selection. */
constexpr bool isAdded(Kind kind) { return kind == Kind::preset || kind == Kind::sample || kind == Kind::project; }

/** How many points one message carries. */
constexpr int kMaxPoints = 9; // one digit each: a reply links "7" to the seventh box

/** One kind of selection: `full` is everything it names on one line ("Filter, Reverb", "9-16 on Bass, Lead");
 *  `number` is a point's 1..9 and 0 for every other kind; `detail` is the extra words only the block carries (a
 *  preset's modules, a sample's length), empty for most kinds; `id` says which control or marker it is whatever it is
 *  called now, and never leaves the app. */
struct Part {
    Kind kind = Kind::cards;
    juce::String full;
    int number = 0;
    juce::String detail;
    juce::String id = {};
    /** A live part naming several things: each on its own, with its id, so one of them can be left out of the chip. */
    std::vector<Part> items = {};
    bool operator==(const Part& other) const {
        return kind == other.kind && full == other.full && number == other.number && detail == other.detail &&
               id == other.id && items == other.items;
    }
    bool operator!=(const Part& other) const { return !(*this == other); }
    /** The same thing selected, whatever its name is now: what hides a chip that was sent or removed. */
    bool isStill(const Part& other) const {
        return id.isNotEmpty() || other.id.isNotEmpty() ? kind == other.kind && id == other.id : *this == other;
    }
};

/** Which thing a part is, whatever it is called now: its id, else (no project thing behind it) its kind and words. */
inline juce::String keyOf(const Part& part) {
    return part.id.isNotEmpty() ? part.id : juce::String((int)part.kind) + ":" + part.full;
}

/** The ids of a clip's, a track's and a card's (by its node's uuid) live item and pin. */
inline juce::String clipKey(std::int64_t id) { return "clip:" + juce::String(id); }
inline juce::String trackKey(std::int64_t id) { return "track:" + juce::String(id); }
inline juce::String cardKey(const juce::String& nodeUuid) { return "node:" + nodeUuid; }

/** What is selected in the project: at most one part per kind, in Kind order. Empty: nothing is selected. */
struct Snapshot {
    std::vector<Part> parts;
    bool empty() const { return parts.empty(); }
    bool operator==(const Snapshot& other) const { return parts == other.parts; }
    bool operator!=(const Snapshot& other) const { return !(*this == other); }
};

/** `text` on one line: every line break and control character a space, the ends trimmed. A name is the user's (or a
 *  model's) words, and the block is read line by line, so no name can start a line of its own or end the block. */
inline juce::String oneLine(const juce::String& text) {
    juce::String out;
    for (auto c = text.getCharPointer(); !c.isEmpty(); ++c) {
        const auto ch = *c;
        out += (ch < 32 || ch == 127 || ch == 0x2028 || ch == 0x2029 || ch == 0x85) ? juce::juce_wchar(' ') : ch;
    }
    return out.trim();
}

/** The line head of each kind in the block ("Cards: "). */
inline juce::String headOf(Kind kind) {
    switch (kind) {
    case Kind::cards:
        return "Cards: ";
    case Kind::clips:
        return "Clips: ";
    case Kind::bars:
        return "Bars: ";
    case Kind::tracks:
        return "Tracks: ";
    case Kind::notes:
        return "Notes: ";
    case Kind::automation:
        return "Automation: ";
    case Kind::sections:
        return "Sections: ";
    case Kind::marker:
        return "Marker: ";
    case Kind::control:
        return "Control: ";
    case Kind::pinned:
        return "About: ";
    case Kind::point:
        return "Point ";
    case Kind::preset:
        return "Preset: ";
    case Kind::sample:
        return "Sample: ";
    case Kind::project:
        return "Project: ";
    }
    return {};
}

/** The head of one part's block line: its kind's, and for a point its number ("Point 2: "). */
inline juce::String headFor(const Part& part) {
    return part.kind == Kind::point ? headOf(Kind::point) + juce::String(part.number) + ": " : headOf(part.kind);
}

inline const juce::String& header() {
    static const juce::String text = "[Selected in the project]";
    return text;
}
inline const juce::String& endMarker() {
    static const juce::String text = "[End selection]";
    return text;
}

// ---- Building parts from what the app holds (pure: the app reads the names, these word them).

/** The bars a beat span covers, counted from 1 ("9-16"): the bar the start falls in to the bar holding the last beat.
 */
inline std::pair<int, int> barSpan(double startBeat, double endBeat, double beatsPerBar) {
    const double perBar = beatsPerBar > 0.0 ? beatsPerBar : 4.0;
    const int first = (int)std::floor(startBeat / perBar + 1.0e-9) + 1;
    const int last = juce::jmax(first, (int)std::ceil(endBeat / perBar - 1.0e-9));
    return {first, last};
}

/** The bar `beat` falls in, counted from 1. */
inline int barOf(double beat, double beatsPerBar) { return barSpan(beat, beat, beatsPerBar).first; }

inline juce::String barsText(std::pair<int, int> span) {
    return span.first == span.second ? juce::String(span.first)
                                     : juce::String(span.first) + "-" + juce::String(span.second);
}

inline juce::String joinNames(const juce::StringArray& names) {
    juce::StringArray clean;
    for (const auto& name : names)
        if (const auto one = oneLine(name); one.isNotEmpty())
            clean.add(one);
    return clean.joinIntoString(", ");
}

/** One clip as the chip names it: its name (or its track's when it has none) and the bars it covers. */
struct ClipRef {
    juce::String name;
    juce::String track;
    std::pair<int, int> bars{1, 1};
};

inline std::optional<Part> cardsPart(const juce::StringArray& names) {
    const auto full = joinNames(names);
    return full.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::cards, full});
}

inline std::optional<Part> clipsPart(const std::vector<ClipRef>& clips) {
    juce::StringArray each;
    for (const auto& clip : clips) {
        auto name = oneLine(clip.name);
        if (name.isEmpty())
            name = oneLine(clip.track);
        if (name.isEmpty())
            name = "Clip";
        each.add(name + ", bars " + barsText(clip.bars));
    }
    return each.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::clips, each.joinIntoString("; ")});
}

inline std::optional<Part> barsPart(std::pair<int, int> bars, const juce::StringArray& tracks) {
    const auto names = joinNames(tracks);
    return Part{Kind::bars, barsText(bars) + (names.isEmpty() ? juce::String() : " on " + names)};
}

inline std::optional<Part> tracksPart(const juce::StringArray& tracks) {
    const auto full = joinNames(tracks);
    return full.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::tracks, full});
}

/** The selected notes of the open clip: "4 notes in Bass", and one alone by its pitch, "C3 note in Bass" (`onlyNote`,
 *  empty when it is not known), with `id` telling it from another note of that pitch. */
inline std::optional<Part> notesPart(int count, const juce::String& clipName, const juce::String& onlyNote = {},
                                     const juce::String& id = {}) {
    if (count <= 0)
        return std::nullopt;
    const auto clip = oneLine(clipName);
    const bool named = count == 1 && onlyNote.isNotEmpty();
    return Part{Kind::notes,
                (named ? onlyNote + " note" : juce::String(count) + (count == 1 ? " note" : " notes")) +
                    (clip.isEmpty() ? juce::String() : " in " + clip),
                0,
                {},
                named ? id : juce::String()};
}

/** "3 points in Cutoff on Filter, bars 5-6": what is selected in one automation lane. */
inline juce::String pointsText(int count, const juce::String& laneName, std::pair<int, int> bars) {
    const auto lane = oneLine(laneName);
    return juce::String(count) + (count == 1 ? " point" : " points") +
           (lane.isEmpty() ? juce::String() : " in " + lane) + (bars.first == bars.second ? ", bar " : ", bars ") +
           barsText(bars);
}

inline std::optional<Part> automationPart(const juce::StringArray& lanes) {
    return lanes.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::automation, lanes.joinIntoString("; ")});
}

inline std::optional<Part> sectionsPart(const std::vector<ClipRef>& sections) {
    juce::StringArray each;
    for (const auto& section : sections) {
        const auto name = oneLine(section.name);
        each.add((name.isEmpty() ? juce::String("Section") : name) + ", bars " + barsText(section.bars));
    }
    return each.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::sections, each.joinIntoString("; ")});
}

/** The timeline marker pressed last; `id` stays the same when it is renamed or moved. */
inline std::optional<Part> markerPart(const juce::String& name, int bar, const juce::String& id) {
    const auto text = oneLine(name);
    return Part{
        Kind::marker, (text.isEmpty() ? juce::String("Marker") : text) + ", bar " + juce::String(bar), 0, {}, id};
}

/** The control touched last, by the words a pinned one has ("Cutoff on Filter"). None when it has none. */
inline std::optional<Part> controlPart(const juce::String& label, const juce::String& id) {
    const auto full = oneLine(label);
    return full.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::control, full, 0, {}, id});
}

/** A part the user asked about by right-clicking it: `name` ("Cutoff on Filter"), on one line. None when it is empty.
 */
inline std::optional<Part> pinnedPart(const juce::String& name) {
    const auto full = oneLine(name);
    return full.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::pinned, full});
}

/** A point the user drew a box for: `number` 1..9, `name` on one line ("Filter, Reverb, cable"). None when it is empty
 * or the number is out of range. */
inline std::optional<Part> pointPart(int number, const juce::String& name) {
    const auto full = oneLine(name);
    if (full.isEmpty() || number < 1 || number > kMaxPoints)
        return std::nullopt;
    return Part{Kind::point, full, number};
}

/** A name that cannot hold the " -- " the block splits a line at. */
inline juce::String nameOnly(const juce::String& name) { return oneLine(name).replace(" -- ", " - "); }

/** A preset the user added by name, with `detail` ("modules: Saw, Filter") for the block only. None for no name. */
inline std::optional<Part> presetPart(const juce::String& name, const juce::String& detail = {}) {
    const auto full = nameOnly(name);
    return full.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::preset, full, 0, oneLine(detail)});
}

/** A sample the user added by file name, with `detail` ("one-shot, 0.4 s, Drums") for the block only. */
inline std::optional<Part> samplePart(const juce::String& name, const juce::String& detail = {}) {
    const auto full = nameOnly(name);
    return full.isEmpty() ? std::nullopt : std::optional<Part>(Part{Kind::sample, full, 0, oneLine(detail)});
}

/** The whole project, as one part. */
inline std::optional<Part> projectPart() { return Part{Kind::project, "the whole project"}; }

/** Adds `part` when there is one; parts are kept in Kind order (points by number). */
inline void add(Snapshot& snapshot, const std::optional<Part>& part) {
    if (!part)
        return;
    auto at = snapshot.parts.begin();
    while (at != snapshot.parts.end() &&
           ((int)at->kind < (int)part->kind ||
            (at->kind == part->kind && (at->kind != Kind::point || at->number <= part->number))))
        ++at;
    snapshot.parts.insert(at, *part);
}

// ---- What a part says on its chip, in its tooltip and on the sent message's line.

/** The words a chip shows ("Selected: Filter, Reverb", "Bars 9-16", "Clip: Bass, bars 17-32", "4 notes in Bass"). */
inline juce::String chipText(const Part& part) {
    const bool several = part.full.contains(", ") || part.full.contains("; ");
    switch (part.kind) {
    case Kind::cards:
        return "Selected: " + part.full;
    case Kind::clips:
        return (part.full.contains("; ") ? "Clips: " : "Clip: ") + part.full;
    case Kind::bars:
        return "Bars " + part.full.upToFirstOccurrenceOf(" on ", false, false);
    case Kind::tracks:
        return (several ? "Tracks: " : "Track: ") + part.full;
    case Kind::notes:
    case Kind::automation:
        return part.full;
    case Kind::sections:
        return (part.full.contains("; ") ? "Sections: " : "Section: ") + part.full;
    case Kind::marker:
        return "Marker: " + part.full;
    case Kind::control:
        return "Control: " + part.full;
    case Kind::pinned:
        return "About: " + part.full;
    case Kind::point:
        return part.full;
    case Kind::preset:
        return "Preset: " + part.full;
    case Kind::sample:
        return "Sample: " + part.full;
    case Kind::project:
        return "Whole project";
    }
    return part.full;
}

/** The chip's words without their type prefix ("Filter, Reverb"), shown when the chip is cut; empty when the chip's
 *  words are already only content ("Bars 9-16", "4 notes in Bass"). */
inline juce::String chipShortText(const Part& part) {
    switch (part.kind) {
    case Kind::cards:
    case Kind::clips:
    case Kind::tracks:
    case Kind::sections:
    case Kind::marker:
    case Kind::control:
    case Kind::pinned:
    case Kind::preset:
    case Kind::sample:
        return part.full;
    case Kind::bars:
    case Kind::notes:
    case Kind::automation:
    case Kind::point:
    case Kind::project:
        return {};
    }
    return {};
}

/** Everything the part names, for its tooltip and screen-reader description. */
inline juce::String fullText(const Part& part) {
    switch (part.kind) {
    case Kind::cards:
        return "Selected cards: " + part.full;
    case Kind::clips:
        return (part.full.contains("; ") ? "Selected clips: " : "Selected clip: ") + part.full;
    case Kind::bars:
        return "Selected bars " + part.full;
    case Kind::tracks:
        return "Selected tracks: " + part.full;
    case Kind::notes:
    case Kind::automation:
        return "Selected " + part.full;
    case Kind::sections:
        return (part.full.contains("; ") ? "Selected sections: " : "Selected section: ") + part.full;
    case Kind::marker:
        return "Marker clicked last: " + part.full;
    case Kind::control:
        return "Control used last: " + part.full;
    case Kind::pinned:
        return "Asked about: " + part.full;
    case Kind::point:
        return "Point " + juce::String(part.number) + ": " + part.full;
    case Kind::preset:
        return "Added preset: " + part.full + (part.detail.isEmpty() ? juce::String() : " (" + part.detail + ")");
    case Kind::sample:
        return "Added sample: " + part.full + (part.detail.isEmpty() ? juce::String() : " (" + part.detail + ")");
    case Kind::project:
        return "Added the whole project";
    }
    return part.full;
}

/** The dim line of a sent message: each part's chip words (cards by their names alone), joined by a middle dot. */
inline juce::String sentLine(const Snapshot& snapshot) {
    juce::StringArray pieces;
    for (const auto& part : snapshot.parts)
        pieces.add(part.kind == Kind::cards || part.kind == Kind::preset || part.kind == Kind::sample ? part.full
                   : part.kind == Kind::point ? juce::String(part.number) + " " + part.full
                                              : chipText(part));
    return pieces.joinIntoString(juce::String(juce::CharPointer_UTF8(" \xc2\xb7 ")));
}

// ---- The block the model reads.

/** The text that goes to the model: a fixed block naming each selected kind on a line of its own, then `field`. An
 *  empty snapshot leaves `field` as it is. */
inline juce::String build(const Snapshot& snapshot, const juce::String& field) {
    if (snapshot.empty())
        return field;
    juce::String block = header() + "\n";
    for (const auto& part : snapshot.parts)
        block << headFor(part) << oneLine(part.full)
              << (part.detail.isEmpty() ? juce::String() : " -- " + oneLine(part.detail)) << "\n";
    block << endMarker() << "\n";
    return block + field;
}

/** One block line "Point 2: Bass, bars 33-48" as its part; none for any other line (or a number outside 1..9). */
inline std::optional<Part> parsePoint(const juce::String& line) {
    if (!line.startsWith(headOf(Kind::point)))
        return std::nullopt;
    const auto rest = line.substring(headOf(Kind::point).length());
    const int colon = rest.indexOf(": ");
    if (colon < 1 || !rest.substring(0, colon).containsOnly("0123456789"))
        return std::nullopt;
    return pointPart(rest.substring(0, colon).getIntValue(), rest.substring(colon + 2));
}

/** What parse() found: the selection and the text after the block. */
struct Parsed {
    Snapshot snapshot;
    juce::String field;
};

/** Reads a block build() made at the start of `text`, line by line from its top (nothing after the end marker is
 *  read); none when `text` does not start with one or a line in it is not a kind's. */
inline std::optional<Parsed> parse(const juce::String& text) {
    int pos = 0;
    const auto nextLine = [&](juce::String& line) {
        if (pos > text.length())
            return false;
        const int end = text.indexOfChar(pos, '\n');
        line = text.substring(pos, end < 0 ? text.length() : end);
        pos = end < 0 ? text.length() + 1 : end + 1;
        return true;
    };
    juce::String line;
    if (!nextLine(line) || line != header())
        return std::nullopt;
    Parsed parsed;
    while (nextLine(line)) {
        if (line == endMarker()) {
            parsed.field = pos <= text.length() ? text.substring(pos) : juce::String();
            return parsed.snapshot.empty() ? std::nullopt : std::optional<Parsed>(std::move(parsed));
        }
        bool known = false;
        if (const auto point = parsePoint(line)) {
            parsed.snapshot.parts.push_back(*point);
            continue;
        }
        for (const auto kind :
             {Kind::cards, Kind::clips, Kind::bars, Kind::tracks, Kind::notes, Kind::automation, Kind::sections,
              Kind::marker, Kind::control, Kind::pinned, Kind::preset, Kind::sample, Kind::project})
            if (line.startsWith(headOf(kind))) {
                auto rest = line.substring(headOf(kind).length());
                juce::String detail;
                if (kind == Kind::preset || kind == Kind::sample) {
                    if (const int at = rest.indexOf(" -- "); at >= 0) {
                        detail = rest.substring(at + 4);
                        rest = rest.substring(0, at);
                    }
                }
                parsed.snapshot.parts.push_back({kind, rest, 0, detail});
                known = true;
                break;
            }
        if (!known)
            return std::nullopt;
    }
    return std::nullopt;
}

} // namespace synth::selectionctx
