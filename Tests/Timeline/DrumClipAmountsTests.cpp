// A drum clip's Density and Chance per drum and its Variation in the document: set, undo, save, copy, split and link.
// docs/timeline/drum-machine.md#density-chance-and-variation.

#include "Timeline/DrumCandidates.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineValidator.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <limits>

using synth::Clip;
using synth::ClipId;

namespace {

constexpr int kSnare = 38;

struct AmountsDoc {
    synth::TimelineDoc doc;
    synth::TrackId track = doc.addTrack(synth::TrackKind::Midi, "Drums");
    ClipId clip = doc.addClip(track, 0.0, 8.0, "Beat");

    AmountsDoc() {
        synth::MidiNote note;
        note.pitch = kSnare;
        note.lengthBeats = 0.25;
        for (const double beat : {1.0, 3.0, 5.0}) {
            note.startBeat = beat;
            doc.addNote(clip, note);
        }
    }
    const Clip& get(ClipId id) const { return *doc.getClip(id); }
    void setAll() {
        ASSERT_TRUE(doc.setClipRowDensity(clip, kSnare, 0.8));
        ASSERT_TRUE(doc.setClipRowChance(clip, kSnare, 0.75));
        ASSERT_TRUE(doc.setClipVariation(clip, 0.3));
    }
};

Clip::DrumRow rowOf(const Clip& clip, int pitch) {
    const auto found = std::find_if(clip.drumRows.begin(), clip.drumRows.end(),
                                    [pitch](const auto& row) { return row.pitch == pitch; });
    return found != clip.drumRows.end() ? *found : Clip::DrumRow{};
}

void expectAll(const Clip& clip, const char* what) {
    EXPECT_DOUBLE_EQ(rowOf(clip, kSnare).density, 0.8) << what;
    EXPECT_DOUBLE_EQ(rowOf(clip, kSnare).chance, 0.75) << what;
    EXPECT_DOUBLE_EQ(clip.variation, 0.3) << what;
}

} // namespace

TEST(DrumClipAmounts, AreAsWrittenUntilSetAndRefuseWhatIsOutOfRange) {
    AmountsDoc d;
    EXPECT_TRUE(d.get(d.clip).drumRows.empty());
    EXPECT_FALSE(synth::hasOwnDrumAmounts(d.get(d.clip)));
    for (const double bad : {-0.1, 1.1, std::numeric_limits<double>::quiet_NaN()}) {
        EXPECT_FALSE(d.doc.setClipRowDensity(d.clip, kSnare, bad));
        EXPECT_FALSE(d.doc.setClipRowChance(d.clip, kSnare, bad));
        EXPECT_FALSE(d.doc.setClipVariation(d.clip, bad));
    }
    EXPECT_FALSE(d.doc.setClipRowDensity(d.clip, 128, 0.5));
    d.setAll();
    EXPECT_TRUE(synth::hasOwnDrumAmounts(d.get(d.clip)));
    expectAll(d.get(d.clip), "set");
}

TEST(DrumClipAmounts, ADrumBackAtItsDefaultsLeavesNoRowBehind) {
    AmountsDoc d;
    d.setAll();
    ASSERT_TRUE(d.doc.setClipRowDensity(d.clip, kSnare, 0.5));
    ASSERT_TRUE(d.doc.setClipRowChance(d.clip, kSnare, 1.0));
    ASSERT_TRUE(d.doc.setClipVariation(d.clip, 0.0));
    EXPECT_TRUE(d.get(d.clip).drumRows.empty());
    EXPECT_FALSE(synth::hasOwnDrumAmounts(d.get(d.clip)));
}

TEST(DrumClipAmounts, SaveAndLoadKeepThemAndTheClipsSeed) {
    juce::AudioProcessorGraph graph;
    AmountsDoc d;
    d.setAll();
    const auto saved = juce::JSON::parse(juce::JSON::toString(d.doc.toVar()));
    ASSERT_TRUE(synth::validateTimeline(saved, graph).ok);
    synth::TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(saved));
    ASSERT_NE(loaded.getClip(d.clip), nullptr) << "a clip keeps its id, and with it its variations";
    expectAll(*loaded.getClip(d.clip), "loaded");
    EXPECT_EQ(loaded.toVar().getProperty("tracks", {}).size(), 1);
}

// An old project has none of the keys, and an untouched clip writes none, so the file reads as before.
TEST(DrumClipAmounts, AnUntouchedClipWritesNoneOfThemAndLoadsTheDefaults) {
    AmountsDoc d;
    ASSERT_TRUE(d.doc.setClipRowSwing(d.clip, kSnare, 0.6));
    const auto json = juce::JSON::toString(d.doc.toVar());
    for (const char* key : {"\"variation\"", "\"density\"", "\"chance\": 0", "\"chance\": 1.0"})
        EXPECT_FALSE(json.contains(key)) << key;
    synth::TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(json)));
    EXPECT_DOUBLE_EQ(rowOf(*loaded.getClip(d.clip), kSnare).density, 0.5);
    EXPECT_DOUBLE_EQ(rowOf(*loaded.getClip(d.clip), kSnare).chance, 1.0);
    EXPECT_DOUBLE_EQ(loaded.getClip(d.clip)->variation, 0.0);
}

TEST(DrumClipAmounts, AFileWithAValueOutOfRangeIsRefused) {
    juce::AudioProcessorGraph graph;
    AmountsDoc d;
    d.setAll();
    const auto json = juce::JSON::toString(d.doc.toVar());
    for (const auto& [from, to] :
         {std::pair("\"variation\": 0.3", "\"variation\": 1.5"), std::pair("\"density\": 0.8", "\"density\": -1.0"),
          std::pair("\"chance\": 0.75", "\"chance\": 2.0")}) {
        ASSERT_TRUE(json.contains(from)) << from;
        const auto bad = juce::JSON::parse(json.replace(from, to));
        EXPECT_FALSE(synth::validateTimeline(bad, graph).ok) << to;
        synth::TimelineDoc loaded;
        EXPECT_FALSE(loaded.fromVar(bad)) << to;
    }
}

TEST(DrumClipAmounts, DuplicateSplitAndLinkedCopiesCarryThem) {
    AmountsDoc d;
    d.setAll();
    expectAll(d.get(d.doc.duplicateClip(d.clip)), "duplicate");
    const auto linked = d.doc.duplicateClipLinked(d.clip);
    expectAll(d.get(linked), "linked copy");
    ASSERT_TRUE(d.doc.setClipVariation(d.clip, 0.9));
    ASSERT_TRUE(d.doc.setClipRowDensity(d.clip, kSnare, 0.1));
    EXPECT_DOUBLE_EQ(d.get(linked).variation, 0.9) << "a linked clip follows";
    EXPECT_DOUBLE_EQ(rowOf(d.get(linked), kSnare).density, 0.1) << "a linked clip follows";
    AmountsDoc s;
    s.setAll();
    const auto [left, right] = s.doc.splitClip(s.clip, 4.0);
    expectAll(s.get(left), "left half");
    expectAll(s.get(right), "right half");
}
