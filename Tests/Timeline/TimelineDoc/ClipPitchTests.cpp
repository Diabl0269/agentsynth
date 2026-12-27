// An audio clip's pitch shift (Clip::pitchSemitones): how it reads, what the setter accepts, and that it survives
// split, duplicate, a range copy and a save and load. The sound is AudioClipWarpTests.cpp.

#include "TimelineDocTestHelpers.h"

#include "Timeline/ClipPitch.h"

namespace {
ClipId makeAudioClip(TimelineDoc& doc, double lengthBeats = 8.0) {
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, lengthBeats, "loop");
    EXPECT_TRUE(doc.setClipAsset(clip, "Audio/loop.wav", 0.0));
    return clip;
}
} // namespace

TEST(ClipPitchText, ReadsWholeSemitonesAndCentsWithoutRollingOver) {
    EXPECT_EQ(synth::clipPitchText(0.0), "0 st");
    EXPECT_EQ(synth::clipPitchText(3.0), "+3 st");
    EXPECT_EQ(synth::clipPitchText(-1.5), "-1.5 st");
    EXPECT_EQ(synth::clipPitchText(0.25), "+0.25 st");
    EXPECT_EQ(synth::clipPitchText(-0.05), "-0.05 st");
    EXPECT_EQ(synth::clipPitchText(2.995), "+3 st") << "rounded to the cent first: never 2 st 100 ct";
    EXPECT_EQ(synth::clipPitchText(2.994), "+2.99 st");
    EXPECT_EQ(synth::clipPitchSpeech(3.0), "plus 3 semitones");
    EXPECT_EQ(synth::clipPitchSpeech(-1.0), "minus 1 semitone");
}

TEST_F(TimelineDocTest, ThePitchSetterKeepsToTheCentAndRefusesWhatItCannotPlay) {
    const auto clip = makeAudioClip(doc);
    EXPECT_TRUE(doc.setClipPitchSemitones(clip, 3.0));
    EXPECT_DOUBLE_EQ(doc.getClip(clip)->pitchSemitones, 3.0);
    EXPECT_TRUE(doc.setClipPitchSemitones(clip, 2.4999));
    EXPECT_DOUBLE_EQ(doc.getClip(clip)->pitchSemitones, 2.5);
    EXPECT_TRUE(doc.setClipPitchSemitones(clip, -24.0));
    EXPECT_FALSE(doc.setClipPitchSemitones(clip, 24.5));
    EXPECT_FALSE(doc.setClipPitchSemitones(clip, std::numeric_limits<double>::quiet_NaN()));
    EXPECT_FALSE(doc.setClipPitchSemitones(clip, std::numeric_limits<double>::infinity()));
    EXPECT_FALSE(doc.setClipPitchSemitones(ClipId{9999}, 1.0));
    EXPECT_DOUBLE_EQ(doc.getClip(clip)->pitchSemitones, -24.0) << "a refused value leaves the clip alone";

    const auto midi = doc.addClip(doc.addTrack(TrackKind::Midi, "M"), 0.0, 4.0, "notes");
    EXPECT_FALSE(doc.setClipPitchSemitones(midi, 2.0)) << "a MIDI clip has no audio to shift";
}

TEST_F(TimelineDocTest, SettingTheSamePitchDoesNotBumpTheRevision) {
    const auto clip = makeAudioClip(doc);
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, 5.0));
    const auto revision = doc.getRevision();
    EXPECT_TRUE(doc.setClipPitchSemitones(clip, 5.0));
    EXPECT_EQ(doc.getRevision(), revision);
    EXPECT_TRUE(doc.setClipPitchSemitones(clip, 0.0));
    EXPECT_GT(doc.getRevision(), revision);
}

TEST_F(TimelineDocTest, SplitAndDuplicateCarryThePitchToBothHalvesAndTheCopy) {
    const auto clip = makeAudioClip(doc);
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, -7.25));
    const auto right = doc.splitClipAtTempo(clip, 4.0, 0.5).second;
    ASSERT_TRUE(right.isValid());
    EXPECT_DOUBLE_EQ(doc.getClip(right)->pitchSemitones, -7.25);
    EXPECT_DOUBLE_EQ(doc.getClip(clip)->pitchSemitones, -7.25);
    const auto dup = doc.duplicateClip(clip);
    ASSERT_TRUE(dup.isValid());
    EXPECT_DOUBLE_EQ(doc.getClip(dup)->pitchSemitones, -7.25);
}

TEST_F(TimelineDocTest, ARangeCopyOfAShiftedClipKeepsItsPitch) {
    const auto clip = makeAudioClip(doc);
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, 4.0));
    const auto fragment = TimelineDoc::clipToRange(*doc.getClip(clip), 2.0, 6.0, 0.5);
    ASSERT_TRUE(fragment.has_value());
    EXPECT_DOUBLE_EQ(fragment->pitchSemitones, 4.0);
}

TEST_F(TimelineDocTest, ThePitchSurvivesASaveAndLoadAndAClipWithoutOneLoadsAtZero) {
    const auto clip = makeAudioClip(doc);
    const auto plain = doc.addClip(doc.getTracks()[0].id, 8.0, 4.0, "plain");
    ASSERT_TRUE(doc.setClipAsset(plain, "Audio/plain.wav", 0.0));
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, -2.75));

    const auto json = juce::JSON::toString(doc.toVar());
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(json)));
    EXPECT_DOUBLE_EQ(loaded.getClip(clip)->pitchSemitones, -2.75);
    EXPECT_DOUBLE_EQ(loaded.getClip(plain)->pitchSemitones, 0.0);

    // Saved only when set: an unshifted project is byte-for-byte what it was before the field existed.
    EXPECT_EQ(json.indexOf("pitchSemitones"), json.lastIndexOf("pitchSemitones"));
    TimelineDoc unshifted;
    makeAudioClip(unshifted);
    EXPECT_FALSE(juce::JSON::toString(unshifted.toVar()).contains("pitchSemitones"));
}

TEST_F(TimelineDocTest, AFileWithAnOutOfRangeOrMisplacedPitchIsRefusedNotClamped) {
    const auto clip = makeAudioClip(doc);
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, 1.0));
    const auto setPitch = [&](double value) {
        auto json = juce::JSON::parse(juce::JSON::toString(doc.toVar()));
        auto* tracks = json.getProperty("tracks", {}).getArray();
        auto* clips = tracks->getReference(0).getProperty("clips", {}).getArray();
        clips->getReference(0).getDynamicObject()->setProperty("pitchSemitones", value);
        TimelineDoc loaded;
        return loaded.fromVar(json);
    };
    EXPECT_TRUE(setPitch(24.0));
    EXPECT_FALSE(setPitch(30.0));
    EXPECT_FALSE(setPitch(std::numeric_limits<double>::infinity()));
}

TEST_F(TimelineDocTest, TakingAClipsAudioAwayTakesItsPitchSoTheProjectStillLoads) {
    const auto clip = makeAudioClip(doc);
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, 2.0));
    ASSERT_TRUE(doc.setClipAsset(clip, "", 0.0));
    EXPECT_DOUBLE_EQ(doc.getClip(clip)->pitchSemitones, 0.0);
    TimelineDoc loaded;
    EXPECT_TRUE(loaded.fromVar(juce::JSON::parse(juce::JSON::toString(doc.toVar()))));
}
