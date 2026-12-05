#include "AI/ProjectGenerate/SongBarRepair.h"
#include "AI/ProjectGenerate/SongLayout.h"
#include <algorithm>
#include <cmath>
#include <map>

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

} // namespace

juce::var repairSongBars(const juce::var& envelope, juce::StringArray& notes) {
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

} // namespace synth::projectgenerate
