#include "MidiTakeLog.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace synth {

namespace {

// Where a note struck at `on` ends when the take is at `end`. A take that wrapped round its loop since the note began
// (a later pass) closes it at the loop end it was struck in, so a note held across the wrap keeps the length it had up
// to the wrap, never a negative or a too-short one; with no loop end to close at, it gets the floor.
double noteEnd(const MidiTakeEvent& on, TakePosition end) {
    if (end.pass <= on.pass)
        return end.beat;
    return on.loopEndBeat > on.beat ? on.loopEndBeat : on.beat;
}

} // namespace

// FIFO per (pitch, channel): an off closes the earliest still-open on for that key, so overlapping same-pitch
// retriggers pair up in the order they were struck. Anything still open never got a note-off and ends at `now`
// (marked held); a stray off with no on is ignored. A held or loop-closed note is at least `minLength` long. A note
// whose off (or `now`) is in a later loop pass ends at its own loop end (noteEnd). The live preview and the commit both
// pair through here, so the notes drawn while recording are the notes the clip gets.
std::vector<RecordedNote> pairNotes(const std::vector<MidiTakeEvent>& events, TakePosition now, double minLength) {
    std::vector<RecordedNote> notes;
    notes.reserve(events.size() / 2 + 1);
    std::map<std::pair<int, int>, std::vector<MidiTakeEvent>> open;
    for (const auto& e : events) {
        const auto key = std::make_pair(e.pitch, e.channel);
        if (e.isNoteOn) {
            open[key].push_back(e);
            continue;
        }
        auto it = open.find(key);
        if (it == open.end() || it->second.empty())
            continue;
        const MidiTakeEvent on = it->second.front();
        it->second.erase(it->second.begin());
        // A played note keeps its exact length, however short. One closed at a loop end, or released after a locate
        // back (the off's beat before the on's in the same pass), gets the floor, never a negative length.
        const double length = noteEnd(on, {e.beat, e.pass}) - on.beat;
        const bool floored = e.pass > on.pass || length <= 0.0;
        notes.push_back(
            {on.beat, floored ? std::max(length, minLength) : length, on.pitch, on.velocity, on.channel, false});
    }
    for (auto& [key, opens] : open) {
        juce::ignoreUnused(key);
        for (const auto& on : opens) {
            const double end = noteEnd(on, now);
            notes.push_back({on.beat, std::max(end - on.beat, minLength), on.pitch, on.velocity, on.channel, true});
        }
    }
    std::stable_sort(notes.begin(), notes.end(),
                     [](const RecordedNote& a, const RecordedNote& b) { return a.startBeat < b.startBeat; });
    return notes;
}

TakeClip takeClip(TrackId track, std::vector<RecordedNote> notes, double minLength) {
    double clipStart = notes.front().startBeat;
    double clipEnd = notes.front().startBeat + notes.front().lengthBeats;
    for (const auto& n : notes) {
        clipStart = std::min(clipStart, n.startBeat);
        clipEnd = std::max(clipEnd, n.startBeat + n.lengthBeats);
    }
    clipStart = std::floor(clipStart);
    clipEnd = std::ceil(clipEnd);
    return {track, clipStart, std::max(clipEnd - clipStart, minLength), std::move(notes)};
}

void clipNotesToPunch(std::vector<RecordedNote>& notes, const PunchWindow& window, double minLength) {
    notes.erase(std::remove_if(notes.begin(), notes.end(),
                               [&](RecordedNote& n) {
                                   if (n.startBeat < window.startBeat || n.startBeat >= window.endBeat)
                                       return true;
                                   n.lengthBeats = std::min(n.lengthBeats, window.endBeat - n.startBeat);
                                   return n.lengthBeats < minLength;
                               }),
                notes.end());
}

TakeClip punchTakeClip(TrackId track, std::vector<RecordedNote> notes, const PunchWindow& window, double takeEnd,
                       double minLength) {
    const double end = std::clamp(takeEnd, window.startBeat, window.endBeat);
    return {track, window.startBeat, std::max(end - window.startBeat, minLength), std::move(notes)};
}

void MidiTakeLog::clear() {
    events_.clear();
    now_ = {};
}

void MidiTakeLog::append(const MidiTakeEvent& event) {
    now_ = {event.beat, event.pass};
    if (event.target >= 0)
        events_.push_back(event);
}

} // namespace synth
