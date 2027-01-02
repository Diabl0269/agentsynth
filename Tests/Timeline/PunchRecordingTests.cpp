// Tests for punch in/out (docs/timeline/punch.md): the range on the transport document, the commands that set it, where
// a take lands under it, and what a MIDI take replaces. The audio flow end to end is in MainComponentAudioTakesTests.
//
// Arithmetic: 48 kHz, 512-sample blocks, 120 BPM => 24000 samples per beat.

#include "AppUndoManager.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/MidiTakeLog.h"
#include "Timeline/PunchReplace.h"
#include "Timeline/TakePlacement.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/PunchCommands.h"
#include "Transport/TransportDoc.h"
#include "Transport/TransportService.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <tuple>

using synth::PunchWindow;
using synth::TimelineDoc;
using synth::TrackKind;
using synth::TransportDoc;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr int kSamplesPerBeat = 24000;

using Events = std::vector<std::tuple<double, bool, int>>; // beat, note-on?, pitch

struct Rig {
    synth::TransportService transport;
    synth::MidiRecorder recorder;
    TimelineDoc doc;
    AppUndoManager undo;
    synth::TrackId track;

    Rig() {
        transport.prepare(kRate, kBlock);
        track = doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clip = doc.addClip(track, 0.0, 8.0, "Existing");
        for (const auto& [beat, pitch] : {std::pair{1.0, 50}, std::pair{3.5, 52}, std::pair{6.0, 54}}) {
            synth::MidiNote note;
            note.startBeat = beat;
            note.lengthBeats = 0.25;
            note.pitch = pitch;
            doc.addNote(clip, note);
        }
    }

    // Renders blocks until the clock passes `beat`, sending the note events that fall in each block.
    void renderTo(double beat, const Events& events) {
        while (transport.getPositionSnapshot().ppq < beat) {
            const auto first = (std::int64_t)std::llround(transport.getPositionSnapshot().ppq * kSamplesPerBeat);
            juce::MidiBuffer midi;
            for (const auto& [at, on, pitch] : events) {
                const auto sample = (std::int64_t)(at * kSamplesPerBeat);
                if (sample >= first && sample < first + kBlock)
                    midi.addEvent(on ? juce::MidiMessage::noteOn(1, pitch, (juce::uint8)100)
                                     : juce::MidiMessage::noteOff(1, pitch),
                                  (int)(sample - first));
            }
            const auto& info = transport.tick(kBlock);
            recorder.captureBlock(midi, info);
        }
    }

    void start(const PunchWindow& punch, double punchInBeat = 0.0) {
        recorder.startRecording({{track, synth::MidiRecorder::kAnySource, 0}}, punchInBeat, punch);
    }

    std::vector<int> pitchesIn(double from, double to) const {
        std::vector<int> out;
        for (const auto& clip : doc.getTrack(track)->clips)
            for (const auto& note : clip.notes) {
                const auto at = clip.startBeat + note.startBeat;
                if (at >= from && at < to)
                    out.push_back(note.pitch);
            }
        std::sort(out.begin(), out.end());
        return out;
    }
};

PunchWindow window(double start, double end) {
    PunchWindow w;
    w.startBeat = start;
    w.endBeat = end;
    w.secondsPerBeat = 0.5;
    w.on = true;
    return w;
}

} // namespace

// ---- The document ---------------------------------------------------------------------------------------------

TEST(PunchDocTest, RoundTripsAndStaysAbsentWithoutRange) {
    TransportDoc plain;
    EXPECT_FALSE(juce::JSON::toString(plain.toVar()).contains("punch"))
        << "a project without a punch range saves byte-identically";

    TransportDoc punched;
    punched.punchStartBeat = 4.0;
    punched.punchEndBeat = 8.0;
    punched.punchEnabled = true;
    TransportDoc back;
    ASSERT_TRUE(back.fromVar(punched.toVar()));
    EXPECT_TRUE(back == punched);
    EXPECT_TRUE(back.punching());
}

TEST(PunchDocTest, MalformedPunchDropsOnlyThePunch) {
    TransportDoc punched;
    punched.punchStartBeat = 8.0;
    punched.punchEndBeat = 4.0; // backwards
    punched.punchEnabled = true;
    TransportDoc back;
    ASSERT_TRUE(back.fromVar(punched.toVar()));
    EXPECT_FALSE(back.hasPunchRange());
    EXPECT_FALSE(back.punchEnabled);
}

