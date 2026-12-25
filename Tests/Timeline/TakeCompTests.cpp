// Take comping's model: painting a comp, the clips that play it, cutting a loop recording into passes, the document
// operations (one notification each, one undo step) and the saved form (docs/timeline/take-comping.md).
#include "AppUndoManager.h"
#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include <gtest/gtest.h>

using namespace synth;

namespace {
std::vector<Take> fourPasses() {
    std::vector<Take> takes;
    for (int i = 0; i < 4; ++i)
        takes.push_back({"Audio/take-" + juce::String(i + 1) + ".wav", 0.25 * i, 0.0, 8.0, {}});
    return takes;
}

struct Counter : TimelineDoc::Listener {
    void timelineChanged(const TimelineDoc&) override { ++calls; }
    int calls = 0;
};
} // namespace

TEST(TakeCompPaintTest, TheLatestPassWinsAndAShortLastPassLeavesTheEarlierOneUnderIt) {
    std::vector<Take> takes = {{"a.wav", 0, 0, 8, {}}, {"b.wav", 0, 0, 4, {}}};
    const auto comp = initialComp(takes);
    ASSERT_EQ(comp.size(), 2u);
    EXPECT_EQ(comp[0], (CompSegment{0, 4, 1}));
    EXPECT_EQ(comp[1], (CompSegment{4, 8, 0}));
}

TEST(TakeCompPaintTest, ASwipeSplitsWhatItCoversAndMergesSameTakeNeighbours) {
    const auto takes = fourPasses();
    auto comp = initialComp(takes);
    ASSERT_EQ(comp.size(), 1u);
    comp = paintComp(comp, takes, 4.0, 8.0, 1);
    comp = paintComp(comp, takes, 2.0, 6.0, 1);
    ASSERT_EQ(comp.size(), 2u);
    EXPECT_EQ(comp[0], (CompSegment{0, 2, 3}));
    EXPECT_EQ(comp[1], (CompSegment{2, 8, 1}));
    EXPECT_EQ(paintComp(comp, takes, 3.0, 5.0, 1), comp) << "already playing that take: nothing changes";
    EXPECT_EQ(paintComp(comp, takes, 9.0, 12.0, 0), comp) << "outside every take";
}

TEST(TakeCompClipsTest, NeighboursOverlapAtASeamSoTheClipCrossfadeJoinsThem) {
    TakeSet set;
    set.takes = fourPasses();
    set.comp = {{0, 4, 0}, {4, 8, 1}};
    const auto clips = compClips(set, 0.5);
    ASSERT_EQ(clips.size(), 2u);
    EXPECT_DOUBLE_EQ(clips[0].startBeat, 0.0);
    EXPECT_NEAR(clips[0].startBeat + clips[0].lengthBeats, 4.0 + kCompCrossfadeBeats / 2.0, 1e-12);
    EXPECT_NEAR(clips[1].startBeat, 4.0 - kCompCrossfadeBeats / 2.0, 1e-12);
    EXPECT_NEAR(clips[1].sourceStartSeconds, 0.25 + (clips[1].startBeat - 0.0) * 0.5, 1e-12) << "reads its own take";

    std::vector<CrossfadeSpan> spans;
    for (const auto& c : clips)
        spans.push_back({c.startBeat, c.lengthBeats, true});
    const auto fades = crossfadedFades(spans, std::vector<CrossfadeFades>(2));
    EXPECT_NEAR(fades[0].fadeOutBeats, kCompCrossfadeBeats, 1e-12);
    EXPECT_NEAR(fades[1].fadeInBeats, kCompCrossfadeBeats, 1e-12);
}

TEST(TakeCompClipsTest, NoOverlapAtAGapOrWhereATakeRunsOutOfAudio) {
    TakeSet set;
    set.takes = {{"a.wav", 0, 0, 4, {}}, {"b.wav", 0, 4, 4, {}}};
    set.comp = {{0, 4, 0}, {4, 8, 1}};
    const auto clips = compClips(set, 0.5);
    EXPECT_DOUBLE_EQ(clips[0].lengthBeats, 4.0) << "take a has no audio past beat 4";
    EXPECT_DOUBLE_EQ(clips[1].startBeat, 4.0);
}

