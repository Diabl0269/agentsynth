// The clip edge sizing rule. It is a free function rather than a TimelineDoc member because the clip lane
// paints a drag's preview from it while the document still holds the clip as it was; the commit then runs
// the same function inside TimelineDoc::resizeClipEdge, so the two can never disagree.
#include "ClipEdgeSizing.h"
#include "Timeline/ClipSourceTime.h"
#include "Timeline/ControllerLanes.h"
#include "Timeline/TimelineSnapshot.h"
#include "TimelineDocInternal.h"
#include "Transport/TempoMap.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace synth {

namespace {
// A stretched note never shrinks to nothing: the shortest one is a 1/1024 beat, far under any grid step.
constexpr double kMinStretchedNoteBeats = 1.0 / 1024.0;

// Notes keep their absolute beat. Moving the edge right cuts at the new edge by the shared partition rule
// (wholly-before notes go, a straddler keeps its right half and its id); moving it left only uncovers space.
std::vector<MidiNote> trimmedFromLeft(const std::vector<MidiNote>& notes, double delta) {
    std::vector<MidiNote> kept;
    if (delta > 0.0) {
        std::vector<MidiNote> dropped;
        detail::partitionNotesAt(notes, delta, [](const MidiNote& original) { return original.id; }, dropped, kept);
        return kept;
    }
    kept = notes;
    for (auto& note : kept)
        note.startBeat -= delta;
    return kept;
}

// Starts and lengths scale together, so the order (startBeat, pitch, id) is unchanged.
std::vector<MidiNote> stretched(const std::vector<MidiNote>& notes, double factor) {
    std::vector<MidiNote> out = notes;
    for (auto& note : out) {
        note.startBeat *= factor;
        note.lengthBeats = std::max(note.lengthBeats * factor, kMinStretchedNoteBeats);
    }
    return out;
}

// The earliest beat an audio clip's left edge can take: where it would read its asset from 0 s. The inverse of the
// playback mapping (sourcePositionForClipBeat), which is the song's tempo map unless the clip follows the tempo.
double audioStartFloorBeat(const Clip& clip, const TempoMapData& tempo) {
    if (!(clip.sourceStartSeconds > 0.0))
        return clip.startBeat;
    if (!(clip.sourceBpm > 0.0) && tempo.hasTempoChanges())
        return std::max(0.0, tempo.beatFromSeconds(tempo.secondsFromBeat(clip.startBeat) - clip.sourceStartSeconds));
    const double secondsPerBeat = clipSecondsPerBeat(clip, 60.0 / tempo.bpmAtBeat(0.0));
    return std::max(0.0, clip.startBeat - clip.sourceStartSeconds / secondsPerBeat);
}

// An audio clip's left Trim: the sound stays where it is in the song, so the read position moves with the edge, by the
// same mapping playback uses (at a sample rate of 1 it answers in seconds). The end stays put.
void trimAudioLeft(ClipEdgeResult& result, const Clip& clip, const TempoMapData& tempo) {
    const double end = result.startBeat + result.lengthBeats;
    const double floorBeat = audioStartFloorBeat(clip, tempo);
    const bool atAssetStart = result.startBeat <= floorBeat;
    result.startBeat = std::max(result.startBeat, floorBeat);
    result.lengthBeats = end - result.startBeat;
    result.sourceStartSeconds = atAssetStart && floorBeat > 0.0
                                    ? 0.0
                                    : sourcePositionForClipBeat(clip.startBeat, clip.sourceStartSeconds, clip.sourceBpm,
                                                                result.startBeat, tempo.bpmAtBeat(0.0), 1.0, &tempo);
    result.fadeInBeats = std::min(clip.fadeInBeats, result.lengthBeats);
    result.fadeOutBeats = std::min(clip.fadeOutBeats, result.lengthBeats);
}
} // namespace

