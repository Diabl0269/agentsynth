// Tests for a MIDI take's live preview: MidiRecorder::drainLive / livePreview while recording, and that
// stopAndCommit writes exactly the notes the preview last showed (pairing, a note held at Stop, a loop wrap), in one
// undo step, with the ring drained during the take so a long take never overflows it. The threaded test is the one to
// run under -fsanitize=thread: the audio thread captures while the message thread drains and pairs.
//
// Timing: 48 kHz, 512-sample blocks, 120 BPM => 24000 samples per beat (TransportService's default BPM).

#include "AppUndoManager.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/MidiTakeLog.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include <atomic>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <thread>

using synth::MidiRecorder;
using synth::TimelineDoc;
using synth::TrackKind;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlock = 512;

struct Harness {
    synth::TransportService transport;
    MidiRecorder recorder;

    Harness() { transport.prepare(kSampleRate, kBlock); }

    void renderBlock(const juce::MidiBuffer& midi) {
        const auto& info = transport.tick(kBlock);
        recorder.captureBlock(midi, info);
    }
    // What the app's poll and display frames do.
    void tick() { recorder.drainLive(); }
    // Renders `blocks` blocks, `onBlock` adding the block's MIDI, draining after each like a frame would.
    template <typename Fn>
    void run(int blocks, Fn&& onBlock) {
        for (int b = 0; b < blocks; ++b) {
            juce::MidiBuffer midi;
            onBlock(b, midi);
            renderBlock(midi);
            tick();
        }
    }
};

// The committed clip as a TakeClip in absolute beats, for comparing with a preview.
synth::TakeClip committedOf(const TimelineDoc& doc, synth::TrackId track) {
    const auto* t = doc.getTrack(track);
    synth::TakeClip out;
    if (t == nullptr || t->clips.empty())
        return out;
    const auto& clip = t->clips.back();
    out.track = track;
    out.start = clip.startBeat;
    out.length = clip.lengthBeats;
    for (const auto& n : clip.notes)
        out.notes.push_back({clip.startBeat + n.startBeat, n.lengthBeats, n.pitch, n.velocity, n.channel, false});
    return out;
}

void expectSameNotes(const synth::TakeClip& preview, const synth::TakeClip& committed) {
    EXPECT_NEAR(preview.start, committed.start, 1e-9);
    EXPECT_NEAR(preview.length, committed.length, 1e-9);
    ASSERT_EQ(preview.notes.size(), committed.notes.size());
    for (size_t i = 0; i < preview.notes.size(); ++i) {
        EXPECT_NEAR(preview.notes[i].startBeat, committed.notes[i].startBeat, 1e-9) << "note " << i;
        EXPECT_NEAR(preview.notes[i].lengthBeats, committed.notes[i].lengthBeats, 1e-9) << "note " << i;
        EXPECT_EQ(preview.notes[i].pitch, committed.notes[i].pitch) << "note " << i;
        EXPECT_EQ(preview.notes[i].velocity, committed.notes[i].velocity) << "note " << i;
    }
}

} // namespace

TEST(MidiRecorderLivePreviewTest, NotesShowWhileRecordingAndHeldNoteGrows) {
    Harness h;
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);

    EXPECT_TRUE(h.recorder.livePreview().empty()) << "nothing played yet, nothing to draw";

    h.run(20, [](int b, juce::MidiBuffer& midi) {
        if (b == 4)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
    });
    auto preview = h.recorder.livePreview();
    ASSERT_EQ(preview.size(), 1u);
    ASSERT_EQ(preview[0].notes.size(), 1u);
    EXPECT_TRUE(preview[0].notes[0].held);
    const double lengthBefore = preview[0].notes[0].lengthBeats;
    EXPECT_GT(lengthBefore, 0.3) << "a held note reaches the playhead, not a stub";

    h.run(10, [](int, juce::MidiBuffer&) {});
    preview = h.recorder.livePreview();
    ASSERT_EQ(preview[0].notes.size(), 1u);
    const double grown = preview[0].notes[0].lengthBeats - lengthBefore;
    EXPECT_NEAR(grown, 10.0 * kBlock / 24000.0, 1e-6) << "the held note grew by exactly the time that passed";
}

