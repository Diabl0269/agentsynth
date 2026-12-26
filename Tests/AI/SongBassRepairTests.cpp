// repairSongBass: a local model's bass Oscillator written so low it cannot be heard, or at a level far under the kit.
#include "AI/ProjectGenerate/SongBassRepair.h"
#include <gtest/gtest.h>

using synth::projectgenerate::repairSongBass;

namespace {

// A song with one bass pattern at `notes`, on an Oscillator written with `params`.
juce::var bassSong(const juce::String& params, const juce::String& notes, const juce::String& name = "Bass") {
    return juce::JSON::parse(R"({"timelineOps": [{"op": "addInstrumentTrack", "name": ")" + name +
                             R"(", "instrument": "Oscillator", "instrumentParams": )" + params +
                             R"(}], "song": {"bpm": 120, "patterns": [{"id": "b", "track": ")" + name +
                             R"(", "bars": 1, "notes": ")" + notes +
                             R"("}], "sections": [{"name": "A", "bars": 1, "play": [{"pattern": "b"}]}]}})");
}

juce::var paramsOf(const juce::var& envelope) { return (*envelope["timelineOps"].getArray())[0]["instrumentParams"]; }

} // namespace

TEST(SongBassRepair, LiftsABassTwoOctavesDownOnLowNotesToWhereItCanBeHeard) {
    juce::StringArray notes;
    const juce::var fixed =
        repairSongBass(bassSong(R"({"waveform": "Saw", "octave": -2, "level": 0.9})", "0:1:33:100 1:1:36:100"), notes);
    EXPECT_EQ(static_cast<int>(paramsOf(fixed)["octave"]), 0);
    ASSERT_EQ(notes.size(), 1);
    EXPECT_TRUE(notes[0].contains("octave -2 to 0")) << notes[0];
}

TEST(SongBassRepair, StopsAtTheFirstOctaveThatSoundsTheLowestNoteAtOrAboveE1) {
    juce::StringArray notes;
    // Pitch 45 an octave down sounds at 33 (55 Hz): already audible, left alone; pitch 40 two down sounds at 16, one
    // down at 28.
    EXPECT_EQ(static_cast<int>(
                  paramsOf(repairSongBass(bassSong(R"({"octave": -1, "level": 0.9})", "0:1:45"), notes))["octave"]),
              -1);
    EXPECT_EQ(static_cast<int>(
                  paramsOf(repairSongBass(bassSong(R"({"octave": -2, "level": 0.9})", "0:1:40"), notes))["octave"]),
              -1);
}

TEST(SongBassRepair, RaisesALevelFarUnderTheKitExceptOnASquare) {
    juce::StringArray notes;
    EXPECT_NEAR(static_cast<double>(paramsOf(
                    repairSongBass(bassSong(R"({"waveform": "Saw", "level": 0.4})", "0:1:45"), notes))["level"]),
                0.8, 1e-9);
    juce::StringArray squareNotes;
    const juce::var square = bassSong(R"({"waveform": "Square", "level": 0.4})", "0:1:45");
    EXPECT_EQ(repairSongBass(square, squareNotes), square);
    EXPECT_TRUE(squareNotes.isEmpty());
}

TEST(SongBassRepair, LeavesAnythingElseAlone) {
    juce::StringArray notes;
    // Not a bass name, not an Oscillator, no song, an audible bass at a good level: nothing to repair, same var back.
    for (
        const juce::var& envelope :
        {bassSong(R"({"octave": -2, "level": 0.4})", "0:1:33", "Lead"),
         bassSong(R"({"octave": 0, "level": 0.9})", "0:1:33"),
         juce::JSON::parse(
             R"({"timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Drum Kit", "instrumentParams": {"level": 0.4}}], "song": {"patterns": []}})"),
         juce::JSON::parse(
             R"({"timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentParams": {"octave": -2, "level": 0.4}}]})")})
        EXPECT_EQ(repairSongBass(envelope, notes), envelope);
    EXPECT_TRUE(notes.isEmpty());
}