// Right edge: the start stays, Trim and Carry contents both leave the notes alone (a note past the new end
// is kept, unheard, exactly as resizeClip always did). Left edge: Trim re-bases the notes so they stay on
// their beat, Carry contents leaves them clip-relative so they travel with the edge. Stretch scales either.
ClipEdgeResult clipEdgeResult(const Clip& clip, ClipEdge edge, ClipSizingMode mode, double newStartBeat,
                              double newLengthBeats, const TempoMapData* tempo) {
    ClipEdgeResult result;
    result.startBeat = edge == ClipEdge::Left ? newStartBeat : clip.startBeat;
    result.lengthBeats = newLengthBeats;
    result.sourceStartSeconds = clip.sourceStartSeconds;
    result.fadeInBeats = clip.fadeInBeats;
    result.fadeOutBeats = clip.fadeOutBeats;
    if (!clip.assetRef.isEmpty()) { // an audio clip has no notes to place
        if (edge == ClipEdge::Left && mode == ClipSizingMode::Trim && tempo != nullptr)
            trimAudioLeft(result, clip, *tempo);
        return result;
    }

    switch (mode) {
    case ClipSizingMode::Trim:
        result.notes = edge == ClipEdge::Left ? trimmedFromLeft(clip.notes, newStartBeat - clip.startBeat) : clip.notes;
        if (edge == ClipEdge::Left) {
            const double delta = newStartBeat - clip.startBeat;
            result.ccLanes = delta > 0.0 ? ccAfter(clip.ccLanes, delta) : ccShifted(clip.ccLanes, -delta);
        } else {
            result.ccLanes = clip.ccLanes;
        }
        break;
    case ClipSizingMode::CarryContents:
        result.notes = clip.notes;
        result.ccLanes = clip.ccLanes;
        break;
    case ClipSizingMode::Stretch:
        result.notes = clip.lengthBeats > 0.0 ? stretched(clip.notes, newLengthBeats / clip.lengthBeats) : clip.notes;
        result.ccLanes =
            clip.lengthBeats > 0.0 ? ccStretched(clip.ccLanes, newLengthBeats / clip.lengthBeats) : clip.ccLanes;
        break;
    }
    return result;
}

std::vector<ClipNoteStart> clipNoteStarts(const std::vector<MidiNote>& notes) {
    std::vector<ClipNoteStart> out;
    out.reserve(notes.size());
    for (const auto& note : notes)
        out.push_back({note.id, note.startBeat});
    return out;
}

ClipNoteGlide classifyClipNoteGlide(double oldLength, double newLength, const std::vector<ClipNoteStart>& before,
                                    const std::vector<ClipNoteStart>& after) {
    constexpr double kEps = 1e-6;
    if (std::abs(oldLength - newLength) < kEps)
        return ClipNoteGlide::Shift; // a move keeps every note's place inside the clip
    const double ratio = oldLength > 0.0 ? newLength / oldLength : 1.0;
    bool anyCommon = false;
    bool allSame = true;
    bool allScaled = true;
    bool anyScaleWitness = false;
    std::unordered_map<std::int64_t, double> wasStart;
    wasStart.reserve(before.size());
    for (const auto& b : before)
        wasStart[b.id.value] = b.startBeat;
    for (const auto& now : after) {
        const auto was = wasStart.find(now.id.value);
        if (was == wasStart.end())
            continue;
        anyCommon = true;
        if (std::abs(was->second - now.startBeat) > kEps)
            allSame = false;
        if (was->second > kEps) { // a note at the clip's start does not move under a scale, so it says nothing
            anyScaleWitness = true;
            if (std::abs(now.startBeat - was->second * ratio) > kEps * std::max(1.0, was->second))
                allScaled = false;
        }
    }
    if (!anyCommon)
        return ClipNoteGlide::Stay;
    if (allSame)
        return ClipNoteGlide::Shift;
    return allScaled && anyScaleWitness ? ClipNoteGlide::Scale : ClipNoteGlide::Stay;
}

double glidedNoteX(ClipNoteGlide glide, double restingX, double restLeft, double restWidth, double drawnLeft,
                   double drawnWidth) {
    switch (glide) {
    case ClipNoteGlide::Stay:
        return restingX;
    case ClipNoteGlide::Shift:
        return restingX + (drawnLeft - restLeft);
    case ClipNoteGlide::Scale:
        return restWidth > 0.0 ? drawnLeft + (restingX - restLeft) * (drawnWidth / restWidth) : restingX;
    }
    return restingX;
}