TEST(TakePassesTest, CutsAtEveryWrapOfTheLoop) {
    // Loop 4..8, started at beat 6 and stopped 11 beats later: 2 beats to the end, one whole loop, then 5 more
    // beats cannot all fit - the last pass is the 4 beats that fit plus nothing: 2 + 4 + 4 + 1.
    const auto passes = splitIntoPasses(6.0, 11.0, 1.0, true, 4.0, 8.0, 0.5, 1.0 / 32.0);
    ASSERT_EQ(passes.size(), 4u);
    EXPECT_EQ(passes[0].startBeat, 6.0);
    EXPECT_EQ(passes[0].lengthBeats, 2.0);
    EXPECT_EQ(passes[1].startBeat, 4.0);
    EXPECT_EQ(passes[1].lengthBeats, 4.0);
    EXPECT_DOUBLE_EQ(passes[1].sourceStartSeconds, 1.0 + 2.0 * 0.5);
    EXPECT_DOUBLE_EQ(passes[2].sourceStartSeconds, 1.0 + 6.0 * 0.5);
    EXPECT_EQ(passes[3].lengthBeats, 1.0) << "stopped mid-pass: the last pass is as long as it lasted";
}

TEST(TakePassesTest, ASinglePassStaysOneClipLikeBefore) {
    EXPECT_EQ(splitIntoPasses(0.0, 3.0, 0.0, true, 0.0, 4.0, 0.5, 1.0 / 32.0).size(), 1u) << "stopped before the wrap";
    EXPECT_EQ(splitIntoPasses(0.0, 9.0, 0.0, false, 0.0, 4.0, 0.5, 1.0 / 32.0).size(), 1u) << "loop off";
    EXPECT_EQ(splitIntoPasses(9.0, 9.0, 0.0, true, 0.0, 4.0, 0.5, 1.0 / 32.0).size(), 1u)
        << "started past the loop end";
    EXPECT_EQ(splitIntoPasses(0.0, 4.0 + 0.001, 0.0, true, 0.0, 4.0, 0.5, 1.0 / 32.0).size(), 1u)
        << "a last pass shorter than a clip may be is dropped, leaving the one pass";
}

TEST(TakePassesTest, StartingBeforeTheLoopCoversTheLeadInInTheFirstPassOnly) {
    const auto passes = splitIntoPasses(0.0, 12.0, 0.0, true, 4.0, 8.0, 0.5, 1.0 / 32.0);
    ASSERT_EQ(passes.size(), 2u);
    EXPECT_EQ(passes[0].lengthBeats, 8.0);
    EXPECT_EQ(passes[1].startBeat, 4.0);
    EXPECT_EQ(passes[1].lengthBeats, 4.0);
}

class TakeCompDocTest : public ::testing::Test {
protected:
    void SetUp() override {
        track = doc.addTrack(TrackKind::Audio, "Vox");
        doc.addListener(&counter);
    }
    void TearDown() override { doc.removeListener(&counter); }
    int clipCount() const { return (int)doc.getTrack(track)->clips.size(); }
    TimelineDoc doc;
    Counter counter;
    TrackId track;
};

TEST_F(TakeCompDocTest, AddingTheTakesIsOneChangeAndPlacesTheCompClips) {
    const int before = counter.calls;
    // The batch ends in one notification.
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    ASSERT_GT(id, 0);
    EXPECT_EQ(counter.calls, before + 1);
    EXPECT_EQ(clipCount(), 1) << "the last take covers everything, so one clip plays";
    EXPECT_EQ(doc.getTrack(track)->clips[0].assetRef, "Audio/take-4.wav");
    EXPECT_EQ(doc.getTrack(track)->takeSets.size(), 1u);
}