TEST(MidiRecorderLivePreviewTest, CommittedNotesEqualTheLastPreviewIncludingANoteHeldAtStop) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);

    // Two overlapping same-pitch strikes (FIFO pairing), a chord, and one note still held when Stop comes.
    h.run(200, [](int b, juce::MidiBuffer& midi) {
        if (b == 10)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)90), 17);
        if (b == 20)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)70), 3);
        if (b == 30)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
        if (b == 60) {
            midi.addEvent(juce::MidiMessage::noteOn(1, 64, (juce::uint8)80), 0);
            midi.addEvent(juce::MidiMessage::noteOn(1, 67, (juce::uint8)81), 0);
        }
        if (b == 90) {
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 5);
            midi.addEvent(juce::MidiMessage::noteOff(1, 64), 5);
            midi.addEvent(juce::MidiMessage::noteOff(1, 67), 5);
        }
        if (b == 150)
            midi.addEvent(juce::MidiMessage::noteOn(1, 72, (juce::uint8)99), 0); // held through Stop
    });
    const auto preview = h.recorder.livePreview();
    ASSERT_EQ(preview.size(), 1u);
    ASSERT_EQ(preview[0].notes.size(), 5u);

    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    const auto committed = committedOf(doc, track);
    expectSameNotes(preview[0], committed);
    // The held note ends where the preview last drew it (the playhead), not at the last event's beat.
    EXPECT_GT(committed.notes.back().lengthBeats, 1.0);
}

TEST(MidiRecorderLivePreviewTest, NoteHeldAcrossALoopWrapEndsAtTheLoopEndInPreviewAndCommit) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.setLoop(0.0, 2.0, true));
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);

    // Beat 1.5 is sample 36000: block 70 offset 160. The loop wraps at beat 2 (block 93), the off lands after it.
    h.run(110, [](int b, juce::MidiBuffer& midi) {
        if (b == 70)
            midi.addEvent(juce::MidiMessage::noteOn(1, 62, (juce::uint8)100), 160);
    });
    auto preview = h.recorder.livePreview();
    ASSERT_EQ(preview.size(), 1u);
    ASSERT_EQ(preview[0].notes.size(), 1u);
    EXPECT_NEAR(preview[0].notes[0].lengthBeats, 0.5, 1e-6)
        << "a note still held after the wrap is drawn up to the loop end, never with a negative length";

    h.run(5, [](int b, juce::MidiBuffer& midi) {
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOff(1, 62), 0);
    });
    preview = h.recorder.livePreview();
    ASSERT_EQ(preview[0].notes.size(), 1u);
    EXPECT_FALSE(preview[0].notes[0].held);
    EXPECT_NEAR(preview[0].notes[0].lengthBeats, 0.5, 1e-6);

    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    expectSameNotes(preview[0], committedOf(doc, track));
}

TEST(MidiRecorderLivePreviewTest, LoopPassesOverlayAndMatchTheCommit) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.setLoop(0.0, 2.0, true));
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);

    // One note per pass of a 2-beat loop (93.75 blocks a pass); each pass adds its own note to the one clip.
    h.run(300, [](int b, juce::MidiBuffer& midi) {
        if (b == 10 || b == 110 || b == 210)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60 + b / 100, (juce::uint8)100), 0);
        if (b == 30 || b == 130 || b == 230)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60 + b / 100), 0);
    });
    const auto preview = h.recorder.livePreview();
    ASSERT_EQ(preview.size(), 1u);
    EXPECT_EQ(preview[0].notes.size(), 3u);
    for (const auto& n : preview[0].notes) {
        EXPECT_GT(n.lengthBeats, 0.0);
        EXPECT_LT(n.startBeat, 2.0) << "every pass lands inside the loop";
    }
    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    expectSameNotes(preview[0], committedOf(doc, track));
}

