// An audio clip cut inside a section whose repeats play at different tempos: each repeat reads the file from the second
// its own tempo reaches at the cut.
#include "TimelineDocSectionTestHelpers.h"
#include "Transport/TempoMap.h"

namespace {

// 4/4 at 120 bpm (0.5 s a beat) up to beat 8, 60 bpm (1 s a beat) from there.
struct SectionTempo {
    synth::TempoMapData map;
    synth::SongTempo song{0.5, &map};
    TrackId track;
    ClipId first;
    SectionId verse;

    explicit SectionTempo(TimelineDoc& doc) {
        synth::TempoChangeList changes;
        changes.items[0].bar = 2;
        changes.items[0].bpm = 60.0;
        changes.count = 1;
        map.rebuild(120.0, 4, 4, changes);
        track = doc.addTrack(TrackKind::Audio, "Audio");
        first = doc.addClip(track, 0.0, 8.0, "take");
        EXPECT_TRUE(doc.setClipAsset(first, "Audio/take.wav", 0.0));
        verse = doc.makeSection(0.0, 8.0, "Verse", 0xff112233, song);
        EXPECT_TRUE(doc.placeSection(verse, 8.0, SectionDropMode::MakeRoom, song).isValid());
    }
};

// The source offset of the clip that starts at `beat`, or -1 with none there.
double offsetAt(const TimelineDoc& doc, TrackId track, double beat) {
    const auto clips = clipsOn(doc, track, beat - 0.01, beat + 0.01);
    return clips.size() == 1 ? clips.front()->sourceStartSeconds : -1.0;
}

ClipId idAt(const TimelineDoc& doc, TrackId track, double beat) {
    const auto clips = clipsOn(doc, track, beat - 0.01, beat + 0.01);
    return clips.size() == 1 ? clips.front()->id : ClipId{};
}

} // namespace

TEST_F(TimelineDocTest, ACutInASectionReadsEachRepeatFromItsOwnSecond) {
    SectionTempo s(doc);
    ASSERT_TRUE(doc.splitClipAtTempo(s.first, 4.0, s.song).second.isValid());
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 4.0), 2.0);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 8.0), 0.0);
}

TEST_F(TimelineDocTest, ACutInTheLaterRepeatReadsTheEarlierOneFromItsOwnSecond) {
    SectionTempo s(doc);
    ASSERT_TRUE(doc.splitClipAtTempo(idAt(doc, s.track, 8.0), 12.0, s.song).second.isValid());
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 4.0), 2.0);
}

TEST_F(TimelineDocTest, AGainEditAfterACutLeavesEachRepeatsSecondAlone) {
    SectionTempo s(doc);
    const auto right = doc.splitClipAtTempo(s.first, 4.0, s.song).second;
    ASSERT_TRUE(doc.setClipGainDb(right, -6.0));
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 4.0), 2.0);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
    EXPECT_DOUBLE_EQ(clipsOn(doc, s.track, 12.0, 12.1).front()->gainDb, -6.0);
    ASSERT_TRUE(doc.moveClip(right, 5.0));
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 13.0), 4.0) << "a move keeps the offset";
}

TEST_F(TimelineDocTest, DeletingTheLeftHalfAfterACutKeepsEachRepeatsSecond) {
    SectionTempo s(doc);
    ASSERT_TRUE(doc.splitClipAtTempo(s.first, 4.0, s.song).second.isValid());
    ASSERT_TRUE(doc.removeClip(s.first));
    ASSERT_EQ(clipsOn(doc, s.track, 8.0, 16.0).size(), 1u);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 4.0), 2.0);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
}

TEST_F(TimelineDocTest, ALeftTrimInASectionReadsEachRepeatFromItsOwnSecond) {
    SectionTempo s(doc);
    ASSERT_TRUE(doc.trimClipStart(s.first, 4.0, s.song));
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 4.0), 2.0);
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
}

TEST_F(TimelineDocTest, ARestoredDocumentKeepsEachRepeatsSecondThroughTheNextEdit) {
    SectionTempo s(doc);
    const auto before = doc.toVar();
    ASSERT_TRUE(doc.splitClipAtTempo(s.first, 4.0, s.song).second.isValid());
    const auto after = doc.toVar();
    ASSERT_TRUE(doc.fromVar(before)); // undo
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 8.0), 0.0);
    EXPECT_EQ(clipsOn(doc, s.track, 0.0, 16.0).size(), 2u);
    ASSERT_TRUE(doc.fromVar(after)); // redo
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
    ASSERT_TRUE(doc.setClipGainDb(idAt(doc, s.track, 4.0), -3.0));
    EXPECT_DOUBLE_EQ(offsetAt(doc, s.track, 12.0), 4.0);
}