TEST_F(TakeCompDocTest, ASwipeIsOneChangeAndRebuildsTheClipsAndAnUndoRestoresThem) {
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    const auto before = doc.toVar();
    const int calls = counter.calls;
    ASSERT_TRUE(swipeTakeComp(doc, track, id, 4.0, 8.0, 1, 0.5));
    EXPECT_EQ(counter.calls, calls + 1);
    ASSERT_EQ(clipCount(), 2);
    EXPECT_EQ(doc.getTrack(track)->clips[1].assetRef, "Audio/take-2.wav");
    EXPECT_NEAR(doc.getTrack(track)->clips[1].sourceStartSeconds, 0.25 + (4.0 - kCompCrossfadeBeats / 2.0) * 0.5, 1e-9);

    TimelineDoc undone;
    ASSERT_TRUE(undone.fromVar(before));
    EXPECT_EQ(undone.getTrack(track)->clips.size(), 1u);
    EXPECT_FALSE(swipeTakeComp(doc, track, id, 4.0, 8.0, 1, 0.5)) << "no change, no undo step";
}

TEST_F(TakeCompDocTest, SavesAndLoadsAndAProjectWithoutTakesIsByteIdentical) {
    TimelineDoc plain;
    plain.addTrack(TrackKind::Audio, "x");
    EXPECT_FALSE(juce::JSON::toString(plain.toVar()).contains("takeSets"));

    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    swipeTakeComp(doc, track, id, 2.0, 3.0, 0, 0.5);
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(doc.toVar()));
    EXPECT_EQ(loaded.getTrack(track)->takeSets, doc.getTrack(track)->takeSets);
    EXPECT_EQ(juce::JSON::toString(loaded.toVar()), juce::JSON::toString(doc.toVar()));
}

TEST_F(TakeCompDocTest, AMalformedTakeSetOrAnEscapingRefFailsTheLoad) {
    addTakeSet(doc, track, fourPasses(), 0.5);
    auto text = juce::JSON::toString(doc.toVar());
    EXPECT_TRUE(TimelineDoc().fromVar(juce::JSON::parse(text)));
    EXPECT_FALSE(TimelineDoc().fromVar(juce::JSON::parse(text.replace("Audio/take-1.wav", "../take-1.wav"))));
    EXPECT_FALSE(TimelineDoc().fromVar(juce::JSON::parse(text.replace("\"take\": 3", "\"take\": 9"))));
}

TEST_F(TakeCompDocTest, OnlyAnAudioTrackWithTwoTakesTakesASet) {
    const auto midi = doc.addTrack(TrackKind::Midi, "Keys");
    EXPECT_EQ(addTakeSet(doc, midi, fourPasses(), 0.5), 0);
    auto one = fourPasses();
    one.resize(1);
    EXPECT_EQ(addTakeSet(doc, track, one, 0.5), 0);
}

TEST_F(TakeCompDocTest, TakesNotInTheCompStayVisibleToTheAssetBookkeeping) {
    addTakeSet(doc, track, fourPasses(), 0.5);
    std::set<juce::String> seen;
    doc.forEachStoredVariationClip([&](const Clip& c) { seen.insert(c.assetRef); });
    EXPECT_EQ(seen.size(), 4u) << "a save, a Save As and the unused-asset sweep must all see every take";
    EXPECT_TRUE(doc.remapStoredAssetRefs({{"Audio/take-2.wav", "Audio/moved.wav"}}));
    EXPECT_EQ(doc.getTrack(track)->takeSets[0].takes[1].assetRef, "Audio/moved.wav");
}

TEST_F(TakeCompDocTest, KeepingTheCompositeForgetsTheTakesAndLeavesTheClips) {
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    swipeTakeComp(doc, track, id, 4.0, 8.0, 1, 0.5);
    ASSERT_TRUE(keepTakeComposite(doc, track, id));
    EXPECT_TRUE(doc.getTrack(track)->takeSets.empty());
    EXPECT_EQ(clipCount(), 2);
}