TEST(PunchDocTest, ServiceRejectsRangesShorterThanTheMinimum) {
    synth::TransportService transport;
    EXPECT_TRUE(transport.setPunch(4.0, 8.0, true));
    EXPECT_TRUE(transport.getDocumentState().punching());
    transport.setPunch(4.0, 4.01, true);
    EXPECT_FALSE(transport.getDocumentState().hasPunchRange());
    EXPECT_FALSE(transport.getDocumentState().punching());
}

// ---- The commands ---------------------------------------------------------------------------------------------

TEST(PunchCommandsTest, ToggleSeedsFromLoopThenSelectionThenBar) {
    synth::TempoMapData map;
    TransportDoc doc;

    doc.loopEnabled = true;
    doc.loopStartBeat = 8.0;
    doc.loopEndBeat = 12.0;
    auto edit = synth::togglePunch(doc, std::nullopt, 2.0, map);
    EXPECT_TRUE(edit.changed);
    EXPECT_DOUBLE_EQ(edit.after.punchStartBeat, 8.0);
    EXPECT_DOUBLE_EQ(edit.after.punchEndBeat, 12.0);
    EXPECT_TRUE(edit.after.punchEnabled);

    doc.loopEnabled = false;
    edit = synth::togglePunch(doc, std::pair{16.0, 20.0}, 2.0, map);
    EXPECT_DOUBLE_EQ(edit.after.punchStartBeat, 16.0);
    EXPECT_DOUBLE_EQ(edit.after.punchEndBeat, 20.0);

    edit = synth::togglePunch(doc, std::nullopt, 6.0, map);
    EXPECT_DOUBLE_EQ(edit.after.punchStartBeat, 4.0) << "the bar holding the playhead";
    EXPECT_DOUBLE_EQ(edit.after.punchEndBeat, 8.0);

    const auto off = synth::togglePunch(edit.after, std::nullopt, 6.0, map);
    EXPECT_FALSE(off.after.punchEnabled);
    EXPECT_TRUE(off.after.hasPunchRange()) << "off keeps the range for the next time";
}

TEST(PunchCommandsTest, RefusalsSayWhy) {
    synth::TempoMapData map;
    TransportDoc doc;
    doc.loopEndBeat = doc.loopStartBeat; // no loop range
    const auto noLoop = synth::punchToLoop(doc, map);
    EXPECT_FALSE(noLoop.changed);
    EXPECT_TRUE(noLoop.message.isNotEmpty());
    const auto noSelection = synth::punchToSelection(doc, std::nullopt, map);
    EXPECT_FALSE(noSelection.changed);
    EXPECT_TRUE(noSelection.message.isNotEmpty());
    const auto nothingToClear = synth::clearPunch(doc);
    EXPECT_FALSE(nothingToClear.changed);
    EXPECT_TRUE(nothingToClear.message.isNotEmpty());
}

TEST(PunchCommandsTest, ClearForgetsTheRange) {
    TransportDoc doc;
    doc.punchStartBeat = 4.0;
    doc.punchEndBeat = 8.0;
    doc.punchEnabled = true;
    const auto edit = synth::clearPunch(doc);
    EXPECT_TRUE(edit.changed);
    EXPECT_FALSE(edit.after.hasPunchRange());
    EXPECT_FALSE(edit.after.punchEnabled);
}

// ---- Audio placement ------------------------------------------------------------------------------------------

TEST(PunchPlacementTest, ClipEndsAtPunchOut) {
    synth::TakePlacementInput in;
    in.takeLengthSamples = 8 * kSamplesPerBeat;
    in.captureStartValid = true;
    in.captureStartTimelineSample = 0;
    in.sampleRate = kRate;
    in.punchInBeat = 2.0;
    in.punchOutBeat = 4.0;
    const auto placement = synth::computeTakePlacement(in);
    ASSERT_TRUE(placement.hasContent);
    EXPECT_NEAR(placement.clipStartBeat, 2.0, 1e-6);
    EXPECT_NEAR(placement.clipLengthBeats, 2.0, 1e-6);
}

