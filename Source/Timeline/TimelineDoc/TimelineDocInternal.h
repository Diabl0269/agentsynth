#pragma once

// Shared helpers used by more than one TimelineDoc<Concern>.cpp unit: ordering comparators and
// validation predicates that a mutation path and the fromVar() loader must agree on exactly.
// Everything here is an implementation detail of the split, never included from outside this
// directory — the class itself is declared in TimelineDoc.h.

#include "../AutomationKernel.h"
#include "Timeline/FadeCurve.h"
#include "TimelineDoc.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

namespace synth {
namespace detail {

// -- ordering invariants ------------------------------------------------------
// The two comparators the whole file sorts by. Kept here, in one place, because a mutation
// path and the loader that repairs a hand-edited file must agree on the order exactly.

inline bool clipLess(const Clip& a, const Clip& b) {
    if (a.startBeat != b.startBeat)
        return a.startBeat < b.startBeat;
    return a.id.value < b.id.value;
}

inline bool markerLess(const Marker& a, const Marker& b) {
    if (a.beat != b.beat)
        return a.beat < b.beat;
    return a.id.value < b.id.value;
}

inline bool noteLess(const MidiNote& a, const MidiNote& b) {
    if (a.startBeat != b.startBeat)
        return a.startBeat < b.startBeat;
    if (a.pitch != b.pitch)
        return a.pitch < b.pitch;
    return a.id.value < b.id.value;
}

// -- controller curves (TimelineDocControllers.cpp) ----------------------------
void writeClipControllerFields(juce::DynamicObject& out, const Clip& clip);
bool readClipControllerFields(const juce::DynamicObject& in, Clip& clip);

// -- note partitioning --------------------------------------------------------
// THE rule for cutting a clip's notes at a clip-relative beat, shared by splitClip and every
// range edit (trimClipStart/trimClipEnd/clipToRange) so a cut can never mean two different things.
// Notes ending at or before `atBeat` go left untouched; notes starting at or after it go right,
// re-based so `atBeat` becomes beat 0; a straddling note is cut in two — the left half keeps its
// id and ends at the boundary, the right half takes `freshId(original)` and starts at 0 (a caller
// that discards one side passes a lambda returning original.id, so the survivor keeps it). Both
// outputs come back sorted by noteLess (a straddler's right half can tie a note at beat 0).
template <typename FreshId>
inline void partitionNotesAt(const std::vector<MidiNote>& notes, double atBeat, FreshId&& freshId,
                             std::vector<MidiNote>& left, std::vector<MidiNote>& right) {
    left.clear();
    right.clear();
    left.reserve(notes.size());
    right.reserve(notes.size());
    for (const auto& note : notes) {
        const double noteEnd = note.startBeat + note.lengthBeats;
        if (noteEnd <= atBeat) {
            left.push_back(note);
        } else if (note.startBeat >= atBeat) {
            MidiNote moved = note;
            moved.startBeat -= atBeat;
            right.push_back(moved);
        } else {
            MidiNote leftHalf = note;
            leftHalf.lengthBeats = atBeat - note.startBeat;
            left.push_back(leftHalf);

            MidiNote rightHalf = note;
            rightHalf.id = freshId(note);
            rightHalf.startBeat = 0.0;
            rightHalf.lengthBeats = noteEnd - atBeat;
            right.push_back(rightHalf);
        }
    }
    std::stable_sort(left.begin(), left.end(), noteLess);
    std::stable_sort(right.begin(), right.end(), noteLess);
}

// -- validation ---------------------------------------------------------------
// Non-finite values are rejected everywhere, not just because they're meaningless musically:
// a NaN beat makes every comparator above non-transitive, which is undefined behaviour for
// std::sort and std::lower_bound.

inline bool isFiniteAtOrAfterZero(double v) noexcept { return std::isfinite(v) && v >= 0.0; }
inline bool isFinitePositive(double v) noexcept { return std::isfinite(v) && v > 0.0; }

inline bool isValidNote(const MidiNote& note) noexcept {
    return isFiniteAtOrAfterZero(note.startBeat) && isFinitePositive(note.lengthBeats) && note.pitch >= 0 &&
           note.pitch <= 127 && note.velocity >= 1 && note.velocity <= 127 && note.channel >= 1 && note.channel <= 16;
}

// The asset-reference rule, in one place because setClipAsset and fromVar must agree
// EXACTLY — a path the mutation API refuses must not be loadable from a file, or a hand-edited
// bundle becomes the way around the check. See Clip::assetRef for the threat.
//
// Rejected: a leading '/' or '\' (absolute POSIX / UNC), a Windows drive letter ("C:..."), any
// segment that is exactly ".." (escapes the bundle root), and any embedded NUL. Everything else —
// including a plain file name with no directory — is accepted, because a bundle-relative path is
// resolved against the bundle root and nothing else.
inline bool isValidAssetRefString(const juce::String& ref) noexcept {
    if (ref.isEmpty())
        return true; // "no asset": what every MIDI clip carries

    if (ref.containsChar('\0'))
        return false;
    const juce::juce_wchar first = ref[0];
    if (first == '/' || first == '\\')
        return false;
    // "C:", "C:/", "C:\..." — a drive-relative path is absolute enough to escape the bundle.
    if (ref.length() >= 2 && ref[1] == ':')
        return false;

    // Both separators are checked: a bundle written on Windows and opened on macOS must be
    // rejected by the same rule, not merely mis-resolved.
    juce::StringArray segments;
    segments.addTokens(ref.replaceCharacter('\\', '/'), "/", {});
    for (const auto& segment : segments)
        if (segment == "..")
            return false;

    return true;
}

// A marker label is capped but never trimmed or rewritten — see TimelineDoc::addMarker.
inline bool isValidMarkerText(const juce::String& text) noexcept {
    return text.length() <= TimelineDoc::kMaxMarkerTextLength;
}

inline bool isValidRange(const AutomationLane::RangeSnapshot& range) noexcept {
    return std::isfinite(range.minValue) && std::isfinite(range.maxValue) && std::isfinite(range.defaultValue) &&
           range.minValue <= range.maxValue;
}

inline bool isValidCurve(int curve) noexcept {
    return curve >= static_cast<int>(BreakpointCurve::Hold) && curve <= kLastBreakpointCurve;
}

inline bool isValidRecordMode(int mode) noexcept {
    return mode >= static_cast<int>(LaneRecordMode::Off) && mode <= static_cast<int>(LaneRecordMode::Write);
}

inline AutomationLane::Breakpoint makeBreakpoint(const AutomationLane::RangeSnapshot& range, double beat, double value,
                                                 float tension, int curve) {
    AutomationLane::Breakpoint point;
    point.beat = beat;
    // Values are stored denormalised, so the lane's captured range is the only thing that can
    // bound them.
    point.value = juce::jlimit(static_cast<double>(range.minValue), static_cast<double>(range.maxValue), value);
    point.tension = juce::jlimit(-kMaxLaneTension, kMaxLaneTension, tension);
    point.curve = curve;
    return point;
}

// -- section content slices (TimelineDocSectionSync.cpp) ---------------------------
// Adds the track's clips starting in [startBeat, startBeat + lengthBeats) and its lanes' points in that span to `out`,
// relative to startBeat; nothing is added for an empty one.
void appendTrackContent(const Track& track, double startBeat, double lengthBeats, PlacementContent& out);
// Removes the track's clips and its lanes' points from `content`.
void eraseTrackSlice(const Track& track, PlacementContent& content);
// Replaces the track's slice of `to` with its slice of `from`.
void copyTrackSlice(const Track& track, const PlacementContent& from, PlacementContent& to);
// The variation (letter) whose copy of `trackId` a placement playing `letter` holds: the letter itself when that
// variation owns the track, otherwise 0 (shared with A).
int variationKey(const Section& section, int letter, std::int64_t trackId);

// -- clip and breakpoint JSON (TimelineDocSerialization.cpp) --------------------
// The one clip and breakpoint dialect, shared by a track's lists and a variation's stored music. The readers
// enforce the loader rule (absent = default, present but malformed fails); readClipVar also records the clip's and its
// notes' ids in the sets, failing on a repeat.
juce::var writeClipVar(const Clip& clip);
bool readClipVar(const juce::var& clipVar, Clip& clip, std::set<std::int64_t>& seenClipIds,
                 std::set<std::int64_t>& seenNoteIds);
juce::var writeBreakpointVar(const AutomationLane::Breakpoint& point);
// Clamps the value into `range`, like a second addBreakpoint would.
bool readBreakpointVar(const juce::var& pointVar, const AutomationLane::RangeSnapshot& range,
                       AutomationLane::Breakpoint& out);

// -- the grid each drum setting was written on (TimelineDocDrumStep.cpp) ---------
// The step a setting stores: none when it is at its default, else `step`, else the clip's grid now.
OwnStep settledStep(const OwnStep& step, bool inEffect, const Clip& clip) noexcept;
void settleNoteSteps(MidiNote& note, const Clip& clip) noexcept;
// Written only where a step is not the clip's own grid. A reader runs after the settings and the grid it belongs to; an
// absent step is the clip's grid (what every file saved before own steps played), a malformed one fails the load.
void writeNoteSteps(juce::DynamicObject& obj, const MidiNote& note, const Clip& clip);
bool readNoteSteps(const juce::DynamicObject& obj, MidiNote& note, const Clip& clip);
void writeRowSteps(juce::DynamicObject& obj, const Clip::DrumRow& row, const Clip& clip);
bool readRowSteps(const juce::DynamicObject& obj, Clip::DrumRow& row, const Clip& clip);
void writeClipSteps(juce::DynamicObject& obj, const Clip& clip);
bool readClipSteps(const juce::DynamicObject& obj, Clip& clip);
// A note's per-hit settings and a clip's per-drum overrides, each written only where it is not the default.
void writeNoteDrumFields(juce::DynamicObject& obj, const MidiNote& note);
void writeDrumRows(juce::DynamicObject& obj, const Clip& clip);

// -- track freeze (TimelineDocFreeze.cpp) ---------------------------------------
// Writes "freeze" only for a frozen track. The reader is tolerant: a malformed freeze loads as not frozen and never
// fails the load, so it always returns true.
void writeTrackFreeze(juce::DynamicObject& trackObj, const Track& track);
bool readTrackFreeze(const juce::DynamicObject& trackObj, Track& track);

// -- clip stretch origin (TimelineDocStretchOriginSerialization.cpp) -------------
// A stretch origin the format accepts: a non-empty bundle-relative ref (the same rule as Clip::assetRef), a finite
// offset >= 0 and a finite ratio > 0.
bool isValidStretchOrigin(const Clip::StretchOrigin& origin);
// Writes "stretchOrigin" only when set. The reader is tolerant like the scale's: a malformed value loads as none.
void writeClipStretchOrigin(juce::DynamicObject& obj, const Clip& clip);
void readClipStretchOrigin(const juce::DynamicObject& obj, Clip& clip);

// -- clip hummed take (TimelineDocHumTakeSerialization.cpp) ----------------------
// A take the format accepts: bounded note count, finite in-range numbers, a positive tempo, length and grid.
bool isValidHumTake(const melody::HumTake& take);
// Writes "humTake" only when set. The reader is tolerant like the scale's: a malformed block loads as none.
void writeClipHumTake(juce::DynamicObject& obj, const Clip& clip);
void readClipHumTake(const juce::DynamicObject& obj, Clip& clip);

// -- clip scale fields (TimelineDocScaleSerialization.cpp) ----------------------
// Writes "scale"/"scaleVisible" only when set. The reader is tolerant: a missing or malformed scale
// loads as none and never fails the load, so it always returns true (a bool only so it chains into the
// clip validation expression in fromVar(), which is at its function-size ratchet).
void writeClipScaleFields(juce::DynamicObject& obj, const Clip& clip);
bool readClipScaleFields(const juce::DynamicObject& obj, Clip& clip);

// The one normal form a scale takes inside a clip (root 0..11, 12-bit mask), or none for an empty mask.
std::optional<synth::MusicalScale> normaliseClipScale(const std::optional<synth::MusicalScale>& scale);

// A note range in its one normal form (0..127, low <= high).
std::optional<std::pair<int, int>> normaliseNoteRange(const std::optional<std::pair<int, int>>& range);

// -- take lanes (TimelineDocTakeSerialization.cpp) ------------------------------
// Writes "takeLanes"/"soloLane" only when there are lanes. The reader is false on anything malformed; it also takes the
// earlier "takeSets" form, whose lanes and clips have no ids until settleTakeLanes hands them out. That one runs with
// the counters already past every other id in the file, and raises them past the lanes' own.
// It also ends a comp seam saved in the earlier form at its cut, as compInto leaves it now.
void writeTakeLanes(juce::DynamicObject& trackObj, const Track& track);
bool readTakeLanes(const juce::DynamicObject& trackObj, Track& track, std::set<std::int64_t>& seenLaneIds,
                   std::set<std::int64_t>& seenClipIds, std::set<std::int64_t>& seenNoteIds);
void settleTakeLanes(std::vector<Track>& tracks, std::int64_t& nextLaneId, std::int64_t& nextClipId);
void writeClipPickedLane(juce::DynamicObject& clipObj, const Clip& clip);
bool readClipPickedLane(const juce::DynamicObject& clipObj, Clip& clip);

} // namespace detail
} // namespace synth