// ---- Solo one take: it plays alone over its span in place of the composite, only on its own track. ----

namespace {
// What the snapshot plays on `track`: "assetRef@startBeat+length" per audio clip, in order.
std::vector<std::string> played(const TimelineDoc& doc, TrackId track) {
    const auto snapshot = TimelineSnapshot::buildFrom(doc);
    std::vector<std::string> out;
    for (const auto& info : snapshot->tracks)
        if (info.trackId == track.value)
            for (int i = 0; i < info.numAudioClips; ++i) {
                const auto& c = snapshot->audioClips[(size_t)(info.firstAudioClip + i)];
                out.push_back(std::string(c.assetRef) + "@" + std::to_string((int)c.startBeat) + "+" +
                              std::to_string((int)c.lengthBeats));
            }
    return out;
}
} // namespace

TEST_F(TakeCompDocTest, SoloingATakeSwapsTheCompClipsForThatTakeAloneAndASecondPressRestoresThem) {
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    ASSERT_TRUE(swipeTakeComp(doc, track, id, 2.0, 3.0, 0, 0.5));
    const auto composite = played(doc, track);
    ASSERT_GE(composite.size(), 3u);

    ASSERT_TRUE(toggleSoloTake(doc, track, id, 1));
    EXPECT_EQ(played(doc, track), (std::vector<std::string>{"Audio/take-2.wav@0+8"})) << "take 2 alone over its span";
    EXPECT_EQ(doc.getTrack(track)->clips.size(), composite.size()) << "the comp clips stay in the document";

    ASSERT_TRUE(toggleSoloTake(doc, track, id, 3));
    EXPECT_EQ(played(doc, track), (std::vector<std::string>{"Audio/take-4.wav@0+8"})) << "another take replaces it";
    EXPECT_EQ(doc.getTrack(track)->takeSets[0].soloTake, 3) << "one take soloed per set";

    ASSERT_TRUE(toggleSoloTake(doc, track, id, 3));
    EXPECT_EQ(played(doc, track), composite) << "pressing the soloed take again plays the composite";
    EXPECT_EQ(doc.getTrack(track)->takeSets[0].soloTake, -1);
    EXPECT_FALSE(toggleSoloTake(doc, track, id, 9)) << "no such take";
}

TEST_F(TakeCompDocTest, TheSoloedTakeKeepsTheCompsGainFadesAndTheClipsAroundTheSpanPlayAsUsual) {
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    const auto clipId = doc.getTrack(track)->clips[0].id;
    ASSERT_TRUE(doc.setClipGainDb(clipId, -6.0));
    const auto outside = doc.addClip(track, 20.0, 2.0, "later");
    ASSERT_TRUE(doc.setClipAsset(outside, "Audio/other.wav", 0.0));
    ASSERT_TRUE(toggleSoloTake(doc, track, id, 0));

    const auto snapshot = TimelineSnapshot::buildFrom(doc);
    const auto& info = snapshot->tracks[0];
    ASSERT_EQ(info.numAudioClips, 2);
    EXPECT_NEAR(snapshot->audioClips[(size_t)info.firstAudioClip].gainLinear, std::pow(10.0, -6.0 / 20.0), 1e-4);
    EXPECT_STREQ(snapshot->audioClips[(size_t)info.firstAudioClip + 1].assetRef, "Audio/other.wav");
    EXPECT_EQ(clipLabelOf(*doc.getTrack(track), doc.getTrack(track)->clips[0]), "Take 1 (solo)");
}

TEST_F(TakeCompDocTest, SoloOnOneTrackNeverReachesAnother) {
    const auto other = doc.addTrack(TrackKind::Audio, "Gtr");
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    const auto clip = doc.addClip(other, 0.0, 8.0, "riff");
    ASSERT_TRUE(doc.setClipAsset(clip, "Audio/take-2.wav", 0.0)); // the same file, on another track
    ASSERT_TRUE(toggleSoloTake(doc, track, id, 0));
    EXPECT_EQ(played(doc, other), (std::vector<std::string>{"Audio/take-2.wav@0+8"}));
    EXPECT_EQ(played(doc, track), (std::vector<std::string>{"Audio/take-1.wav@0+8"}));
}

