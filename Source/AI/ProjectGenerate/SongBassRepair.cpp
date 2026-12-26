#include "AI/ProjectGenerate/SongBassRepair.h"
#include "AI/ProjectGenerate/SongLayout.h"
#include <algorithm>
#include <optional>
#include <vector>

namespace synth::projectgenerate {

namespace {

// E1, the lowest string of a bass guitar: a bass part that sounds lower than this is felt more than heard.
constexpr int kLowestAudiblePitch = 28;
constexpr int kLowestPitch = 127;
// A bass Oscillator's level floor: a model's 0.4 renders 6 to 8 dB under the kit it sits next to. A Square wave has
// the same peak and about 5 dB more energy than a Saw, so it keeps the level it was given.
constexpr double kLevelFloor = 0.8;
constexpr double kSquareLevelFloor = 0.4;

bool isBassOscillator(const juce::var& op) {
    return op.getProperty("op", {}).toString() == "addInstrumentTrack" &&
           op.getProperty("instrument", {}).toString() == "Oscillator" &&
           op.getProperty("name", {}).toString().containsIgnoreCase("bass");
}

// The lowest MIDI pitch any song pattern written for `track` plays, or kLowestPitch + 1 when it plays none.
int lowestPitchOf(const juce::var& song, const juce::String& track) {
    int lowest = kLowestPitch + 1;
    if (const auto* patterns = song.getProperty("patterns", {}).getArray())
        for (const auto& pattern : *patterns) {
            const juce::var owner = pattern.getProperty("track", {});
            if (!owner.isString() || owner.toString() != track)
                continue;
            std::vector<SongNote> notes;
            juce::String error;
            parseSongNotes(pattern.getProperty("notes", {}).toString(), kTimelineOpsMaxBeat, {}, notes, error);
            for (const SongNote& note : notes)
                lowest = std::min(lowest, note.pitch);
        }
    return lowest;
}

struct BassFix {
    int index = 0;
    std::optional<int> octave;
    std::optional<double> level;
};

bool isNumber(const juce::var& v) { return v.isDouble() || v.isInt() || v.isInt64(); }

// What `op` (a bass Oscillator track) needs: an octave that lifts its lowest note to audible, a level that is not
// buried under the kit and the other parts.
BassFix fixFor(const juce::var& song, const juce::var& op, int index) {
    BassFix fix;
    fix.index = index;
    const juce::var params = op.getProperty("instrumentParams", {});
    const juce::var octaveVar = params.getProperty("octave", {});
    const int lowest = lowestPitchOf(song, op.getProperty("name", {}).toString());
    if (isNumber(octaveVar) && lowest <= kLowestPitch) {
        const int octave = static_cast<int>(octaveVar);
        int lifted = octave;
        while (lifted < 0 && lowest + 12 * lifted < kLowestAudiblePitch)
            ++lifted;
        if (lifted != octave)
            fix.octave = lifted;
    }
    const juce::var levelVar = params.getProperty("level", {});
    const double floor = params.getProperty("waveform", {}).toString() == "Square" ? kSquareLevelFloor : kLevelFloor;
    if (isNumber(levelVar) && static_cast<double>(levelVar) < floor)
        fix.level = floor;
    return fix;
}

} // namespace

juce::var repairSongBass(const juce::var& envelope, juce::StringArray& notes) {
    const juce::var song = envelope.getProperty("song", {});
    const auto* ops = envelope.getProperty("timelineOps", {}).getArray();
    if (!song.isObject() || ops == nullptr)
        return envelope;
    // Read first, copy only when a track needs a change.
    std::vector<BassFix> fixes;
    for (int i = 0; i < ops->size(); ++i)
        if (isBassOscillator((*ops)[i]))
            if (const BassFix fix = fixFor(song, (*ops)[i], i); fix.octave.has_value() || fix.level.has_value())
                fixes.push_back(fix);
    if (fixes.empty())
        return envelope;

    const juce::var fixed = juce::JSON::parse(juce::JSON::toString(envelope));
    auto* fixedOps = fixed.getProperty("timelineOps", {}).getArray();
    for (const BassFix& fix : fixes) {
        const juce::var op = (*fixedOps)[fix.index];
        auto* params = op.getProperty("instrumentParams", {}).getDynamicObject();
        const juce::String name = "\"" + op.getProperty("name", {}).toString().substring(0, kSongIdMaxChars) + "\"";
        if (fix.octave.has_value()) {
            notes.add("Bass: " + name +
                      " played so low it could not be heard on small speakers, so it moved from octave " +
                      params->getProperty("octave").toString() + " to " + juce::String(*fix.octave) + ".");
            params->setProperty("octave", *fix.octave);
        }
        if (fix.level.has_value()) {
            notes.add("Bass: " + name + " was too quiet next to the other parts, so its level went from " +
                      juce::String(static_cast<double>(params->getProperty("level")), 2) + " to " +
                      juce::String(*fix.level, 2) + ".");
            params->setProperty("level", *fix.level);
        }
    }
    return fixed;
}

} // namespace synth::projectgenerate
