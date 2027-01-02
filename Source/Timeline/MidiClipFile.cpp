#include "MidiClipFile.h"
#include "Timeline/ControllerLanes.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

namespace synth {

namespace {

// A note-on awaiting its matching note-off, FIFO per (pitch, channel) — identical convention to
// MidiRecorder::stopAndCommit.
struct OpenNoteOn {
    double startBeat;
    int velocity;
};

MidiNote makeImportedNote(double startBeat, double lengthBeats, int pitch, int velocity, int channel) {
    MidiNote note;
    note.startBeat = startBeat;
    note.lengthBeats = lengthBeats;
    // Structurally guaranteed by juce::MidiMessage's own encoding (7-bit note number/velocity,
    // 4-bit channel nibble) — clamped defensively anyway, since this is a future untrusted surface.
    note.pitch = juce::jlimit(0, 127, pitch);
    note.velocity = juce::jlimit(1, 127, velocity);
    note.channel = juce::jlimit(1, 16, channel);
    return note;
}

// Pairs note-on/note-off events in one SMF track into clip-relative-beat MidiNotes, FIFO per
// (pitch, channel). Returns std::nullopt the moment the track's note count would exceed
// TimelineDoc::kMaxNotesPerClip — the caller rejects the WHOLE import on that signal.
std::optional<MidiClipFile::ImportedTrack> pairTrack(const juce::MidiMessageSequence& sequence, double ticksPerBeat,
                                                     bool readControllers, juce::String& rejection) {
    MidiClipFile::ImportedTrack imported;
    std::map<std::pair<int, int>, std::vector<OpenNoteOn>> open;
    std::map<int, std::vector<CcPoint>> controllers;
    // A loop that ends in silence is as long as the file says, not as long as its last note.
    double endOfTrackBeat = 0.0;
    std::size_t openCount = 0;

    // Open note-ons count too: each becomes a note, and an unbounded pile of them would make the pairing quadratic.
    const auto overCap = [&imported, &openCount] {
        return imported.notes.size() + openCount > (std::size_t)TimelineDoc::kMaxNotesPerClip;
    };
    const auto tooManyNotes = [&rejection] {
        rejection = "Track exceeds the maximum of " + juce::String(TimelineDoc::kMaxNotesPerClip) +
                    " notes per clip; import rejected";
        return std::nullopt;
    };

    for (int i = 0; i < sequence.getNumEvents(); ++i) {
        const auto& message = sequence.getEventPointer(i)->message;

        if (imported.name.isEmpty() && message.isTrackNameEvent())
            imported.name = message.getTextFromTextMetaEvent();

        // isNoteOn()/isNoteOff() default arguments already implement the SMF convention that a
        // note-on with velocity 0 is a note-off — see juce_MidiMessage.h.
        if (readControllers && message.isEndOfTrackMetaEvent())
            endOfTrackBeat = message.getTimeStamp() / ticksPerBeat;

        if (message.isNoteOn()) {
            const auto key = std::make_pair(message.getNoteNumber(), message.getChannel());
            open[key].push_back({message.getTimeStamp() / ticksPerBeat, (int)message.getVelocity()});
            ++openCount;
            if (overCap())
                return tooManyNotes();
        } else if (readControllers && message.isController() && isClipController(message.getControllerNumber())) {
            auto& points = controllers[message.getControllerNumber()];
            const double beat = message.getTimeStamp() / ticksPerBeat;
            const double value = (double)message.getControllerValue();
            if (!points.empty() && points.back().beat == beat)
                points.back().value = value; // two on one tick: the later one wins
            else if (points.empty() || points.back().value != value)
                points.push_back({beat, value, 0.0f, (int)BreakpointCurve::Hold});
            if (points.size() > (std::size_t)TimelineDoc::kMaxBreakpointsPerLane) {
                rejection = "Track exceeds the maximum of " + juce::String(TimelineDoc::kMaxBreakpointsPerLane) +
                            " points on one controller; import rejected";
                return std::nullopt;
            }
        } else if (message.isNoteOff()) {
            const auto key = std::make_pair(message.getNoteNumber(), message.getChannel());
            auto it = open.find(key);
            if (it == open.end() || it->second.empty())
                continue; // a stray off with no matching on is ignored, same as MidiRecorder

            const OpenNoteOn on = it->second.front();
            it->second.erase(it->second.begin());
            --openCount;
            const double offBeat = message.getTimeStamp() / ticksPerBeat;
            double length = offBeat - on.startBeat;
            if (!(length > 0.0))
                length = MidiClipFile::kMinNoteLengthBeats; // on/off landed on the same tick

            imported.notes.push_back(makeImportedNote(on.startBeat, length, key.first, on.velocity, key.second));
        }
    }

    // Anything still open never got a note-off anywhere later in the track: dangling, floored to
    // the minimum length rather than dropped.
    for (const auto& [key, opens] : open) {
        for (const auto& on : opens) {
            imported.notes.push_back(
                makeImportedNote(on.startBeat, MidiClipFile::kMinNoteLengthBeats, key.first, on.velocity, key.second));
        }
    }

    std::sort(imported.notes.begin(), imported.notes.end(), [](const MidiNote& a, const MidiNote& b) {
        if (a.startBeat != b.startBeat)
            return a.startBeat < b.startBeat;
        return a.pitch < b.pitch;
    });

    imported.endBeat = endOfTrackBeat;
    for (auto& [controller, points] : controllers)
        imported.ccLanes.push_back({controller, std::move(points)});

    return imported;
}

// A named track with no notes is a part left silent (a muted or empty track in an export); one carrying the tempo or
// signature is the conductor, not a part.
bool isEmptyPart(const juce::MidiMessageSequence& sequence) {
    bool named = false;
    for (const auto* event : sequence) {
        if (event->message.isTempoMetaEvent() || event->message.isTimeSignatureMetaEvent())
            return false;
        named = named || event->message.isTrackNameEvent();
    }
    return named;
}

} // namespace

MidiClipFile::ImportResult MidiClipFile::importFromStream(juce::InputStream& stream, bool readControllers) {
    ImportResult result;

    juce::MidiFile midiFile;
    if (!midiFile.readFrom(stream, false, nullptr)) {
        result.message = "Not a readable Standard MIDI File";
        return result;
    }

    // Positive time-format values are ticks-per-quarter-note (PPQ); negative values pack an SMPTE
    // frame rate — see juce::MidiFile::getTimeFormat(). Zero is not a valid PPQ either.
    const short timeFormat = midiFile.getTimeFormat();
    if (timeFormat <= 0) {
        result.message = "SMPTE time format is not supported; only PPQ (ticks-per-quarter-note) files can be imported";
        return result;
    }
    const double ticksPerBeat = (double)timeFormat;

    int parts = 0;
    for (int t = 0; t < midiFile.getNumTracks(); ++t) {
        const auto* sequence = midiFile.getTrack(t);
        if (sequence == nullptr)
            continue;

        juce::String rejection;
        auto imported = pairTrack(*sequence, ticksPerBeat, readControllers, rejection);
        if (!imported.has_value()) {
            ImportResult rejected;
            rejected.message = rejection;
            return rejected;
        }
        if (!imported->notes.empty()) {
            imported->part = parts++;
            result.tracks.push_back(std::move(*imported));
        } else if (isEmptyPart(*sequence)) {
            ++parts;
        }
    }

    result.ok = true;
    return result;
}

MidiClipFile::ImportResult MidiClipFile::importFromFile(const juce::File& file) {
    ImportResult result;
    auto stream = file.createInputStream();
    if (stream == nullptr) {
        result.message = "Could not open file: " + file.getFullPathName();
        return result;
    }
    // Checked before a byte is read: the parser holds the whole file in memory.
    if (stream->getTotalLength() > kMaxImportFileBytes) {
        result.message =
            "The file is larger than " + juce::String(kMaxImportFileBytes / (1024 * 1024)) + " MB; import rejected";
        return result;
    }
    result = importFromStream(*stream, true);
    if (result.tracks.size() > (std::size_t)kMaxImportTracks) {
        result = {};
        result.message = "The file has more than " + juce::String(kMaxImportTracks) + " tracks; import rejected";
    }
    return result;
}

double MidiClipFile::clipLengthBeats(const ImportedTrack& track) {
    double lastEnd = 0.0;
    for (const auto& note : track.notes)
        lastEnd = std::max(lastEnd, note.startBeat + note.lengthBeats);
    for (const auto& lane : track.ccLanes)
        if (!lane.points.empty())
            lastEnd = std::max(lastEnd, lane.points.back().beat);
    lastEnd = std::max(lastEnd, track.endBeat);
    return std::max(std::ceil(lastEnd), 1.0);
}

bool MidiClipFile::importIntoTrack(TimelineDoc& doc, TrackId trackId, double startBeat, const ImportResult& result) {
    if (!result.ok)
        return false;

    const Track* track = doc.getTrack(trackId);
    if (track == nullptr)
        return false;

    std::vector<const ImportedTrack*> nonEmpty;
    for (const auto& imported : result.tracks)
        if (!imported.notes.empty())
            nonEmpty.push_back(&imported);

    if (nonEmpty.empty())
        return false;

    // All-or-nothing against the doc's own cap: reject before mutating anything rather than
    // adding some clips and then discovering the track has no room for the rest.
    if (track->clips.size() + nonEmpty.size() > (std::size_t)TimelineDoc::kMaxClipsPerTrack)
        return false;

    for (const auto* imported : nonEmpty) {
        const double clipLength = clipLengthBeats(*imported);

        const juce::String clipName = imported->name.isNotEmpty() ? imported->name : juce::String("Imported");
        const ClipId clip = doc.addClip(trackId, startBeat, clipLength, clipName);
        if (!clip.isValid())
            return false; // shouldn't happen given the pre-check above, but never claim success on a partial import

        for (const auto& note : imported->notes)
            doc.addNote(clip, note);
        for (const auto& lane : imported->ccLanes)
            doc.setClipControllerLane(clip, lane.controller, lane.points);
    }

    return true;
}

namespace {

// How finely a controller curve is written out: a ramp becomes one event per changed value, at most this far apart.
constexpr double kControllerExportStepBeats = 1.0 / 64.0;

// One clip's curves as CC events over [from, to) clip-relative beats, written at `tickBeat + beat`. A value is written
// when it changes, starting with the value in effect at `from`.
void addControllerEvents(juce::MidiMessageSequence& sequence, const Clip& clip, double from, double to,
                         double tickBeat) {
    for (const auto& lane : clip.ccLanes) {
        std::vector<double> beats{from};
        for (double beat = from + kControllerExportStepBeats; beat < to; beat += kControllerExportStepBeats)
            beats.push_back(beat);
        for (const auto& point : lane.points)
            if (point.beat > from && point.beat < to)
                beats.push_back(point.beat);
        std::sort(beats.begin(), beats.end());

        int last = -1;
        for (const double beat : beats) {
            const int value = juce::jlimit(0, 127, static_cast<int>(std::lround(evaluateCc(lane.points, beat))));
            if (value == last)
                continue;
            auto message = juce::MidiMessage::controllerEvent(1, lane.controller, value);
            message.setTimeStamp((double)std::llround((tickBeat + beat) * (double)MidiClipFile::kExportPpq));
            sequence.addEvent(message);
            last = value;
        }
    }
}

} // namespace

bool MidiClipFile::exportClip(const TimelineDoc& doc, ClipId clipId, juce::OutputStream& stream) {
    const Clip* clip = doc.getClip(clipId);
    if (clip == nullptr)
        return false;

    juce::MidiMessageSequence sequence;
    addControllerEvents(sequence, *clip, 0.0, clip->lengthBeats, 0.0); // first, so they precede notes on the same tick
    for (const auto& note : clip->notes) {
        const double onTick = note.startBeat * (double)kExportPpq;
        const double offTick = (note.startBeat + note.lengthBeats) * (double)kExportPpq;

        auto onMessage =
            juce::MidiMessage::noteOn(note.channel, note.pitch, (juce::uint8)juce::jlimit(1, 127, note.velocity));
        onMessage.setTimeStamp(onTick);
        sequence.addEvent(onMessage);

        auto offMessage = juce::MidiMessage::noteOff(note.channel, note.pitch);
        offMessage.setTimeStamp(offTick);
        sequence.addEvent(offMessage);
    }

    // Explicit end-of-track at the clip's own length (or the last event, whichever is later) so
    // the file's declared duration reflects the clip even when notes end early, and so it never
    // lands earlier than an overhanging note's own events (addEvent keeps the sequence timestamp-
    // sorted, so anything placed before the last event would land in the middle, not the end).
    const double endTick = std::max(clip->lengthBeats * (double)kExportPpq, sequence.getEndTime());
    auto endOfTrack = juce::MidiMessage::endOfTrack();
    endOfTrack.setTimeStamp(endTick);
    sequence.addEvent(endOfTrack);

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote(kExportPpq);
    midiFile.addTrack(sequence);
    return midiFile.writeTo(stream, 1);
}

bool MidiClipFile::exportClipToFile(const TimelineDoc& doc, ClipId clipId, const juce::File& file) {
    if (doc.getClip(clipId) == nullptr)
        return false;

    file.deleteFile();
    auto stream = file.createOutputStream();
    if (stream == nullptr)
        return false;

    return exportClip(doc, clipId, *stream);
}

namespace {

long long toTick(double beat) { return std::llround(beat * (double)MidiClipFile::kExportPpq); }

// Appends one note as a noteOn/noteOff pair at absolute-beat position [startBeat, endBeat).
void addNoteEvents(juce::MidiMessageSequence& sequence, const MidiNote& note, double startBeat, double endBeat) {
    auto on = juce::MidiMessage::noteOn(note.channel, note.pitch, (juce::uint8)juce::jlimit(1, 127, note.velocity));
    on.setTimeStamp((double)toTick(startBeat));
    sequence.addEvent(on);

    auto off = juce::MidiMessage::noteOff(note.channel, note.pitch);
    off.setTimeStamp((double)toTick(endBeat));
    sequence.addEvent(off);
}

// One MIDI timeline track as an SMF track. `origin`/`limit` are the trim range (limit < 0 = none);
// every beat is shifted by -origin so the range start lands on tick 0.
juce::MidiMessageSequence buildTrackSequence(const Track& track, double origin, double limit) {
    juce::MidiMessageSequence sequence;
    sequence.addEvent(juce::MidiMessage::textMetaEvent(3, track.name));

    const bool trimmed = limit >= 0.0;
    double endBeat = 0.0;
    for (const auto& clip : track.clips) {
        endBeat = std::max(endBeat, clip.startBeat + clip.lengthBeats);
        if (track.muted || clip.muted)
            continue;
        const double from = trimmed ? std::max(0.0, origin - clip.startBeat) : 0.0;
        const double to = trimmed ? std::min(clip.lengthBeats, limit - clip.startBeat) : clip.lengthBeats;
        if (to > from)
            addControllerEvents(sequence, clip, from, to, clip.startBeat - origin);
        for (const auto& note : clip.notes) {
            if (note.muted)
                continue;
            double start = clip.startBeat + note.startBeat;
            double end = start + note.lengthBeats;
            if (trimmed) {
                if (end <= origin || start >= limit)
                    continue;
                start = std::max(start, origin);
                end = std::min(end, limit);
            }
            addNoteEvents(sequence, note, start - origin, end - origin);
        }
    }

    if (trimmed)
        endBeat = std::min(endBeat, limit);
    const double endTick = std::max((double)toTick(std::max(endBeat - origin, 0.0)), sequence.getEndTime());
    auto endOfTrack = juce::MidiMessage::endOfTrack();
    endOfTrack.setTimeStamp(endTick);
    sequence.addEvent(endOfTrack);
    return sequence;
}

juce::MidiMessageSequence buildConductorSequence(const MidiClipFile::ArrangementExportOptions& options,
                                                 double endTick) {
    juce::MidiMessageSequence sequence;
    sequence.addEvent(juce::MidiMessage::textMetaEvent(3, "Tempo"));
    sequence.addEvent(juce::MidiMessage::tempoMetaEvent((int)std::llround(60.0e6 / options.bpm)));
    sequence.addEvent(juce::MidiMessage::timeSignatureMetaEvent(options.timeSigNumerator, options.timeSigDenominator));
    // A trimmed export starts at the range: a change before it lands on tick 0, where the last one wins.
    const double origin = options.rangeBeats.has_value() ? options.rangeBeats->first : 0.0;
    for (const auto& event : options.tempoEvents) {
        if (event.bpm <= 0.0 || (options.rangeBeats.has_value() && event.beat >= options.rangeBeats->second))
            continue;
        const double tick = (double)toTick(std::max(event.beat - origin, 0.0));
        auto tempo =
            juce::MidiMessage::tempoMetaEvent((int)std::min<long long>(0xffffff, std::llround(60.0e6 / event.bpm)));
        tempo.setTimeStamp(tick);
        sequence.addEvent(tempo);
        if (event.tempoOnly)
            continue;
        auto signature = juce::MidiMessage::timeSignatureMetaEvent(event.numerator, event.denominator);
        signature.setTimeStamp(tick);
        sequence.addEvent(signature);
    }
    endTick = std::max(endTick, sequence.getEndTime());
    auto endOfTrack = juce::MidiMessage::endOfTrack();
    endOfTrack.setTimeStamp(endTick);
    sequence.addEvent(endOfTrack);
    return sequence;
}

bool optionsAreValid(const MidiClipFile::ArrangementExportOptions& options) {
    if (!std::isfinite(options.bpm) || options.bpm <= 0.0 || options.timeSigNumerator < 1 ||
        options.timeSigDenominator < 1)
        return false;
    // The tempo meta event stores microseconds per quarter note in 24 bits.
    if (std::llround(60.0e6 / options.bpm) > 0xffffff)
        return false;
    if (options.rangeBeats.has_value()) {
        const auto [start, end] = *options.rangeBeats;
        if (!std::isfinite(start) || !std::isfinite(end) || start < 0.0 || end <= start)
            return false;
    }
    return true;
}

} // namespace

bool MidiClipFile::exportArrangement(const TimelineDoc& doc, const ArrangementExportOptions& options,
                                     juce::OutputStream& stream) {
    if (!optionsAreValid(options))
        return false;

    const double origin = options.rangeBeats ? options.rangeBeats->first : 0.0;
    const double limit = options.rangeBeats ? options.rangeBeats->second : -1.0;

    std::vector<juce::MidiMessageSequence> sequences;
    double maxEndTick = 0.0;
    for (const auto& track : doc.getTracks()) {
        if (track.kind != TrackKind::Midi)
            continue;
        sequences.push_back(buildTrackSequence(track, origin, limit));
        maxEndTick = std::max(maxEndTick, sequences.back().getEndTime());
    }

    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote(kExportPpq);
    midiFile.addTrack(buildConductorSequence(options, maxEndTick));
    for (const auto& sequence : sequences)
        midiFile.addTrack(sequence);
    return midiFile.writeTo(stream, 1);
}

bool MidiClipFile::exportArrangementToFile(const TimelineDoc& doc, const ArrangementExportOptions& options,
                                           const juce::File& file) {
    if (!optionsAreValid(options))
        return false;

    file.deleteFile();
    auto stream = file.createOutputStream();
    if (stream == nullptr)
        return false;

    return exportArrangement(doc, options, *stream);
}

// A file holds only jumps, so a ramp is written as a step every sixteenth, each at the average tempo of its own
// sixteenth: every step then ends exactly when the song does, and the file's beats keep the song's time.
void MidiClipFile::setTempoFromMap(ArrangementExportOptions& options, const TempoMapData& map) {
    constexpr double kRampStepBeats = 0.25;
    const auto& first = map.segment(0);
    options.bpm = first.ramps() ? map.averageBpm(0.0, std::min(kRampStepBeats, first.lengthBeats)) : first.bpm;
    options.timeSigNumerator = first.numerator;
    options.timeSigDenominator = first.denominator;
    options.tempoEvents.clear();
    for (int i = 0; i < map.segmentCount(); ++i) {
        const auto& s = map.segment(i);
        if (i > 0) {
            const double bpm =
                s.ramps() ? map.averageBpm(s.startBeat, s.startBeat + std::min(kRampStepBeats, s.lengthBeats)) : s.bpm;
            // A tempo change inside a bar writes no signature: a reader would start a new bar there.
            options.tempoEvents.push_back({s.startBeat, bpm, s.numerator, s.denominator, !s.startsOnBarLine()});
        }
        if (!s.ramps())
            continue;
        const double end = s.startBeat + s.lengthBeats;
        for (double beat = s.startBeat + kRampStepBeats; beat < end - 1.0e-9; beat += kRampStepBeats)
            options.tempoEvents.push_back(
                {beat, map.averageBpm(beat, std::min(beat + kRampStepBeats, end)), s.numerator, s.denominator, true});
    }
}

} // namespace synth
