// The cells of a drum clip across a time-signature change: they start on the timeline's own grid lines, and playback's
// swing, per-drum length and conditions count the same cells. A clip with one bar length keeps cells of n * step.

#include "Modules/Envelope/NoteLength.h"
#include "Timeline/DrumCellGrid.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TimelineViewState.h"
#include <gtest/gtest.h>
#include <set>

using synth::DrumCellGrid;
using synth::NoteKind;
using synth::OwnStep;
using synth::TempoMapData;
using synth::TimelineSnapshot;
using Snap = synth::ui::TimelineViewState::Snap;

namespace {

constexpr int kKick = 36;
constexpr OwnStep kDottedEighth{0, {NoteKind::dotted, 8}};

// 4/4, then 7/8 (3.5 beats a bar) from `bar` on.
TempoMapData sevenEightFrom(int bar) {
    synth::TempoChangeList changes;
    changes.put({bar, 0.0, 7, 8});
    return {120.0, 4, 4, changes};
}

// The timeline's grid lines inside [from, to), from its own snapping.
std::vector<double> timelineLines(const TempoMapData& meter, Snap snap, double from, double to) {
    synth::ui::TimelineViewState view;
    view.meter = &meter;
    view.snap = snap;
    view.snapEnabled = true;
    std::set<long long> lines;
    for (double beat = from; beat < to; beat += 0.01)
        if (const double line = view.snapBeat(beat, 4.0); line > from - 1e-6 && line < to - 1e-6)
            lines.insert(std::llround(line * 1e6));
    std::vector<double> out;
    for (const auto line : lines)
        out.push_back(static_cast<double>(line) / 1e6);
    return out;
}

struct Song {
    synth::TimelineDoc doc;
    synth::ClipId clip;

    Song(double start, double length)
        : clip(doc.addClip(doc.addTrack(synth::TrackKind::Midi, "Drums"), start, length, "Beat")) {}

    synth::NoteId add(double beat, int pitch = kKick) {
        synth::MidiNote note;
        note.startBeat = beat;
        note.lengthBeats = 0.1;
        note.pitch = pitch;
        return doc.addNote(clip, note);
    }
    std::vector<double> starts(const TempoMapData* meter) const {
        const auto snapshot = TimelineSnapshot::buildFrom(doc, 4.0, {}, meter);
        EXPECT_TRUE(snapshot->selfCheck());
        std::vector<double> out;
        for (const auto& note : snapshot->notes)
            out.push_back(note.startBeat);
        return out;
    }
};

void expectBeats(const std::vector<double>& actual, const std::vector<double>& expected) {
    ASSERT_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
        EXPECT_NEAR(actual[i], expected[i], 1e-9) << i;
}

} // namespace

// Regression test for FRO3213: drum cells ran on over the bar line of a time-signature change, off the timeline's grid.
TEST(DrumCellGridTest, CellsStartOnTheTimelinesOwnLinesAcrossASignatureChange) {
    const struct {
        const char* name;
        Snap snap;
        double step;
    } grids[] = {{"1/16T", Snap::SixteenthTriplet, 1.0 / 6.0},
                 {"1/8D", Snap::EighthDotted, 0.75},
                 {"1/16", Snap::Sixteenth, 0.25},
                 {"1/4T", Snap::QuarterTriplet, 2.0 / 3.0}};
    const auto meter = sevenEightFrom(2); // beat 8
    for (const auto& grid : grids)
        for (const double clipStart : {4.0, 0.0, 5.5}) { // on a bar line, on the song's start, inside a bar
            SCOPED_TRACE(juce::String(grid.name) + " from " + juce::String(clipStart));
            const double length = 15.0 - clipStart;
            const DrumCellGrid cells(clipStart, length, grid.step, &meter);
            ASSERT_TRUE(cells.restartsAtBars());
            std::vector<double> expected = timelineLines(meter, grid.snap, clipStart, 15.0);
            if (expected.front() > clipStart + 1e-6)
                expected.insert(expected.begin(), clipStart); // the clip starts inside a cell
            ASSERT_EQ(cells.count(), static_cast<int>(expected.size()));
            for (int i = 0; i < cells.count(); ++i) {
                EXPECT_NEAR(clipStart + cells.start(i), expected[(size_t)i], 1e-5) << i;
                EXPECT_NEAR(cells.end(i), cells.start(i + 1), 1e-9) << "no gap after cell " << i;
                EXPECT_EQ(cells.cellOf(cells.start(i)), i);
                EXPECT_EQ(cells.cellOf(cells.start(i) + cells.length(i) * 0.9), i);
                EXPECT_NEAR(cells.beatAt(cells.positionOf(cells.start(i) + 0.01)), cells.start(i) + 0.01, 1e-9);
            }
        }
}

