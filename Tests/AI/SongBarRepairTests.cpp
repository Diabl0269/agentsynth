// repairSongBars: a local model's song pattern that goes quiet part way through its declared bars.
#include "AI/ProjectGenerate/SongBarRepair.h"
#include "AI/ProjectGenerate/SongLayout.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>
#include <vector>

using synth::projectgenerate::expandSong;
using synth::projectgenerate::repairSongBars;

namespace {

juce::var song(int bars, const juce::String& notes) {
    return juce::JSON::parse(R"({"song": {"bpm": 120, "patterns": [{"id": "p", "track": "T", "bars": )" +
                             juce::String(bars) + R"(, "notes": ")" + notes +
                             R"("}], "sections": [{"name": "A", "bars": )" + juce::String(bars) +
                             R"(, "play": [{"pattern": "p"}]}]}})");
}

// "start:length" of every note the repaired song plays.
juce::String played(const juce::var& envelope, juce::StringArray* notes = nullptr) {
    juce::StringArray repairs, out;
    const juce::var expanded = expandSong(repairSongBars(envelope, repairs));
    if (notes != nullptr)
        *notes = repairs;
    if (const auto* ops = expanded["timelineOps"].getArray())
        for (const auto& op : *ops)
            if (op["op"].toString() == "placeClips")
                for (const auto& note : *(*op["clips"].getArray())[0]["notes"].getArray())
                    out.add(juce::String(static_cast<double>(note["startBeat"])) + ":" +
                            juce::String(static_cast<double>(note["lengthBeats"])));
    return out.joinIntoString(" ");
}

} // namespace

TEST(SongBarRepair, RepeatsTheWrittenBarsUpToThePatternLength) {
    juce::StringArray notes;
    EXPECT_EQ(played(song(4, "0:1:36 2:1:36"), &notes), "0:1 2:1 4:1 6:1 8:1 10:1 12:1 14:1");
    ASSERT_EQ(notes.size(), 1);
    EXPECT_TRUE(notes[0].contains("\"p\""));
}

TEST(SongBarRepair, RepeatsSeveralWrittenBarsAsOneLoopCutAtTheEnd) {
    EXPECT_EQ(played(song(3, "0:1:36 4:1:38")), "0:1 4:1 8:1");
}

TEST(SongBarRepair, CountsAHeldNoteAsSoundButNotAShortTail) {
    EXPECT_EQ(played(song(4, "0:8:60 0:8:64")), "0:8 0:8 8:8 8:8");
    EXPECT_EQ(played(song(2, "0:1:36 3.5:0.75:36")), "0:1 3.5:0.75 4:1 7.5:0.5");
}

TEST(SongBarRepair, LeavesOutNotesPastTheLastBarInsteadOfLosingThePattern) {
    juce::StringArray notes;
    EXPECT_EQ(played(song(2, "0:1:36 4:1:36 8:1:36"), &notes), "0:1 4:1");
    ASSERT_EQ(notes.size(), 1);
    EXPECT_TRUE(notes[0].contains("past the last bar"));
}

TEST(SongBarRepair, KeepsFullPatternsGapsOneHitsAndUnreadableNotesAsTheyAre) {
    for (const auto& envelope : {song(2, "0:1:36 4:1:36"), song(4, "0:1:36 13:1:36"), song(4, "0:1:49"),
                                 song(4, "0:1:36 nonsense"), juce::JSON::parse(R"({"timelineOps": []})")}) {
        juce::StringArray notes;
        EXPECT_EQ(repairSongBars(envelope, notes).getDynamicObject(), envelope.getDynamicObject());
        EXPECT_TRUE(notes.isEmpty());
    }
}