namespace {

// Both spans of a stretch in heard seconds, each read through the tempo where it lies: the clip's now, and the
// dragged one. Empty when either is not a positive length of time.
struct StretchSpans {
    double oldSeconds = 0.0, newSeconds = 0.0;
};
std::optional<StretchSpans> stretchSpans(const Clip& clip, double newStartBeat, double newLengthBeats,
                                         const SongTempo& song) {
    const StretchSpans spans{clipSecondsBetween(clip, clip.startBeat, clip.startBeat + clip.lengthBeats, song),
                             clipSecondsBetween(clip, newStartBeat, newStartBeat + newLengthBeats, song)};
    const auto positive = [](double v) { return std::isfinite(v) && v > 0.0; };
    if (!positive(spans.oldSeconds) || !positive(spans.newSeconds))
        return std::nullopt;
    return spans;
}

} // namespace

// The window is the audio the clip plays now: from its source offset for as long as its span lasts. A ratio above 1 is
// a shorter clip, as in soundbrowser::LoopTarget.
// With an origin the same window is read back through it: time t in the clip's asset is offset + t * ratio in the
// original, so the window, its length and the ratio all convert and the render is one pass over the original.
std::optional<AudioStretchWindow> audioStretchWindow(const Clip& clip, double newStartBeat, double newLengthBeats,
                                                     const SongTempo& song, bool useOrigin) {
    if (clip.assetRef.isEmpty())
        return std::nullopt;
    const auto spans = stretchSpans(clip, newStartBeat, newLengthBeats, song);
    if (!spans)
        return std::nullopt;
    const double lengthSeconds = spans->oldSeconds;
    const double ratio = spans->oldSeconds / spans->newSeconds;

    AudioStretchWindow window;
    if (useOrigin && clip.stretchOrigin) {
        const auto& o = *clip.stretchOrigin;
        window.sourceRef = o.assetRef;
        window.startSeconds = o.offsetSeconds + clip.sourceStartSeconds * o.ratio;
        window.lengthSeconds = lengthSeconds * o.ratio;
        window.tempoRatio = o.ratio * ratio;
    } else {
        window.sourceRef = clip.assetRef;
        window.startSeconds = clip.sourceStartSeconds;
        window.lengthSeconds = lengthSeconds;
        window.tempoRatio = ratio;
    }
    window.backToOriginal = std::abs(window.tempoRatio - 1.0) < 1e-6;
    if (!window.backToOriginal)
        window.origin = Clip::StretchOrigin{window.sourceRef, window.startSeconds, window.tempoRatio};
    return window;
}

// An audio clip's share is of heard time, matching the render; a MIDI clip's notes scale in beats.
double stretchShareOfOriginal(const Clip& clip, double newStartBeat, double newLengthBeats, const SongTempo& song) {
    if (!(clip.lengthBeats > 0.0))
        return 1.0;
    // The origin's ratio is the original's length over the clip's, so the original is the clip's length times it.
    const double originRatio = clip.stretchOrigin ? clip.stretchOrigin->ratio : 1.0;
    if (!clip.assetRef.isEmpty())
        if (const auto spans = stretchSpans(clip, newStartBeat, newLengthBeats, song))
            return spans->newSeconds / (spans->oldSeconds * originRatio);
    return newLengthBeats / (clip.lengthBeats * originRatio);
}

namespace {

// The fades of an audio clip about to stretch to the new span: each keeps the same share of the heard time.
std::pair<double, double> stretchedFades(const Clip& clip, double newStartBeat, double newLengthBeats,
                                         const SongTempo& song) {
    const auto spans = stretchSpans(clip, newStartBeat, newLengthBeats, song);
    if (!spans) {
        const double factor = newLengthBeats / clip.lengthBeats;
        return {clip.fadeInBeats * factor, clip.fadeOutBeats * factor};
    }
    const double scale = spans->newSeconds / spans->oldSeconds;
    const double oldEnd = clip.startBeat + clip.lengthBeats;
    const double inSeconds = clipSecondsBetween(clip, clip.startBeat, clip.startBeat + clip.fadeInBeats, song);
    const double outSeconds = clipSecondsBetween(clip, oldEnd - clip.fadeOutBeats, oldEnd, song);
    const double fadeIn = clipBeatAfter(clip, newStartBeat, inSeconds * scale, song) - newStartBeat;
    const double fadeOutStart = clipBeatAfter(clip, newStartBeat, spans->newSeconds - outSeconds * scale, song);
    return {fadeIn, newStartBeat + newLengthBeats - fadeOutStart};
}

} // namespace

