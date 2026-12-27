#pragma once

// A hum with one of each thing the clip fixes put right, shared by the fix tests of the engine, the piano roll and the
// clip lanes. Header-only; not registered in a CMake list.

#include "Music/MusicalScale.h"
#include "Timeline/Melody/HumTake.h"
#include "Timeline/Melody/TakeFixes.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <memory>

namespace synth::test {

inline const MusicalScale kAMinor{9, 0x5AD, "Natural Minor"};

// The design's hum at 120 bpm, in eighths: an out-of-key B flat, an octave slip (the high one) and a stray.
inline melody::HumTake messyHum() {
    melody::HumTake take;
    take.secondsPerBeat = 0.5;
    take.lengthBeats = 8.0;
    const auto sing = [&](double beat, double beats, float midi) {
        take.notes.push_back({beat * 0.5, (beat + beats) * 0.5, midi, -20.0f});
    };
    sing(0.06, 0.8, 57.0f);
    sing(1.03, 0.45, 58.0f);
    sing(1.56, 0.4, 60.0f);
    sing(2.05, 0.8, 64.0f);
    sing(3.07, 0.4, 62.0f);
    sing(3.56, 0.4, 76.0f);
    sing(4.02, 0.8, 60.0f);
    sing(5.06, 0.1, 66.0f);
    sing(5.55, 0.4, 59.0f);
    sing(6.04, 0.8, 57.0f);
    return take;
}

/** What Convert to MIDI leaves: a clip of 8 beats holding the notes as sung, and the take. */
inline ClipId addHummedClip(TimelineDoc& doc, TrackId track, const melody::HumTake& take, double startBeat = 0.0) {
    const auto id = doc.addClip(track, startBeat, 8.0, "Melody");
    for (const auto& sung : melody::takeMelody(take)) {
        MidiNote note;
        note.startBeat = sung.startBeat;
        note.lengthBeats = sung.lengthBeats;
        note.pitch = sung.pitch;
        note.velocity = sung.velocity;
        doc.addNote(id, note);
    }
    doc.setClipHumTake(id, std::make_shared<const melody::HumTake>(take));
    return id;
}

} // namespace synth::test