TEST(SongBarRepair, PlacesAnUnheardTracksPatternButLeavesAFillOfAHeardTrack) {
    const auto envelope = juce::JSON::parse(R"({"song": {"bpm": 120, "patterns": [
        {"id": "lead", "track": "Lead", "bars": 1, "notes": "0:1:60 2:1:60"},
        {"id": "lead-fill", "track": "Lead", "bars": 1, "notes": "0:1:62 2:1:62"},
        {"id": "bass", "track": "Bass", "bars": 1, "notes": "0:1:36 2:1:36"}],
        "sections": [{"name": "A", "bars": 4, "play": [{"pattern": "lead"}]}]}})");
    juce::StringArray notes;
    const auto repaired = repairSongBars(envelope, notes);
    const auto& plays = *repaired["song"]["sections"][0]["play"].getArray();
    ASSERT_EQ(plays.size(), 2);
    EXPECT_EQ(plays[1]["pattern"].toString(), "bass");
    EXPECT_EQ(notes.size(), 1);
}

namespace {

// A one-bar pattern on a track the answer builds as `instrument`, declared `bars` long, for 4 notes of 4 pitches.
juce::var songOn(const juce::String& instrument, int bars) {
    return juce::JSON::parse(R"({"timelineOps": [{"op": "addInstrumentTrack", "name": "Lead", "instrument": ")" +
                             instrument +
                             R"("}], "song": {"bpm": 120, "patterns": [{"id": "p", "track": "Lead", "bars": )" +
                             juce::String(bars) + R"(, "notes": "0:1:60 1:1:62 2:1:64 3:1:67"}],
                             "sections": [{"name": "A", "bars": 4, "play": [{"pattern": "p"}]}]}})");
}

// The pitches of the repaired pattern's notes, one string per bar.
std::vector<juce::String> pitchesPerBar(const juce::var& envelope, juce::StringArray* notes = nullptr) {
    juce::StringArray repairs;
    const juce::var expanded = expandSong(repairSongBars(envelope, repairs));
    if (notes != nullptr)
        *notes = repairs;
    std::vector<juce::String> bars;
    if (const auto* ops = expanded["timelineOps"].getArray())
        for (const auto& op : *ops)
            if (op["op"].toString() == "placeClips")
                for (const auto& note : *(*op["clips"].getArray())[0]["notes"].getArray()) {
                    const size_t bar = static_cast<size_t>(static_cast<double>(note["startBeat"]) / 4.0);
                    bars.resize(std::max(bars.size(), bar + 1));
                    bars[bar] += juce::String(static_cast<int>(note["pitch"])) + " ";
                }
    return bars;
}

} // namespace

// Regression test for FRO2804: a lead written as one bar looped that bar verbatim for the whole song.
TEST(SongBarRepair, ARepeatedMelodicBarVariesAndKeepsItsPitches) {
    juce::StringArray notes;
    const auto bars = pitchesPerBar(songOn("Oscillator", 4), &notes);
    ASSERT_EQ(bars.size(), 4u);
    EXPECT_EQ(bars[0], "60 62 64 67 ");
    EXPECT_EQ(std::set<juce::String>(bars.begin(), bars.end()).size(), 4u);
    EXPECT_EQ(bars[3], "67 64 62 60 ") << "the last repeat is the turnaround";
    for (const auto& bar : bars)
        for (const auto& pitch : juce::StringArray::fromTokens(bar, " ", ""))
            EXPECT_TRUE(pitch.isEmpty() || juce::StringArray({"60", "62", "64", "67"}).contains(pitch));
    ASSERT_EQ(notes.size(), 1);
    EXPECT_TRUE(notes[0].contains("rearranged")) << notes[0];
}

TEST(SongBarRepair, ADrumBarRepeatsUnchanged) {
    for (const char* instrument : {"Drum Kit", "Sampler"}) {
        const auto bars = pitchesPerBar(songOn(instrument, 4));
        ASSERT_EQ(bars.size(), 4u) << instrument;
        for (const auto& bar : bars)
            EXPECT_EQ(bar, "60 62 64 67 ") << instrument;
    }
}

TEST(SongBarRepair, ABarOfOnePitchRepeatsUnchanged) {
    auto envelope = songOn("Oscillator", 4);
    envelope["song"]["patterns"][0].getDynamicObject()->setProperty("notes", "0:1:60 1:1:60 2:1:60");
    const auto bars = pitchesPerBar(envelope);
    ASSERT_EQ(bars.size(), 4u);
    for (const auto& bar : bars)
        EXPECT_EQ(bar, "60 60 60 ");
}