// Built from the public mutators rather than one new TimelineDoc member: the caller's recorded change makes them one
// undo step, as importAudioFileToClip does with addClip and setClipAsset. The fades scale with the audio they cover.
bool applyAudioClipStretch(TimelineDoc& doc, ClipId id, double newStartBeat, double newLengthBeats,
                           const juce::String& assetRef, double sourceStartSeconds,
                           const std::optional<Clip::StretchOrigin>& origin, const SongTempo& song) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr || clip->assetRef.isEmpty() || assetRef.isEmpty() || !(clip->lengthBeats > 0.0))
        return false;
    const auto [fadeIn, fadeOut] = stretchedFades(*clip, newStartBeat, newLengthBeats, song);
    // setClipAsset forgets any origin when the asset changes; the new one is recorded after it.
    bool ok = doc.setClipAsset(id, assetRef, sourceStartSeconds);
    ok = ok && doc.setClipStretchOrigin(id, origin);
    ok = ok && doc.moveClip(id, newStartBeat);
    ok = ok && doc.resizeClip(id, newLengthBeats);
    return ok && doc.setClipFades(id, fadeIn, fadeOut);
}

// The clip's audio covers the same stretch of the file at the new length, so its tempo scales by the inverse of the
// length; a tempo outside Clip's range refuses the drag. Fades scale as applyAudioClipStretch's do.
bool applyWarpedClipStretch(TimelineDoc& doc, ClipId id, double newStartBeat, double newLengthBeats) {
    const auto* clip = doc.getClip(id);
    if (clip == nullptr || !(clip->sourceBpm > 0.0) || !(clip->lengthBeats > 0.0) || !(newLengthBeats > 0.0))
        return false;
    const double factor = newLengthBeats / clip->lengthBeats;
    const double bpm = clip->sourceBpm * factor;
    if (!Clip::isValidSourceBpm(bpm))
        return false;
    const double fadeIn = clip->fadeInBeats * factor;
    const double fadeOut = clip->fadeOutBeats * factor;
    bool ok = doc.setClipSourceBpm(id, bpm);
    ok = ok && doc.moveClip(id, newStartBeat);
    ok = ok && doc.resizeClip(id, newLengthBeats);
    return ok && doc.setClipFades(id, fadeIn, fadeOut);
}

const char* clipSizingModeName(ClipSizingMode mode) noexcept {
    switch (mode) {
    case ClipSizingMode::Trim:
        return "Trim";
    case ClipSizingMode::CarryContents:
        return "Carry contents";
    case ClipSizingMode::Stretch:
        return "Stretch to fit";
    }
    return "Trim";
}

const char* clipSizingModeDescription(ClipSizingMode mode) noexcept {
    switch (mode) {
    case ClipSizingMode::Trim:
        return "notes stay put";
    case ClipSizingMode::CarryContents:
        return "notes follow the edge";
    case ClipSizingMode::Stretch:
        return "notes and audio scale";
    }
    return "";
}

ClipSizingMode nextClipSizingMode(ClipSizingMode mode) noexcept {
    switch (mode) {
    case ClipSizingMode::Trim:
        return ClipSizingMode::CarryContents;
    case ClipSizingMode::CarryContents:
        return ClipSizingMode::Stretch;
    case ClipSizingMode::Stretch:
        return ClipSizingMode::Trim;
    }
    return ClipSizingMode::Trim;
}

const char* clipSizingModeKey(ClipSizingMode mode) noexcept {
    switch (mode) {
    case ClipSizingMode::Trim:
        return "trim";
    case ClipSizingMode::CarryContents:
        return "carry";
    case ClipSizingMode::Stretch:
        return "stretch";
    }
    return "trim";
}

std::optional<ClipSizingMode> clipSizingModeFromKey(const juce::String& key) {
    for (auto mode : {ClipSizingMode::Trim, ClipSizingMode::CarryContents, ClipSizingMode::Stretch})
        if (key == clipSizingModeKey(mode))
            return mode;
    return std::nullopt;
}

} // namespace synth
