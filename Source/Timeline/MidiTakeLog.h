#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <cstdint>
#include <vector>

namespace synth {

/** One note-on or note-off a MIDI take captured, in absolute beats; target -1 is a position mark with no note. */
struct MidiTakeEvent {
    int target = 0;
    double beat = 0.0;
    double loopEndBeat = 0.0; // the loop's end when the event was captured while looping, else 0
    int pass = 0;             // loop passes since the take began
    int pitch = 0;
    int velocity = 0;
    int channel = 1;
    bool isNoteOn = false;
};

/** A paired note in absolute beats. `held`: no note-off yet, so it ends at the take's latest position. */
struct RecordedNote {
    double startBeat;
    double lengthBeats;
    int pitch;
    int velocity;
    int channel;
    bool held = false;
};

/** One target's clip: its track, the whole beats its notes span and the notes. */
struct TakeClip {
    TrackId track;
    double start = 0.0;
    double length = 0.0;
    std::vector<RecordedNote> notes;
    double liveEnd = 0.0; // a live preview only: where the take is now (its playhead), 0 for a committed clip
};

/** Where a take is now: a beat and the loop pass it is in. */
struct TakePosition {
    double beat = 0.0;
    int pass = 0;
};

/** A punch range a take records inside, in beats: the clip a take makes is exactly [startBeat, endBeat), and what the
 *  clips there held is replaced. `secondsPerBeat` is only the tempo `TimelineDoc::deleteRange` asks every caller for.
 */
struct PunchWindow {
    double startBeat = 0.0;
    double endBeat = 0.0;
    double secondsPerBeat = 0.5;
    /** False: the take is not punched. True with an empty range (a take that began after the range's end): it records
     *  nothing at all. */
    bool on = false;
    /** The one loop pass the take is made in, counted from where recording began; such a take also ends where the
     *  playhead is moved. -1: every pass counts. */
    int onlyPass = -1;

    bool active() const noexcept { return on; }
};

/** Keeps only what the punch range holds, in place: a note struck at or after the end is dropped, one that runs past it
 *  ends there, and one left shorter than `minLength` by the cut is dropped too (a sliver struck in the range's last
 *  instant, not a played note). Notes before the start never arrive (the recorder filters them), but are dropped. */
void clipNotesToPunch(std::vector<RecordedNote>& notes, const PunchWindow& window, double minLength);

// Pairs a take's events, oldest first, into notes; a still-open note ends at `now`. See the unit for the rules.
std::vector<RecordedNote> pairNotes(const std::vector<MidiTakeEvent>& events, TakePosition now, double minLength);

// The clip a target's notes make (`notes` must not be empty): floor of the first start to ceil of the last end.
TakeClip takeClip(TrackId track, std::vector<RecordedNote> notes, double minLength);

// The clip a punched take makes: the punch range itself, from where the take began to where it ended (`takeEnd` is the
// beat it stopped at, or the range's end when it ran on or looped), however few notes it holds. `notes` must not be
// empty and are already clipped to the range.
TakeClip punchTakeClip(TrackId track, std::vector<RecordedNote> notes, const PunchWindow& window, double takeEnd,
                       double minLength);

/**
 * @brief A MIDI take's events so far, on the message thread: what the live preview draws and the commit pairs.
 *
 * Message thread only. The take is where its newest event is (the recorder adds a position mark every block), so a
 * note still held ends there in the preview and in the committed clip alike.
 */
class MidiTakeLog {
public:
    void clear();
    void append(const MidiTakeEvent& event); // events in the order they were played

    const std::vector<MidiTakeEvent>& events() const noexcept { return events_; }
    TakePosition now() const noexcept { return now_; }

private:
    std::vector<MidiTakeEvent> events_; // notes only; position marks just move `now_`
    TakePosition now_;
};

} // namespace synth