TEST(PunchPlacementTest, TakeAfterPunchOutHasNoContent) {
    synth::TakePlacementInput in;
    in.takeLengthSamples = 4 * kSamplesPerBeat;
    in.captureStartValid = true;
    in.captureStartTimelineSample = 6 * kSamplesPerBeat;
    in.sampleRate = kRate;
    in.punchInBeat = 2.0;
    in.punchOutBeat = 4.0;
    EXPECT_FALSE(synth::computeTakePlacement(in).hasContent);
}

TEST(PunchPlacementTest, NoPunchOutIsUnchanged) {
    synth::TakePlacementInput in;
    in.takeLengthSamples = 4 * kSamplesPerBeat;
    in.captureStartValid = true;
    in.captureStartTimelineSample = 0;
    in.sampleRate = kRate;
    const auto placement = synth::computeTakePlacement(in);
    ASSERT_TRUE(placement.hasContent);
    EXPECT_NEAR(placement.clipLengthBeats, 4.0, 1e-6);
}

// ---- Replacing a range ----------------------------------------------------------------------------------------

TEST(PunchReplaceTest, ClearsOnlyTheRangeAndKeepsBothEdges) {
    Rig rig;
    EXPECT_TRUE(synth::clearRangeForPunch(rig.doc, rig.track, 3.0, 4.0, 0.5));
    EXPECT_EQ(rig.pitchesIn(0.0, 3.0), (std::vector<int>{50}));
    EXPECT_EQ(rig.pitchesIn(3.0, 4.0), std::vector<int>{}) << "the note at 3.5 went with the range";
    EXPECT_EQ(rig.pitchesIn(4.0, 8.0), (std::vector<int>{54}));
}

TEST(PunchReplaceTest, NothingInRangeChangesNothing) {
    Rig rig;
    EXPECT_FALSE(synth::clearRangeForPunch(rig.doc, rig.track, 20.0, 24.0, 0.5));
    EXPECT_EQ(rig.doc.getTrack(rig.track)->clips.size(), 1u);
}

// ---- A MIDI take under a punch --------------------------------------------------------------------------------

TEST(PunchMidiTest, OnlyTheRangeIsCapturedAndTheRestIsUntouched) {
    Rig rig;
    ASSERT_TRUE(rig.transport.play());
    rig.start(window(3.0, 4.0));
    rig.renderTo(5.0, {{2.0, true, 60},
                       {2.25, false, 60}, // before the range: dropped
                       {3.25, true, 62},
                       {3.5, false, 62}, // inside
                       {3.75, true, 64},
                       {4.5, false, 64}, // held past the end: cut there
                       {4.25, true, 65},
                       {4.75, false, 65}}); // after the end: dropped
    ASSERT_TRUE(rig.recorder.stopAndCommit(rig.doc, rig.undo));

    EXPECT_EQ(rig.pitchesIn(3.0, 4.0), (std::vector<int>{62, 64})) << "the range holds only what was played in it";
    EXPECT_EQ(rig.pitchesIn(0.0, 3.0), (std::vector<int>{50})) << "before the range is as it was";
    EXPECT_EQ(rig.pitchesIn(4.0, 8.0), (std::vector<int>{54})) << "after the range is as it was";

    for (const auto& clip : rig.doc.getTrack(rig.track)->clips)
        for (const auto& note : clip.notes)
            if (note.pitch == 64)
                EXPECT_LE(clip.startBeat + note.startBeat + note.lengthBeats, 4.0 + 1e-6);
}

TEST(PunchMidiTest, OneUndoStepRestoresTheOldContent) {
    Rig rig;
    ASSERT_TRUE(rig.transport.play());
    rig.start(window(3.0, 4.0));
    rig.renderTo(4.5, {{3.25, true, 62}, {3.5, false, 62}});
    ASSERT_TRUE(rig.recorder.stopAndCommit(rig.doc, rig.undo));
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_FALSE(rig.undo.canUndo()) << "the replace and the new clip are one step";
    EXPECT_EQ(rig.pitchesIn(0.0, 8.0), (std::vector<int>{50, 52, 54}));
    EXPECT_EQ(rig.doc.getTrack(rig.track)->clips.size(), 1u);
}