TEST(MidiRecorderLivePreviewTest, CommitIsStillOneUndoStep) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);
    h.run(60, [](int b, juce::MidiBuffer& midi) {
        if (b % 10 == 1)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60 + b / 10, (juce::uint8)100), 0);
        if (b % 10 == 6)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60 + b / 10), 0);
    });
    EXPECT_FALSE(undo.canUndo()) << "the preview writes nothing to the document";
    EXPECT_TRUE(doc.getTrack(track)->clips.empty());
    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 1u);
    ASSERT_TRUE(undo.undo());
    EXPECT_TRUE(doc.getTrack(track)->clips.empty());
    EXPECT_FALSE(undo.canUndo()) << "the whole take was one step";
}

TEST(MidiRecorderLivePreviewTest, DrainingDuringTheTakeLiftsTheRingCap) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);
    // 3000 notes = 6000 events, more than the ring holds, drained between blocks as the app does.
    h.run(3000, [](int, juce::MidiBuffer& midi) {
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
        midi.addEvent(juce::MidiMessage::noteOff(1, 60), 200);
    });
    EXPECT_FALSE(h.recorder.hadOverrun());
    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    EXPECT_EQ(doc.getTrack(track)->clips.front().notes.size(), 3000u);
}

TEST(MidiRecorderLivePreviewTest, NewTakeStartsWithAnEmptyPreview) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);
    h.run(10, [](int b, juce::MidiBuffer& midi) {
        if (b == 1)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
    });
    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    h.recorder.startRecording(track, h.transport.getPositionSnapshot().ppq);
    EXPECT_TRUE(h.recorder.livePreview().empty());
}

namespace {

// A note on and off at absolute transport samples (not beats: the loop folds beats), rendered with a drain per block,
// on a 2-beat loop whose wrap falls inside a block or, with `onBlockEdge`, exactly on a block's end (2.048 beats is 96
// blocks of 512 at 24000 samples a beat). Returns the last preview and the committed clip.
struct LoopTake {
    synth::TakeClip preview;
    synth::TakeClip committed;
    double loopEnd = 0.0;
};

LoopTake recordOnLoop(bool onBlockEdge, std::int64_t onSample, std::int64_t offSample, std::int64_t stopSample) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    LoopTake out;
    out.loopEnd = onBlockEdge ? 2.048 : 2.0;
    EXPECT_TRUE(h.transport.setLoop(0.0, out.loopEnd, true));
    EXPECT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);
    const int blocks = (int)(stopSample / kBlock);
    h.run(blocks, [&](int b, juce::MidiBuffer& midi) {
        const std::int64_t first = (std::int64_t)b * kBlock;
        if (onSample >= first && onSample < first + kBlock)
            midi.addEvent(juce::MidiMessage::noteOn(1, 62, (juce::uint8)100), (int)(onSample - first));
        if (offSample >= first && offSample < first + kBlock)
            midi.addEvent(juce::MidiMessage::noteOff(1, 62), (int)(offSample - first));
    });
    const auto preview = h.recorder.livePreview();
    EXPECT_EQ(preview.size(), 1u);
    if (!preview.empty())
        out.preview = preview[0];
    EXPECT_TRUE(h.recorder.stopAndCommit(doc, undo));
    out.committed = committedOf(doc, track);
    return out;
}

constexpr std::int64_t kBeat = 24000;

} // namespace

// A note struck early in a pass and let go LATER in the next pass than it was struck: a beat comparison sees a
// short note there, the pass shows it was held across the wrap, so it ends at the loop end.
TEST(MidiRecorderLivePreviewTest, NoteReleasedInTheNextPassAfterItsOwnBeatEndsAtTheLoopEnd) {
    for (const bool edge : {false, true}) {
        SCOPED_TRACE(edge ? "wrap on a block edge" : "wrap inside a block");
        const double loopEnd = edge ? 2.048 : 2.0;
        const auto passLength = (std::int64_t)std::llround(loopEnd * kBeat);
        const auto take = recordOnLoop(edge, kBeat / 10, passLength + 3 * kBeat / 10, passLength + kBeat);
        ASSERT_EQ(take.preview.notes.size(), 1u);
        EXPECT_NEAR(take.preview.notes[0].lengthBeats, loopEnd - 0.1, 1e-3);
        expectSameNotes(take.preview, take.committed);
    }
}

