#include "AI/ProjectGenerate/SongBarRepair.h"
#include "AI/ProjectGenerate/SongLayout.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace synth::projectgenerate {

namespace {

// A note held this far into a bar fills it; a shorter tail from the bar before does not.
constexpr double kMinHeldBeats = 1.0;

struct PatternFix {
    juce::String notes;
    bool repeated = false;
    bool varied = false; // the repeats of a melodic part were rearranged, not copied
    bool dropped = false;
};

juce::String token(const SongNote& note, double start, double length) {
    return juce::String(start) + ":" + juce::String(length) + ":" + juce::String(note.pitch) + ":" +
           juce::String(note.velocity);
}

// The bars from the start of the pattern up to the last one that sounds.
int writtenBars(const std::vector<SongNote>& notes) {
    int written = 0;
    for (const SongNote& note : notes) {
        const double end = note.startBeat + note.lengthBeats;
        const int startBar = static_cast<int>(note.startBeat / kBeatsPerBar);
        const int heldBar = static_cast<int>(std::floor((end - kMinHeldBeats) / kBeatsPerBar));
        written = std::max(written, std::max(startBar, heldBar) + 1);
    }
    return written;
}

// The pitches of copy `copy` (0-based) of the written bars: copy 0 as written, each later copy shifted along the
// written order, the last one reversed as a turnaround. Always a rearrangement of the written pitches, so the line
// stays in key; a copy that would sound like the written one takes the next shift.
std::vector<int> copyPitches(const std::vector<SongNote>& written, int copy, int copies) {
    std::vector<int> original;
    for (const SongNote& note : written)
        original.push_back(note.pitch);
    if (copy == 0)
        return original;
    const size_t count = original.size();
    if (copy == copies - 1) {
        std::vector<int> reversed(original.rbegin(), original.rend());
        if (reversed != original)
            return reversed;
    }
    for (size_t by = static_cast<size_t>(copy); by < static_cast<size_t>(copy) + count; ++by) {
        std::vector<int> shifted;
        for (size_t i = 0; i < count; ++i)
            shifted.push_back(original[(i + by) % count]);
        if (shifted != original)
            return shifted;
    }
    return original;
}

// True when `kept` has two different pitches, so a rearrangement of them can sound different.
bool hasTwoPitches(const std::vector<SongNote>& notes) {
    return std::any_of(notes.begin(), notes.end(), [&](const SongNote& n) { return n.pitch != notes.front().pitch; });
}

bool fixPattern(const juce::var& pattern, bool melodic, PatternFix& fix) {
    const int bars = static_cast<int>(pattern.getProperty("bars", 0));
    const juce::var text = pattern.getProperty("notes", {});
    if (bars < 1 || bars > kSongPatternMaxBars || !text.isString() || text.toString().length() > kSongNotesMaxChars)
        return false;
    // Parsed against a very long pattern, so a note past `bars` is read rather than rejected.
    std::vector<SongNote> all, kept;
    juce::String error;
    if (!parseSongNotes(text.toString(), kTimelineOpsMaxBeat, {}, all, error))
        return false;
    const double end = bars * kBeatsPerBar;
    for (const SongNote& note : all)
        if (note.startBeat < end)
            kept.push_back(note);
    if (kept.empty())
        return false;
    fix.dropped = kept.size() < all.size();
    const int written = std::min(writtenBars(kept), bars);
    fix.repeated = written < bars && kept.size() > 1;
    if (!fix.dropped && !fix.repeated)
        return false;

    juce::StringArray tokens;
    for (const SongNote& note : kept)
        tokens.add(token(note, note.startBeat, note.lengthBeats));
    if (fix.repeated) {
        const double loop = written * kBeatsPerBar;
        const int copies = static_cast<int>(std::ceil(end / loop));
        fix.varied = melodic && hasTwoPitches(kept);
        for (int copy = 1; copy < copies; ++copy) {
            const double offset = copy * loop;
            const std::vector<int> pitches = fix.varied ? copyPitches(kept, copy, copies) : std::vector<int>();
            for (size_t i = 0; i < kept.size(); ++i) {
                SongNote note = kept[i];
                if (fix.varied)
                    note.pitch = pitches[i];
                if (note.startBeat + offset < end)
                    tokens.add(token(note, note.startBeat + offset,
                                     std::min(note.lengthBeats, end - note.startBeat - offset)));
            }
        }
    }
    fix.notes = tokens.joinIntoString(" ");
    // A repeat that would pass the parser's size limit would silence the pattern; keep it as written.
    return fix.notes.length() <= kSongNotesMaxChars;
}

// The names of the tracks the answer builds as an instrument that plays pitches (not a Drum Kit or Sampler).
std::set<juce::String> melodicTrackNames(const juce::var& envelope) {
    std::set<juce::String> names;
    if (const auto* ops = envelope.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            const juce::String instrument = op.getProperty("instrument", {}).toString();
            if (op.getProperty("op", {}).toString() == "addInstrumentTrack" && instrument.isNotEmpty() &&
                instrument != "Drum Kit" && instrument != "Sampler")
                names.insert(op.getProperty("name", {}).toString());
        }
    return names;
}

juce::String trackKeyOf(const juce::var& pattern) {
    return juce::JSON::toString(pattern.getProperty("track", {}), true);
}

bool hasReadableNotes(const juce::var& pattern) {
    std::vector<SongNote> parsed;
    juce::String error;
    return parseSongNotes(pattern.getProperty("notes", {}).toString(), static_cast<int>(pattern.getProperty("bars", 0)),
                          {}, parsed, error) &&
           !parsed.empty();
}

// The first usable pattern of every track that no section plays any pattern of: its part would never sound.
std::vector<juce::var> unheardPatterns(const juce::Array<juce::var>& patterns, const juce::Array<juce::var>& sections) {
    std::set<juce::String> played, heard;
    for (const auto& section : sections)
        if (const auto* plays = section.getProperty("play", {}).getArray())
            for (const auto& play : *plays)
                played.insert(play.getProperty("pattern", {}).toString());
    for (const auto& pattern : patterns)
        if (played.count(pattern.getProperty("id", {}).toString()) > 0)
            heard.insert(trackKeyOf(pattern));
    std::vector<juce::var> missing;
    for (const auto& pattern : patterns)
        if (pattern.hasProperty("track") && heard.count(trackKeyOf(pattern)) == 0 && hasReadableNotes(pattern)) {
            heard.insert(trackKeyOf(pattern));
            missing.push_back(pattern);
        }
    return missing;
}

// Adds each unheard track's pattern to the sections that play the most patterns. `envelope` is changed in place.
void placeUnheardPatterns(const juce::var& envelope, juce::StringArray& notes) {
    const juce::var song = envelope.getProperty("song", {});
    const auto* patterns = song.getProperty("patterns", {}).getArray();
    auto* sections = song.getProperty("sections", {}).getArray();
    if (patterns == nullptr || sections == nullptr)
        return;
    int fullest = 0;
    for (const auto& section : *sections)
        if (const auto* plays = section.getProperty("play", {}).getArray())
            fullest = std::max(fullest, plays->size());
    std::vector<juce::Array<juce::var>*> targets;
    for (const auto& section : *sections)
        if (auto* plays = section.getProperty("play", {}).getArray(); plays != nullptr && plays->size() == fullest)
            targets.push_back(plays);
    if (fullest == 0)
        return;
    juce::StringArray placed;
    for (const auto& pattern : unheardPatterns(*patterns, *sections)) {
        const juce::String id = pattern.getProperty("id", {}).toString();
        bool added = false;
        for (auto* plays : targets)
            if (plays->size() < kSongMaxPlaysPerSection) {
                auto* play = new juce::DynamicObject();
                play->setProperty("pattern", id);
                plays->add(juce::var(play));
                added = true;
            }
        if (added)
            placed.add("\"" + pattern.getProperty("track", {}).toString().substring(0, kSongIdMaxChars) + "\"");
    }
    if (!placed.isEmpty())
        notes.add("Song layout: no section played " + placed.joinIntoString(", ") +
                  ", so its pattern plays in the fullest sections.");
}

// The written bars of every short pattern repeat to its end (see the header).
juce::var repairShortPatterns(const juce::var& envelope, juce::StringArray& notes) {
    const auto* patterns = envelope.getProperty("song", {}).getProperty("patterns", {}).getArray();
    if (patterns == nullptr)
        return envelope;
    std::map<int, PatternFix> fixes;
    const std::set<juce::String> melodic = melodicTrackNames(envelope);
    juce::StringArray repeated, varied, trimmed;
    for (int i = 0; i < std::min(patterns->size(), kSongMaxPatterns); ++i) {
        const juce::var& pattern = (*patterns)[i];
        PatternFix fix;
        const juce::var track = pattern.getProperty("track", {});
        const bool isMelodic = track.isString() && melodic.count(track.toString()) > 0;
        if (!pattern.isObject() || !fixPattern(pattern, isMelodic, fix))
            continue;
        const juce::String id = pattern.getProperty("id", {}).toString().substring(0, kSongIdMaxChars);
        if (fix.repeated)
            (fix.varied ? varied : repeated).add("\"" + id + "\"");
        if (fix.dropped)
            trimmed.add("\"" + id + "\"");
        fixes[i] = fix;
    }
    if (fixes.empty())
        return envelope;

    const juce::var fixed = juce::JSON::parse(juce::JSON::toString(envelope));
    auto* fixedPatterns = fixed.getProperty("song", {}).getProperty("patterns", {}).getArray();
    for (const auto& [index, fix] : fixes)
        (*fixedPatterns)[index].getDynamicObject()->setProperty("notes", fix.notes);
    if (!repeated.isEmpty())
        notes.add("Song layout: " + repeated.joinIntoString(", ") +
                  " stopped before the last bar, so the written bars repeat to the end.");
    if (!varied.isEmpty())
        notes.add("Song layout: " + varied.joinIntoString(", ") +
                  " stopped before the last bar, so the written bars repeat to the end, with the notes rearranged "
                  "in each repeat.");
    if (!trimmed.isEmpty())
        notes.add("Song layout: notes written past the last bar of " + trimmed.joinIntoString(", ") +
                  " were left out.");
    return fixed;
}

} // namespace

juce::var repairSongBars(const juce::var& envelope, juce::StringArray& notes) {
    const juce::var bars = repairShortPatterns(envelope, notes);
    const juce::var song = bars.getProperty("song", {});
    const auto* patterns = song.getProperty("patterns", {}).getArray();
    const auto* sections = song.getProperty("sections", {}).getArray();
    if (patterns == nullptr || sections == nullptr || unheardPatterns(*patterns, *sections).empty())
        return bars;
    const juce::var placed = juce::JSON::parse(juce::JSON::toString(bars));
    placeUnheardPatterns(placed, notes);
    return placed;
}

} // namespace synth::projectgenerate