TEST(PunchMidiTest, PreviewMatchesTheCommit) {
    Rig rig;
    ASSERT_TRUE(rig.transport.play());
    rig.start(window(3.0, 4.0));
    rig.renderTo(5.0, {{3.25, true, 62}, {3.5, false, 62}, {3.75, true, 64}, {4.5, false, 64}});
    rig.recorder.drainLive();
    const auto preview = rig.recorder.livePreview();
    ASSERT_EQ(preview.size(), 1u);
    ASSERT_TRUE(rig.recorder.stopAndCommit(rig.doc, rig.undo));
    const auto* committed = [&]() -> const synth::Clip* {
        for (const auto& clip : rig.doc.getTrack(rig.track)->clips)
            if (clip.startBeat == 3.0)
                return &clip;
        return nullptr;
    }();
    ASSERT_NE(committed, nullptr);
    EXPECT_NEAR(committed->lengthBeats, 1.0, 1e-6);
    EXPECT_EQ(committed->notes.size(), 2u);
}

TEST(PunchMidiTest, TakeBeginningAfterTheRangeRecordsNothing) {
    Rig rig;
    rig.transport.locateBeat(6.0);
    ASSERT_TRUE(rig.transport.play());
    rig.start(window(4.0, 4.0), 6.0);
    rig.renderTo(7.0, {{6.25, true, 66}, {6.5, false, 66}});
    rig.recorder.stopAndCommit(rig.doc, rig.undo);
    EXPECT_EQ(rig.pitchesIn(0.0, 8.0), (std::vector<int>{50, 52, 54}));
    EXPECT_FALSE(rig.undo.canUndo());
}

TEST(PunchMidiTest, PunchOffRecordsAsBefore) {
    Rig rig;
    ASSERT_TRUE(rig.transport.play());
    rig.start(PunchWindow{});
    rig.renderTo(5.0, {{2.0, true, 60}, {2.25, false, 60}});
    ASSERT_TRUE(rig.recorder.stopAndCommit(rig.doc, rig.undo));
    EXPECT_EQ(rig.pitchesIn(2.0, 3.0), (std::vector<int>{60}));
}

// ---- A take made in one loop pass, as a punch recorded by playing is -------------------------------------------

TEST(PunchMidiTest, ATakeOfOnePassDropsWhatALaterPassPlays) {
    Rig rig;
    rig.transport.setLoop(0.0, 4.0, true);
    ASSERT_TRUE(rig.transport.play());
    auto punch = window(1.0, 2.0);
    punch.onlyPass = 0;
    rig.start(punch);
    rig.renderTo(3.0, {{1.25, true, 60}, {1.5, false, 60}});
    while (rig.transport.getPositionSnapshot().ppq > 1.0) // round the loop, back to its start
        rig.recorder.captureBlock({}, rig.transport.tick(kBlock));
    rig.renderTo(3.0, {{1.25, true, 72}, {1.5, false, 72}});
    ASSERT_TRUE(rig.recorder.stopAndCommit(rig.doc, rig.undo));
    EXPECT_EQ(rig.pitchesIn(1.0, 2.0), (std::vector<int>{60}));
}

TEST(PunchMidiTest, ATakeOfOnePassEndsWhereThePlayheadIsMoved) {
    Rig rig;
    ASSERT_TRUE(rig.transport.play());
    auto punch = window(1.0, 4.0);
    punch.onlyPass = 0;
    rig.start(punch);
    rig.renderTo(2.0, {{1.25, true, 60}, {1.5, false, 60}});
    rig.transport.locateBeat(3.0);
    rig.recorder.captureBlock({}, rig.transport.tick(kBlock));
    rig.renderTo(3.9, {{3.25, true, 72}, {3.5, false, 72}});
    ASSERT_TRUE(rig.recorder.stopAndCommit(rig.doc, rig.undo));
    EXPECT_EQ(rig.pitchesIn(1.0, 2.0), (std::vector<int>{60}));
    EXPECT_EQ(rig.pitchesIn(2.0, 8.0), (std::vector<int>{52, 54})) << "past the jump nothing is recorded or replaced";
}
