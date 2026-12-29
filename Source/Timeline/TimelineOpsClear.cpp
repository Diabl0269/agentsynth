// Concern: reading, describing and applying the timelineOps `clearRange` op.
#include "TimelineOpsClear.h"

#include "TimelineDoc/TimelineDoc.h"
#include "TimelineValidator.h"
#include "Transport/BarSpan.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace synth {

namespace {

// Seconds per beat deleteRange splits any audio clip at: the app's fallback tempo, as in the section ops. The op only
// ever touches MIDI tracks, and a MIDI clip has no source offset to get wrong.
constexpr double kSplitSecondsPerBeat = 0.5;
constexpr int kMaxPreviewedTracks = 4;

bool readNumber(const juce::var& v, double& out) {
    if (!(v.isDouble() || v.isInt() || v.isInt64()))
        return false;
    out = static_cast<double>(v);
    return std::isfinite(out);
}

juce::String numberText(double v) {
    if (v == std::floor(v))
        return juce::String(static_cast<juce::int64>(v));
    return juce::String(v, 2).trimCharactersAtEnd("0");
}

juce::String readBeat(juce::DynamicObject& op, const char* key, double& out) {
    if (!readNumber(op.getProperty(key), out))
        return juce::String("needs a numeric \"") + key + "\".";
    if (out < 0.0 || out > kMaxPpqUntrusted)
        return juce::String("has a \"") + key + "\" of " + numberText(out) + ". It must be between 0 and " +
               juce::String(kMaxPpqUntrusted) + ".";
    return {};
}

juce::String firstUnknownKey(juce::DynamicObject& o) {
    for (int i = 0; i < o.getProperties().size(); ++i) {
        const juce::String key = o.getProperties().getName(i).toString();
        if (key != "op" && key != "tracks" && key != "startBeat" && key != "endBeat")
            return key;
    }
    return {};
}

// The one MIDI track with this exact name; empty text on success, else why not.
juce::String midiTrackNamed(const TimelineDoc& doc, const juce::String& name, TrackId& out) {
    int matches = 0;
    const Track* found = nullptr;
    for (const auto& track : doc.getTracks())
        if (track.name == name) {
            ++matches;
            found = &track;
        }
    if (matches == 0)
        return "targets track \"" + name + "\", which the timeline does not have.";
    if (matches > 1)
        return "targets track \"" + name + "\", but " + juce::String(matches) + " tracks have that name.";
    if (found->kind != TrackKind::Midi)
        return "targets track \"" + name + "\", which is not a MIDI track. Only MIDI clips are cleared.";
    out = found->id;
    return {};
}

juce::String readTargets(juce::DynamicObject& op, const TimelineDoc& doc, std::vector<TrackId>& ids,
                         juce::StringArray& names) {
    const juce::var tracksVar = op.getProperty("tracks");
    if (tracksVar.isVoid()) {
        for (const auto& track : doc.getTracks())
            if (track.kind == TrackKind::Midi) {
                ids.push_back(track.id);
                names.add(track.name);
            }
        return {};
    }
    if (!tracksVar.isArray() || tracksVar.getArray()->isEmpty())
        return "needs \"tracks\" to be a non-empty array of track names, or left out to clear every MIDI track.";
    for (const auto& entry : *tracksVar.getArray()) {
        if (!entry.isString() || entry.toString().isEmpty())
            return "has a \"tracks\" entry that is not a track name.";
        TrackId id;
        if (const auto error = midiTrackNamed(doc, entry.toString(), id); error.isNotEmpty())
            return error;
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) {
            ids.push_back(id);
            names.add(entry.toString());
        }
    }
    return {};
}

int clipsTouching(const TimelineDoc& doc, const std::vector<TrackId>& ids, double startBeat, double endBeat) {
    int count = 0;
    for (const auto id : ids)
        if (const Track* track = doc.getTrack(id))
            for (const auto& clip : track->clips)
                if (clip.startBeat < endBeat && clip.startBeat + clip.lengthBeats > startBeat)
                    ++count;
    return count;
}

juce::String plural(int n, const juce::String& singular, const juce::String& many) {
    return juce::String(n) + " " + (n == 1 ? singular : many);
}

juce::String describe(const TempoMapData* meter, double startBeat, double endBeat, const juce::StringArray& names,
                      int clips) {
    const auto firstBar = static_cast<juce::int64>(bars::numberAt(meter, startBeat));
    const auto lastBar = static_cast<juce::int64>(bars::lastNumber(meter, startBeat, endBeat));
    juce::String text =
        "clears bars " + juce::String(firstBar) + (firstBar == lastBar ? "" : "-" + juce::String(lastBar));
    text += " on " + plural(names.size(), "track", "tracks");
    if (names.size() <= kMaxPreviewedTracks)
        text += " (" + names.joinIntoString(", ") + ")";
    return text + ", removing " + plural(clips, "clip", "clips");
}

} // namespace

juce::String runClearRangeOp(juce::DynamicObject& op, TimelineDoc& doc, juce::String& preview,
                             const TempoMapData* meter) {
    if (const auto bad = firstUnknownKey(op); bad.isNotEmpty())
        return "has an unknown field \"" + bad +
               "\". A clearRange op accepts only \"tracks\", \"startBeat\" and \"endBeat\".";
    double startBeat = 0.0;
    double endBeat = 0.0;
    if (const auto error = readBeat(op, "startBeat", startBeat); error.isNotEmpty())
        return error;
    if (const auto error = readBeat(op, "endBeat", endBeat); error.isNotEmpty())
        return error;
    if (endBeat <= startBeat)
        return "has an \"endBeat\" of " + numberText(endBeat) + ", not after its \"startBeat\" of " +
               numberText(startBeat) + ".";

    std::vector<TrackId> ids;
    juce::StringArray names;
    if (const auto error = readTargets(op, doc, ids, names); error.isNotEmpty())
        return error;
    if (ids.empty())
        return "has no MIDI track to clear.";

    const int clips = clipsTouching(doc, ids, startBeat, endBeat);
    doc.deleteRange(ids, startBeat, endBeat, /*closeGap=*/false, kSplitSecondsPerBeat);
    preview = describe(meter, startBeat, endBeat, names, clips);
    return {};
}

bool emptyCopiedTrack(TimelineDoc& doc, TrackId track) {
    const auto* copy = doc.getTrack(track);
    if (copy == nullptr)
        return false;
    std::vector<ClipId> clips;
    for (const auto& clip : copy->clips)
        clips.push_back(clip.id);
    for (const auto id : clips)
        doc.removeClip(id);
    doc.setTrackMuted(track, false); // a muted source would leave the new part silent
    return true;
}

} // namespace synth
