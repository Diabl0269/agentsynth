// TimelineDocAudioLeftTrimTests.cpp — an audio clip's left-edge Trim (TimelineDoc::resizeClipEdge with a tempo): the
// sound keeps its song time, so for any beat still inside the clip the playback mapping reads the same source frame.

#include "Timeline/TimelineDoc/ClipEdgeSizing.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TempoMap.h"
#include <gtest/gtest.h>

using synth::ClipEdge;
using synth::ClipId;
using synth::ClipSizingMode;
using synth::TempoMapData;
using synth::TimelineDoc;

namespace {

constexpr double kRate = 48000.0;

struct AudioTrim {
    TimelineDoc doc;
    ClipId id;

    AudioTrim(double start, double length, double sourceSeconds, double sourceBpm = 0.0) {
        const auto track = doc.addTrack(synth::TrackKind::Audio, "A");
        id = doc.addClip(track, start, length, "take");
        EXPECT_TRUE(doc.setClipAsset(id, "Audio/take.wav", sourceSeconds));
        if (sourceBpm > 0.0)
            EXPECT_TRUE(doc.setClipSourceBpm(id, sourceBpm));
    }

    const synth::Clip& clip() const { return *doc.getClip(id); }

    double frameAt(double beat, const TempoMapData& tempo) const {
        return synth::sourcePositionForClipBeat(clip().startBeat, clip().sourceStartSeconds, clip().sourceBpm, beat,
                                                tempo.bpmAtBeat(0.0), kRate, &tempo);
    }

    bool trimTo(double beat, const TempoMapData& tempo) {
        return doc.resizeClipEdge(id, ClipEdge::Left, ClipSizingMode::Trim, beat, &tempo);
    }
};

TempoMapData constantTempo(double bpm = 120.0) { return TempoMapData(bpm, 4, 4); }

} // namespace

TEST(TimelineDocAudioLeftTrimTest, ShrinkingHidesTheBeginningAndKeepsTheEnd) {
    AudioTrim f(4.0, 4.0, 0.0);
    const auto tempo = constantTempo();
    const double before = f.frameAt(6.0, tempo);

    ASSERT_TRUE(f.trimTo(5.0, tempo));

    EXPECT_DOUBLE_EQ(f.clip().startBeat, 5.0);
    EXPECT_DOUBLE_EQ(f.clip().lengthBeats, 3.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.5);
    EXPECT_NEAR(f.frameAt(6.0, tempo), before, 1e-6);
}

TEST(TimelineDocAudioLeftTrimTest, GrowingUncoversAudioAndStopsWhereTheFileBegins) {
    AudioTrim f(4.0, 4.0, 1.0); // 1 s = 2 beats hidden
    const auto tempo = constantTempo();
    const double before = f.frameAt(6.0, tempo);

    ASSERT_TRUE(f.trimTo(3.0, tempo));
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.5);
    EXPECT_NEAR(f.frameAt(6.0, tempo), before, 1e-6);

    ASSERT_TRUE(f.trimTo(0.0, tempo));
    EXPECT_DOUBLE_EQ(f.clip().startBeat, 2.0);
    EXPECT_DOUBLE_EQ(f.clip().lengthBeats, 6.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.0);
    EXPECT_NEAR(f.frameAt(6.0, tempo), before, 1e-6);
}

TEST(TimelineDocAudioLeftTrimTest, AWarpedClipUsesItsOwnTempo) {
    AudioTrim f(4.0, 4.0, 0.0, 60.0); // one beat of the asset is 1 s, whatever the song does
    const auto tempo = constantTempo(120.0);

    ASSERT_TRUE(f.trimTo(5.0, tempo));
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 1.0);

    ASSERT_TRUE(f.trimTo(1.0, tempo));
    EXPECT_DOUBLE_EQ(f.clip().startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.0);
}

TEST(TimelineDocAudioLeftTrimTest, ATempoChangeInsideTheTrimmedSpanIsFollowed) {
    AudioTrim f(0.0, 8.0, 0.0);
    synth::TempoChangeList changes;
    changes.put({1, 60.0, 0, 0}); // 60 bpm from bar 2 (beat 4)
    const TempoMapData tempo(120.0, 4, 4, changes);
    ASSERT_TRUE(tempo.hasTempoChanges());
    const double before = f.frameAt(7.0, tempo);

    ASSERT_TRUE(f.trimTo(6.0, tempo));
    EXPECT_NEAR(f.clip().sourceStartSeconds, 4.0, 1e-9); // 4 beats at 0.5 s, then 2 at 1 s
    EXPECT_NEAR(f.frameAt(7.0, tempo), before, 1e-6);

    ASSERT_TRUE(f.trimTo(0.0, tempo));
    EXPECT_NEAR(f.clip().startBeat, 0.0, 1e-9);
    EXPECT_NEAR(f.clip().sourceStartSeconds, 0.0, 1e-9);
}

TEST(TimelineDocAudioLeftTrimTest, AReversedCopyReadFromZeroCanBeTrimmedButNotExtendedPastIt) {
    AudioTrim f(4.0, 4.0, 0.0); // Reverse renders the window into a new file that the clip reads from 0 s
    const auto tempo = constantTempo();

    ASSERT_TRUE(f.trimTo(2.0, tempo));
    EXPECT_DOUBLE_EQ(f.clip().startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.0);

    ASSERT_TRUE(f.trimTo(6.0, tempo));
    ASSERT_TRUE(f.trimTo(4.0, tempo));
    EXPECT_DOUBLE_EQ(f.clip().startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 0.0);
}

TEST(TimelineDocAudioLeftTrimTest, AFadeKeepsItsLengthUntilTheClipIsShorterThanIt) {
    AudioTrim f(0.0, 8.0, 0.0);
    ASSERT_TRUE(f.doc.setClipFades(f.id, 3.0, 1.0));

    ASSERT_TRUE(f.trimTo(2.0, constantTempo()));
    EXPECT_DOUBLE_EQ(f.clip().fadeInBeats, 3.0);
    EXPECT_DOUBLE_EQ(f.clip().fadeOutBeats, 1.0);

    ASSERT_TRUE(f.trimTo(6.0, constantTempo()));
    EXPECT_DOUBLE_EQ(f.clip().fadeInBeats, 2.0);
    EXPECT_DOUBLE_EQ(f.clip().fadeOutBeats, 1.0);
}

TEST(TimelineDocAudioLeftTrimTest, OnlyALeftTrimWithATempoTakesAnAudioClip) {
    AudioTrim f(4.0, 4.0, 1.0);
    const auto tempo = constantTempo();

    EXPECT_FALSE(f.doc.resizeClipEdge(f.id, ClipEdge::Left, ClipSizingMode::Trim, 5.0));
    EXPECT_FALSE(f.doc.resizeClipEdge(f.id, ClipEdge::Right, ClipSizingMode::Trim, 7.0, &tempo));
    EXPECT_FALSE(f.doc.resizeClipEdge(f.id, ClipEdge::Left, ClipSizingMode::CarryContents, 5.0, &tempo));
    EXPECT_FALSE(f.doc.resizeClipEdge(f.id, ClipEdge::Left, ClipSizingMode::Stretch, 5.0, &tempo));
    EXPECT_DOUBLE_EQ(f.clip().startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.clip().sourceStartSeconds, 1.0);
}