TEST(DrumCellGridTest, AClipWithOneBarLengthKeepsCellsOfOneLengthAndTheSameSound) {
    const auto meter = sevenEightFrom(2);
    Song song(0.0, 8.0); // ends on the change
    for (int i = 0; i < 10; ++i)
        song.add(0.75 * i);
    song.doc.setClipDrumStep(song.clip, kDottedEighth.step);
    song.doc.setClipSwing(song.clip, 0.6, kDottedEighth);
    song.doc.setClipRowLength(song.clip, kKick, 3, kDottedEighth);
    EXPECT_EQ(song.starts(&meter), song.starts(nullptr));

    const DrumCellGrid cells(0.0, 8.0, 0.75, &meter);
    EXPECT_FALSE(cells.restartsAtBars());
    EXPECT_EQ(cells.count(), 11);
    for (int i = 0; i < 11; ++i)
        EXPECT_EQ(cells.start(i), i * 0.75);
    EXPECT_FALSE(DrumCellGrid(8.0, 7.0, 0.75, &meter).restartsAtBars()) << "a clip wholly after the change";

    synth::TempoChangeList tempoOnly;
    tempoOnly.put({1, 90.0});
    const TempoMapData tempoMap(120.0, 4, 4, tempoOnly);
    EXPECT_FALSE(DrumCellGrid(0.0, 8.0, 0.75, &tempoMap).restartsAtBars()) << "a tempo change moves no bar line";
}

// In 1/8D a 4/4 bar holds five whole cells and one of 0.25; the bar after the change starts a new count.
TEST(DrumCellGridTest, SwingCountsFromEachBarLineAndFitsAShortCell) {
    const auto meter = sevenEightFrom(1);
    Song song(0.0, 7.5);
    for (const double beat : {0.0, 0.75, 3.75, 4.0, 4.75, 5.5})
        song.add(beat);
    song.doc.setClipSwing(song.clip, 0.6, kDottedEighth);
    // 0.75 * 0.2 = 0.15 late; the sixth cell is 0.25 long, so 0.05 late.
    expectBeats(song.starts(&meter), {0.0, 0.9, 3.8, 4.0, 4.9, 5.5});
}

TEST(DrumCellGridTest, ADrumsLengthRepeatsByCellsAndLeavesOutAHitAShorterCellHasNoRoomFor) {
    const auto meter = sevenEightFrom(1);
    Song song(0.0, 7.5);
    song.add(0.0);
    song.add(0.75 + 0.5);
    song.doc.setClipRowLength(song.clip, kKick, 2, kDottedEighth);
    // Cells: 0, .75, 1.5, 2.25, 3, 3.75 (short) | 4, 4.75, 5.5, 6.25, 7 (short).
    expectBeats(song.starts(&meter), {0.0, 1.25, 1.5, 2.75, 3.0, 4.0, 5.25, 5.5, 6.75, 7.0});

    const DrumCellGrid cells(0.0, 7.5, 0.75, &meter);
    EXPECT_NEAR(cells.repeatSource(4.75, 2), 0.75, 1e-9);
    EXPECT_NEAR(cells.repeatSource(5.5, 2), 0.0, 1e-9);
}

TEST(DrumCellGridTest, TheGridOnScreenDoesNotChangeTheSoundOfAClipAcrossTheChange) {
    const auto meter = sevenEightFrom(1);
    Song song(0.0, 7.5);
    for (const double beat : {0.0, 0.75, 4.75, 5.5})
        song.add(beat);
    song.doc.setClipSwing(song.clip, 0.6, kDottedEighth);
    song.doc.setClipRowLength(song.clip, kKick, 6, kDottedEighth);
    const auto before = song.starts(&meter);
    song.doc.setClipDrumStep(song.clip, {NoteKind::triplet, 16});
    EXPECT_EQ(song.starts(&meter), before);
}

TEST(DrumCellGridTest, ASignatureChangeAlongTheSongAsksForARepublishAndATempoChangeDoesNot) {
    synth::TransportService transport;
    int asked = 0;
    transport.onTimeSignatureChanged = [&] { ++asked; };
    synth::TempoChangeList changes;
    changes.put({1, 0.0, 7, 8});
    ASSERT_TRUE(transport.setTempoChanges(changes));
    EXPECT_EQ(asked, 1);
    ASSERT_TRUE(transport.setTempoChanges(changes));
    EXPECT_EQ(asked, 1) << "the same list";
    changes.put({3, 90.0});
    ASSERT_TRUE(transport.setTempoChanges(changes));
    EXPECT_EQ(asked, 1) << "only a tempo was added";
    changes.put({1, 0.0, 5, 8});
    ASSERT_TRUE(transport.setTempoChanges(changes));
    EXPECT_EQ(asked, 2);
    ASSERT_TRUE(transport.setTempoChanges({}));
    EXPECT_EQ(asked, 3) << "the change was removed";
}