TEST_F(TakeCompDocTest, TheSoloedTakeIsSavedOnlyWhenSetAndItsRangeIsChecked) {
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    EXPECT_FALSE(juce::JSON::toString(doc.toVar()).contains("soloTake")) << "older files stay byte-identical";
    ASSERT_TRUE(toggleSoloTake(doc, track, id, 2));
    const auto text = juce::JSON::toString(doc.toVar());
    EXPECT_TRUE(text.contains("soloTake"));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(text)));
    EXPECT_EQ(loaded.getTrack(track)->takeSets[0].soloTake, 2);
    EXPECT_FALSE(TimelineDoc().fromVar(juce::JSON::parse(text.replace("\"soloTake\": 2", "\"soloTake\": 9"))));
}

TEST_F(TakeCompDocTest, ASwipeWhileSoloedKeepsTheSoloAndUndoRestoresThePreviousState) {
    const int id = addTakeSet(doc, track, fourPasses(), 0.5);
    const auto before = doc.toVar();
    ASSERT_TRUE(toggleSoloTake(doc, track, id, 1));
    ASSERT_TRUE(swipeTakeComp(doc, track, id, 2.0, 3.0, 0, 0.5));
    EXPECT_EQ(doc.getTrack(track)->takeSets[0].soloTake, 1);
    TimelineDoc undone;
    ASSERT_TRUE(undone.fromVar(before));
    EXPECT_EQ(undone.getTrack(track)->takeSets[0].soloTake, -1);
}

// Regression test for FRO2867: duplicateTrack copied the comp clips but never the take set behind them.
TEST_F(TakeCompDocTest, ADuplicatedTrackKeepsItsTakesAndCompPicksInOneUndoStep) {
    auto takes = fourPasses();
    takes.pop_back();
    const int id = addTakeSet(doc, track, takes, 0.5);
    ASSERT_TRUE(swipeTakeComp(doc, track, id, 4.0, 8.0, 0, 0.5));
    ASSERT_EQ(doc.getTrack(track)->takeSets[0].comp.size(), 2u);

    AppUndoManager undo;
    undo.beginNewTransaction();
    TrackId copy;
    ASSERT_TRUE(undo.recordTimelineChange(doc, [&] { copy = doc.duplicateTrack(track, "Vox copy", 0xff102030, {}); }));
    ASSERT_TRUE(copy.isValid());

    const auto* from = doc.getTrack(track);
    const auto* to = doc.getTrack(copy);
    ASSERT_EQ(to->takeSets.size(), 1u);
    EXPECT_EQ(to->takeSets, from->takeSets) << "the same three takes and the same two comp picks";
    ASSERT_EQ(to->clips.size(), from->clips.size());
    for (const auto& clip : to->clips)
        EXPECT_TRUE(isCompClipOf(to->takeSets[0], clip.assetRef, clip.startBeat));

    ASSERT_TRUE(undo.undo());
    EXPECT_EQ(doc.getTracks().size(), 1u) << "one undo removes the copy";
    ASSERT_EQ(doc.getTrack(track)->takeSets.size(), 1u) << "the original's takes are intact";
    EXPECT_EQ(doc.getTrack(track)->takeSets[0].takes.size(), 3u);
}

TEST_F(TakeCompDocTest, ADuplicatedTrackSavesAndLoadsWithItsTakes) {
    addTakeSet(doc, track, fourPasses(), 0.5);
    const auto copy = doc.duplicateTrack(track, "Vox copy", 0xff102030, {});
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(doc.toVar()));
    ASSERT_NE(loaded.getTrack(copy), nullptr);
    EXPECT_EQ(loaded.getTrack(copy)->takeSets, doc.getTrack(track)->takeSets);
}