TEST(MidiRecorderLivePreviewTest, NoteStillHeldLaterInTheNextPassEndsAtTheLoopEnd) {
    for (const bool edge : {false, true}) {
        SCOPED_TRACE(edge ? "wrap on a block edge" : "wrap inside a block");
        const double loopEnd = edge ? 2.048 : 2.0;
        const auto passLength = (std::int64_t)std::llround(loopEnd * kBeat);
        // Held from beat 0.1 to beat 0.3 of the next pass, still down at Stop.
        const auto take = recordOnLoop(edge, kBeat / 10, -1, passLength + 3 * kBeat / 10);
        ASSERT_EQ(take.preview.notes.size(), 1u);
        EXPECT_TRUE(take.preview.notes[0].held);
        EXPECT_NEAR(take.preview.notes[0].lengthBeats, loopEnd - 0.1, 1e-3);
        expectSameNotes(take.preview, take.committed);
    }
}

TEST(MidiRecorderLivePreviewTest, NoteStruckLateInAPassAndHeldAcrossTheWrapEndsAtTheLoopEnd) {
    for (const bool edge : {false, true}) {
        SCOPED_TRACE(edge ? "wrap on a block edge" : "wrap inside a block");
        const double loopEnd = edge ? 2.048 : 2.0;
        const auto passLength = (std::int64_t)std::llround(loopEnd * kBeat);
        // Struck at beat 1.8, still held at beat 1.4 of the next pass: 0.4 beat before its own beat, never a stub.
        const auto take = recordOnLoop(edge, 18 * kBeat / 10, -1, passLength + 14 * kBeat / 10);
        ASSERT_EQ(take.preview.notes.size(), 1u);
        EXPECT_NEAR(take.preview.notes[0].lengthBeats, loopEnd - 1.8, 1e-3);
        expectSameNotes(take.preview, take.committed);
    }
}

// A locate back while a note is down is not a loop wrap: its release lands before its start in the same pass, and the
// note gets the floor in preview and commit alike, never a negative length.
TEST(MidiRecorderLivePreviewTest, ANoteReleasedAfterALocateBackIsNeverNegative) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);
    h.run(100, [](int b, juce::MidiBuffer& midi) {
        if (b == 95)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
    });
    ASSERT_TRUE(h.transport.locateBeat(0.0));
    h.run(10, [](int b, juce::MidiBuffer& midi) {
        if (b == 5)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    });
    const auto preview = h.recorder.livePreview();
    ASSERT_EQ(preview.size(), 1u);
    ASSERT_EQ(preview[0].notes.size(), 1u);
    EXPECT_GT(preview[0].notes[0].lengthBeats, 0.0);
    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    expectSameNotes(preview[0], committedOf(doc, track));
}

// The thread contract: the audio thread captures every block while the message thread drains and pairs at its own
// pace. Run under -fsanitize=thread; without it, it still checks nothing is lost or doubled.
TEST(MidiRecorderLivePreviewTest, AudioThreadCapturesWhileMessageThreadDrains) {
    Harness h;
    TimelineDoc doc;
    AppUndoManager undo;
    const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
    ASSERT_TRUE(h.transport.play());
    h.recorder.startRecording(track, 0.0);

    constexpr int kBlocks = 1500; // 3000 events: fewer than the ring holds, so a slow drain can never drop one
    std::atomic<bool> done{false};
    std::thread audio([&] {
        for (int b = 0; b < kBlocks; ++b) {
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 40 + b % 40, (juce::uint8)100), 0);
            midi.addEvent(juce::MidiMessage::noteOff(1, 40 + b % 40), 300);
            h.renderBlock(midi);
            if (b % 64 == 0)
                std::this_thread::yield();
        }
        done.store(true, std::memory_order_release);
    });
    size_t shown = 0;
    while (!done.load(std::memory_order_acquire)) {
        h.tick();
        const auto preview = h.recorder.livePreview();
        if (!preview.empty()) {
            EXPECT_GE(preview[0].notes.size(), shown) << "a preview never loses a note it showed";
            shown = preview[0].notes.size();
        }
    }
    audio.join();
    EXPECT_FALSE(h.recorder.hadOverrun());
    ASSERT_TRUE(h.recorder.stopAndCommit(doc, undo));
    EXPECT_EQ(doc.getTrack(track)->clips.front().notes.size(), (size_t)kBlocks);
}
