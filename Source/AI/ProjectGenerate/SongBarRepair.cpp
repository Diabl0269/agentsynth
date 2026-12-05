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

bool fixPattern(const juce::var& pattern, PatternFix& fix) {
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
    if (fix.repeated)
        for (double offset = written * kBeatsPerBar; offset < end; offset += written * kBeatsPerBar)
            for (const SongNote& note : kept)
                if (note.startBeat + offset < end)
                    tokens.add(token(note, note.startBeat + offset,
                                     std::min(note.lengthBeats, end - note.startBeat - offset)));
    fix.notes = tokens.joinIntoString(" ");
    // A repeat that would pass the parser's size limit would silence the pattern; keep it as written.
    return fix.notes.length() <= kSongNotesMaxChars;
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
    juce::StringArray repeated, trimmed;
    for (int i = 0; i < std::min(patterns->size(), kSongMaxPatterns); ++i) {
        const juce::var& pattern = (*patterns)[i];
        PatternFix fix;
        if (!pattern.isObject() || !fixPattern(pattern, fix))
            continue;
        const juce::String id = pattern.getProperty("id", {}).toString().substring(0, kSongIdMaxChars);
        if (fix.repeated)
            repeated.add("\"" + id + "\"");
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
