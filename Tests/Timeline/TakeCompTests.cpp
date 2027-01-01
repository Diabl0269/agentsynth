// The take lanes' model: the comp a track plays, the lit stretches read back from it, cutting a loop recording into
// passes, every operation on a lane and its clips (one notification, one undo step each) and the saved form
// (docs/timeline/take-comping.md).
#include "AppUndoManager.h"
#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/ClipSourceTime.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include <gtest/gtest.h>
#include <set>

using namespace synth;

namespace {
constexpr double kSpb = 0.5;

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

// "assetRef@start+length" in whole beats per clip, so a few samples of seam overlap read as the bar they belong to.
std::string shapeOf(const std::string& ref, double start, double length) {
    return ref + "@" + std::to_string(std::lround(start)) + "+" + std::to_string(std::lround(length));
}

std::vector<std::string> shapesOf(const std::vector<Clip>& clips) {
    std::vector<std::string> out;
    for (const auto& clip : clips)
        out.push_back(shapeOf(clip.assetRef.toStdString(), clip.startBeat, clip.lengthBeats));
    return out;
}

// What the snapshot plays on `track`.
std::vector<std::string> played(const TimelineDoc& doc, TrackId track) {
    const auto snapshot = TimelineSnapshot::buildFrom(doc);
    std::vector<std::string> out;
    for (const auto& info : snapshot->tracks)
        if (info.trackId == track.value)
            for (int i = 0; i < info.numAudioClips; ++i) {
                const auto& c = snapshot->audioClips[(size_t)(info.firstAudioClip + i)];
                out.push_back(shapeOf(std::string(c.assetRef), c.startBeat, c.lengthBeats));
            }
    return out;
}

using Shapes = std::vector<std::string>;
} // namespace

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
    const Track& vox() const { return *doc.getTrack(track); }
    TakeLaneId lane(size_t index) const { return vox().takeLanes.at(index).id; }
    const Clip& laneClip(size_t index) const { return vox().takeLanes.at(index).clips.at(0); }
    // To the nearest 1/32 beat, so a seam's crossfade reads as the bar line it sits on.
    std::vector<LitSpan> lit(size_t index, double secondsPerBeat = kSpb) const {
        auto spans = litSpansOf(vox(), vox().takeLanes.at(index), laneClip(index), {secondsPerBeat});
        for (auto& span : spans)
            span = {std::round(span.startBeat * 32.0) / 32.0, std::round(span.endBeat * 32.0) / 32.0};
        return spans;
    }
    bool swipe(size_t index, double from, double to) { return doc.compTakeLane(lane(index), from, to, kSpb); }
    void record() { ASSERT_TRUE(addTakes(doc, track, fourPasses(), {kSpb})); }

    // Runs `edit` as one undo step: one notification, and one undo puts the document back exactly.
    void expectOneUndoStep(const std::function<void()>& edit, const char* what) {
        AppUndoManager undo;
        undo.beginNewTransaction();
        const auto before = juce::JSON::toString(doc.toVar());
        const int calls = counter.calls;
        ASSERT_TRUE(undo.recordTimelineChange(doc, edit)) << what;
        EXPECT_EQ(counter.calls, calls + 1) << what;
        const auto after = juce::JSON::toString(doc.toVar());
        EXPECT_NE(after, before) << what;
        ASSERT_TRUE(undo.undo()) << what;
        EXPECT_EQ(juce::JSON::toString(doc.toVar()), before) << what;
        ASSERT_TRUE(undo.redo()) << what;
        EXPECT_EQ(juce::JSON::toString(doc.toVar()), after) << what;
        ASSERT_TRUE(undo.undo()) << what;
    }

    TimelineDoc doc;
    Counter counter;
    TrackId track;
};

TEST_F(TakeCompDocTest, EachPassGetsALaneOfItsOwnAndTheTrackPlaysTheLatest) {
    const int before = counter.calls;
    record();
    EXPECT_EQ(counter.calls, before + 1);
    ASSERT_EQ(vox().takeLanes.size(), 4u);
    EXPECT_EQ(vox().takeLanes[0].name, "Take 1");
    EXPECT_EQ(vox().takeLanes[3].name, "Take 4");
    EXPECT_EQ(shapesOf(vox().clips), (Shapes{"Audio/take-4.wav@0+8"}));
    EXPECT_EQ(lit(3), (std::vector<LitSpan>{{0.0, 8.0}}));
    EXPECT_TRUE(lit(0).empty());
}

TEST_F(TakeCompDocTest, AShortLastPassLeavesTheEarlierOnePlayingAfterIt) {
    ASSERT_TRUE(addTakes(doc, track, {{"Audio/a.wav", 0, 0, 8, {}}, {"Audio/b.wav", 0, 0, 4, {}}}, {kSpb}));
    EXPECT_EQ(shapesOf(vox().clips), (Shapes{"Audio/b.wav@0+4", "Audio/a.wav@4+4"}));
}

TEST_F(TakeCompDocTest, PassesFillFreeLanesDownFromThePickedOneBeforeAddingAny) {
    const auto first = doc.addTakeLane(track), second = doc.addTakeLane(track), third = doc.addTakeLane(track);
    const auto taken = doc.addClip({track, third}, 0.0, 8.0, "old");
    ASSERT_TRUE(doc.setClipAsset(taken, "Audio/old.wav", 0.0));
    auto passes = fourPasses();
    passes.resize(2);
    ASSERT_TRUE(addTakes(doc, track, passes, {kSpb}, second));
    ASSERT_EQ(vox().takeLanes.size(), 4u) << "the busy third lane is skipped and one lane is added";
    EXPECT_TRUE(doc.getTakeLane(first)->clips.empty()) << "nothing goes above the picked lane";
    EXPECT_EQ(shapesOf(vox().takeLanes[1].clips), (Shapes{"Audio/take-1.wav@0+8"}));
    EXPECT_EQ(shapesOf(vox().takeLanes[2].clips), (Shapes{"Audio/old.wav@0+8"}));
    EXPECT_EQ(shapesOf(vox().takeLanes[3].clips), (Shapes{"Audio/take-2.wav@0+8"}));
}

TEST_F(TakeCompDocTest, ASwipePlaysThatLaneThereAndTheOthersGiveWay) {
    record();
    ASSERT_TRUE(swipe(0, 2.0, 4.0));
    EXPECT_EQ(shapesOf(vox().clips), (Shapes{"Audio/take-4.wav@0+2", "Audio/take-1.wav@2+2", "Audio/take-4.wav@4+4"}));
    EXPECT_EQ(lit(0), (std::vector<LitSpan>{{2.0, 4.0}}));
    EXPECT_EQ(lit(3), (std::vector<LitSpan>{{0.0, 2.0}, {4.0, 8.0}}));
    EXPECT_FALSE(swipe(0, 2.0, 4.0)) << "the same stretch again changes nothing";
    ASSERT_TRUE(swipe(3, 0.0, 8.0));
    EXPECT_EQ(shapesOf(vox().clips), (Shapes{"Audio/take-4.wav@0+8"})) << "pieces of one take join up again";
}

TEST_F(TakeCompDocTest, ARepitchedTakeIsPlayedAgainAndNeverJoinsItsOldPitch) {
    record();
    const auto lane = vox().takeLanes[3].clips.front().id;
    ASSERT_TRUE(doc.setClipPitchSemitones(lane, 3.0)) << "a lane clip takes a pitch like a track clip";
    ASSERT_TRUE(swipe(3, 2.0, 4.0)) << "the track plays that take, but at the old pitch";
    ASSERT_EQ(vox().clips.size(), 3u) << "pieces at two pitches stay apart";
    EXPECT_EQ(vox().clips[0].pitchSemitones, 0.0);
    EXPECT_EQ(vox().clips[1].pitchSemitones, 3.0);
    EXPECT_EQ(vox().clips[2].pitchSemitones, 0.0);
    EXPECT_FALSE(swipe(3, 2.0, 4.0)) << "the same stretch again changes nothing";
}

TEST_F(TakeCompDocTest, SeamsOverlapUpToTheCutSoTheClipCrossfadeJoinsThem) {
    record();
    ASSERT_TRUE(swipe(0, 4.0, 8.0));
    ASSERT_EQ(vox().clips.size(), 2u);
    const auto &a = vox().clips[0], &b = vox().clips[1];
    EXPECT_NEAR(a.startBeat + a.lengthBeats, 4.0, 1e-9) << "the earlier take is gone by the cut";
    EXPECT_NEAR(a.startBeat + a.lengthBeats - b.startBeat, kCompCrossfadeBeats, 1e-9);
    std::vector<CrossfadeSpan> spans{{a.startBeat, a.lengthBeats, true}, {b.startBeat, b.lengthBeats, true}};
    const auto fades = crossfadedFades(spans, std::vector<CrossfadeFades>(2));
    EXPECT_NEAR(fades[0].fadeOutBeats, kCompCrossfadeBeats, 1e-9);
    EXPECT_NEAR(fades[1].fadeInBeats, kCompCrossfadeBeats, 1e-9);
}

// Regression test for FRO3594: comps saved with the crossfade across the cut let the earlier take's next note through.
TEST_F(TakeCompDocTest, AnOldSeamEndsAtTheCutOnLoadAndACrossfadeMadeByHandStays) {
    record();
    ASSERT_TRUE(swipe(0, 4.0, 8.0));
    const double start = vox().clips.at(1).startBeat;
    const auto savedWithOverlap = [&](double overlap) {
        auto saved = doc.toVar();
        auto& clips = *saved["tracks"][0]["clips"].getArray();
        for (auto& clip : clips)
            clip.getDynamicObject()->removeProperty("pickedLane");
        clips.getReference(0).getDynamicObject()->setProperty("lengthBeats", start + overlap);
        return saved;
    };
    const auto firstLength = [&](const TimelineDoc& from) { return from.getTrack(track)->clips.at(0).lengthBeats; };
    TimelineDoc loaded, again, byHand;
    ASSERT_TRUE(loaded.fromVar(savedWithOverlap(kCompCrossfadeBeats)));
    EXPECT_NEAR(firstLength(loaded), start + kCompCrossfadeBeats / 2.0, 1e-9);
    ASSERT_TRUE(again.fromVar(loaded.toVar()));
    EXPECT_EQ(juce::JSON::toString(again.toVar()), juce::JSON::toString(loaded.toVar())) << "once only";
    ASSERT_TRUE(byHand.fromVar(savedWithOverlap(0.5)));
    EXPECT_NEAR(firstLength(byHand), start + 0.5, 1e-9);
}

TEST_F(TakeCompDocTest, ASwipeWhereTheLaneIsEmptyLeavesTheTrackAlone) {
    ASSERT_TRUE(addTakes(doc, track, {{"Audio/a.wav", 0, 0, 8, {}}, {"Audio/b.wav", 0, 0, 4, {}}}, {kSpb}));
    ASSERT_TRUE(swipe(0, 0.0, 8.0));
    EXPECT_FALSE(swipe(1, 5.0, 7.0));
    EXPECT_EQ(shapesOf(vox().clips), (Shapes{"Audio/a.wav@0+8"}));
}

// Regression test for FRO3081: a comp clip dragged away kept its lane lit where it used to play.
TEST_F(TakeCompDocTest, MovingOrDeletingWhatTheTrackPlaysMovesTheLitStretches) {
    record();
    const auto id = vox().clips[0].id;
    ASSERT_TRUE(doc.moveClip(id, 16.0));
    EXPECT_TRUE(lit(3).empty()) << "it plays somewhere else now, so the lane has nothing lit";
    ASSERT_TRUE(doc.moveClip(id, 0.0));
    EXPECT_EQ(lit(3).size(), 1u);
    ASSERT_TRUE(doc.resizeClip(id, 3.0));
    EXPECT_EQ(lit(3), (std::vector<LitSpan>{{0.0, 3.0}})) << "a trimmed clip lights what is left of it";
    ASSERT_TRUE(doc.removeClip(id));
    EXPECT_TRUE(lit(3).empty());
}

// Regression test for FRO3081: solo never reached the lanes' lit state.
TEST_F(TakeCompDocTest, ASoloedLaneIsTheOnlyLitOne) {
    record();
    ASSERT_TRUE(toggleSoloLane(doc, lane(1)));
    EXPECT_EQ(lit(1), (std::vector<LitSpan>{{0.0, 8.0}}));
    EXPECT_TRUE(lit(3).empty());
    ASSERT_TRUE(toggleSoloLane(doc, lane(1)));
    EXPECT_TRUE(lit(1).empty());
    EXPECT_EQ(lit(3).size(), 1u);
}

TEST_F(TakeCompDocTest, EveryLaneOperationIsOneUndoStep) {
    record();
    ASSERT_TRUE(swipe(0, 2.0, 4.0));
    const auto clip = laneClip(1).id;
    expectOneUndoStep([&] { doc.addTakeLane(track, {}, 1); }, "insert a lane");
    expectOneUndoStep([&] { doc.removeTakeLane(lane(0)); }, "delete a lane");
    expectOneUndoStep([&] { doc.moveTakeLane(lane(0), 2); }, "reorder");
    expectOneUndoStep([&] { doc.setTakeLaneName(lane(0), "Loud"); }, "rename");
    expectOneUndoStep([&] { doc.duplicateTakeLane(lane(0)); }, "duplicate a lane");
    expectOneUndoStep([&] { doc.setTakeLaneHeightScale(track, 1.5); }, "lane height");
    expectOneUndoStep([&] { doc.clearTakeLanes(track); }, "keep the composite");
    expectOneUndoStep([&] { swipe(2, 1.0, 3.0); }, "swipe");
    expectOneUndoStep([&] { toggleSoloLane(doc, lane(2)); }, "solo");
    expectOneUndoStep([&] { doc.moveClip(clip, 4.0); }, "move in the lane");
    expectOneUndoStep([&] { doc.moveClipToTrack(clip, {track, lane(3)}, 8.0); }, "move to another lane");
    expectOneUndoStep([&] { doc.moveClipToTrack(clip, track, 8.0); }, "move to the track");
    expectOneUndoStep([&] { doc.resizeClip(clip, 4.0); }, "resize");
    expectOneUndoStep([&] { doc.splitClip(clip, 4.0); }, "split");
    expectOneUndoStep([&] { doc.duplicateClip(clip); }, "duplicate");
    expectOneUndoStep([&] { doc.removeClip(clip); }, "delete");
    expectOneUndoStep([&] { doc.setClipMuted(clip, true); }, "mute");
    expectOneUndoStep([&] { doc.setClipGainDb(clip, -3.0); }, "gain");
    expectOneUndoStep([&] { doc.deleteRowRange({ClipRow{track, lane(1)}}, 2.0, 4.0, false, kSpb); }, "delete a range");
}

TEST_F(TakeCompDocTest, EditsOnALaneAreNotHeardUntilPicked) {
    record();
    const auto before = played(doc, track);
    ASSERT_TRUE(doc.moveClip(laneClip(0).id, 2.0));
    ASSERT_TRUE(doc.resizeClip(laneClip(1).id, 2.0));
    ASSERT_TRUE(doc.removeTakeLane(lane(3))) << "even the lane that plays: what the track plays is its own";
    EXPECT_EQ(played(doc, track), before);
}

TEST_F(TakeCompDocTest, AClipMovesBetweenALaneAndAnyAudioTrackKeepingItsIdAndSound) {
    record();
    const auto other = doc.addTrack(TrackKind::Audio, "Gtr");
    const auto midi = doc.addTrack(TrackKind::Midi, "Keys");
    const auto id = laneClip(0).id;
    ASSERT_TRUE(doc.setClipGainDb(id, -4.0));
    ASSERT_TRUE(doc.moveClipToTrack(id, other, 12.0));
    EXPECT_EQ(doc.getRowForClip(id), ClipRow(other));
    EXPECT_NEAR(doc.getClip(id)->gainDb, -4.0, 1e-9);
    EXPECT_FALSE(doc.moveClipToTrack(id, midi, 0.0)) << "a MIDI track cannot play it";
    ASSERT_TRUE(doc.moveClipToTrack(id, {track, lane(0)}, 0.0));
    EXPECT_EQ(doc.getRowForClip(id), (ClipRow{track, lane(0)}));

    const auto notes = doc.addClip(midi, 0.0, 4.0, "riff");
    EXPECT_FALSE(doc.moveClipToTrack(notes, {track, lane(0)}, 0.0)) << "a take lane holds audio only";
}

TEST_F(TakeCompDocTest, OnlyAnUnfrozenAudioTrackTakesLanes) {
    const auto midi = doc.addTrack(TrackKind::Midi, "Keys");
    EXPECT_FALSE(doc.addTakeLane(midi).isValid());
    EXPECT_FALSE(addTakes(doc, midi, fourPasses(), {kSpb}));
    EXPECT_FALSE(addTakes(doc, track, {{"../escape.wav", 0, 0, 4, {}}}, {kSpb}));
    EXPECT_TRUE(vox().takeLanes.empty());
}

TEST_F(TakeCompDocTest, TheEmptyLastLaneBecomesARealOneOnlyWhenAnEditSettlesIt) {
    const auto empty = ClipRow::newLaneOf(track);
    EXPECT_TRUE(empty.isLane());
    EXPECT_TRUE(vox().takeLanes.empty());
    const auto row = doc.settleRow(empty);
    EXPECT_FALSE(row.isNewLane());
    ASSERT_EQ(vox().takeLanes.size(), 1u);
    EXPECT_EQ(row, (ClipRow{track, lane(0)}));
    EXPECT_EQ(doc.settleRow(row), row) << "a row that exists is itself";
}

TEST_F(TakeCompDocTest, SavesAndLoadsAndAProjectWithoutLanesIsUnchanged) {
    const auto plain = juce::JSON::toString(doc.toVar());
    EXPECT_FALSE(plain.contains("takeLanes"));
    EXPECT_FALSE(plain.contains("soloLane"));
    EXPECT_FALSE(plain.contains("takeLaneHeightScale"));

    record();
    swipe(0, 2.0, 3.0);
    doc.addTakeLane(track, "Empty one");
    doc.setTakeLaneHeightScale(track, 1.4);
    toggleSoloLane(doc, lane(2));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(doc.toVar()));
    EXPECT_EQ(juce::JSON::toString(loaded.toVar()), juce::JSON::toString(doc.toVar()));
    EXPECT_EQ(played(loaded, track), played(doc, track));
    const auto fresh = loaded.addTakeLane(track);
    for (const auto& existing : vox().takeLanes)
        EXPECT_NE(fresh, existing.id) << "a loaded document hands out ids past the ones it read";
}

TEST_F(TakeCompDocTest, AMalformedLaneOrAnEscapingRefFailsTheLoad) {
    record();
    ASSERT_TRUE(toggleSoloLane(doc, lane(0)));
    const auto text = juce::JSON::toString(doc.toVar());
    EXPECT_TRUE(TimelineDoc().fromVar(juce::JSON::parse(text)));
    EXPECT_FALSE(TimelineDoc().fromVar(juce::JSON::parse(text.replace("Audio/take-1.wav", "../take-1.wav"))));
    const auto solo = "\"soloLane\": " + juce::String(lane(0).value);
    ASSERT_TRUE(text.contains(solo));
    EXPECT_FALSE(TimelineDoc().fromVar(juce::JSON::parse(text.replace(solo, "\"soloLane\": 99999"))));
}

TEST_F(TakeCompDocTest, AProjectSavedWithTakeSetsOpensWithItsTakesOnLanesAndTheSameSound) {
    const auto id = doc.addClip(track, 0.0, 8.0, "Take 2");
    ASSERT_TRUE(doc.setClipAsset(id, "Audio/take-2.wav", 0.25));
    auto saved = doc.toVar();
    const auto sets = juce::JSON::parse(R"([{"id":1,"soloTake":0,"takes":[
        {"assetRef":"Audio/take-1.wav","sourceStartSeconds":0.0,"startBeat":0.0,"lengthBeats":8.0,"name":"Loud"},
        {"assetRef":"Audio/take-2.wav","sourceStartSeconds":0.25,"startBeat":0.0,"lengthBeats":8.0}],
        "comp":[{"startBeat":0.0,"endBeat":8.0,"take":1}]}])");
    saved["tracks"][0].getDynamicObject()->setProperty("takeSets", sets);
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(saved));
    const auto& lanes = loaded.getTrack(track)->takeLanes;
    ASSERT_EQ(lanes.size(), 2u);
    EXPECT_EQ(lanes[0].clips.at(0).name, "Loud");
    EXPECT_EQ(shapesOf(lanes[1].clips), (Shapes{"Audio/take-2.wav@0+8"}));
    EXPECT_EQ(loaded.getTrack(track)->soloLane, lanes[0].id);
    EXPECT_NE(lanes[0].clips[0].id, id);
    EXPECT_NE(lanes[0].clips[0].id, lanes[1].clips[0].id);
    ASSERT_TRUE(toggleSoloLane(loaded, lanes[0].id));
    EXPECT_EQ(litSpansOf(*loaded.getTrack(track), lanes[1], lanes[1].clips[0], {kSpb}),
              (std::vector<LitSpan>{{0.0, 8.0}}));
}

TEST_F(TakeCompDocTest, TakesNotPlayedStayVisibleToTheAssetBookkeeping) {
    record();
    std::set<juce::String> seen;
    doc.forEachStoredVariationClip([&](const Clip& c) { seen.insert(c.assetRef); });
    EXPECT_EQ(seen.size(), 4u) << "a save, a Save As and the unused-asset sweep must all see every take";
    EXPECT_TRUE(doc.remapStoredAssetRefs({{"Audio/take-2.wav", "Audio/moved.wav"}}));
    EXPECT_EQ(laneClip(1).assetRef, "Audio/moved.wav");
}

TEST_F(TakeCompDocTest, KeepingTheCompositeForgetsTheLanesAndLeavesTheClips) {
    record();
    swipe(1, 4.0, 8.0);
    const auto before = played(doc, track);
    ASSERT_TRUE(doc.clearTakeLanes(track));
    EXPECT_TRUE(vox().takeLanes.empty());
    EXPECT_EQ(played(doc, track), before);
    EXPECT_FALSE(doc.clearTakeLanes(track));
}

TEST_F(TakeCompDocTest, SoloingALanePlaysItAloneAndASecondPressPlaysTheCompAgain) {
    record();
    ASSERT_TRUE(swipe(0, 2.0, 3.0));
    const auto composite = played(doc, track);
    ASSERT_EQ(composite.size(), 3u);
    ASSERT_TRUE(toggleSoloLane(doc, lane(1)));
    EXPECT_EQ(played(doc, track), (Shapes{"Audio/take-2.wav@0+8"}));
    EXPECT_EQ(vox().clips.size(), composite.size()) << "the comp clips stay in the document";
    EXPECT_EQ(clipLabelOf(vox(), vox().clips[0]), "Take 2 (solo)");
    ASSERT_TRUE(toggleSoloLane(doc, lane(3)));
    EXPECT_EQ(played(doc, track), (Shapes{"Audio/take-4.wav@0+8"})) << "one lane soloed per track";
    ASSERT_TRUE(toggleSoloLane(doc, lane(3)));
    EXPECT_EQ(played(doc, track), composite);
}

TEST_F(TakeCompDocTest, ASoloedLaneLeavesClipsThatCameFromNoLaneAndOtherTracks) {
    record();
    const auto later = doc.addClip(track, 20.0, 2.0, "later");
    ASSERT_TRUE(doc.setClipAsset(later, "Audio/other.wav", 0.0));
    const auto other = doc.addTrack(TrackKind::Audio, "Gtr");
    const auto riff = doc.addClip(other, 0.0, 8.0, "riff");
    ASSERT_TRUE(doc.setClipAsset(riff, "Audio/take-2.wav", 0.0)); // the same file, on another track
    ASSERT_TRUE(doc.setClipGainDb(laneClip(0).id, -6.0));
    ASSERT_TRUE(toggleSoloLane(doc, lane(0)));
    EXPECT_EQ(played(doc, track), (Shapes{"Audio/take-1.wav@0+8", "Audio/other.wav@20+2"}));
    EXPECT_EQ(played(doc, other), (Shapes{"Audio/take-2.wav@0+8"}));
    const auto snapshot = TimelineSnapshot::buildFrom(doc);
    const auto first = (size_t)snapshot->tracks[0].firstAudioClip;
    EXPECT_NEAR(snapshot->audioClips[first].gainLinear, std::pow(10.0, -6.0 / 20.0), 1e-4) << "at its own volume";
}

TEST_F(TakeCompDocTest, ASwipeWhileSoloedKeepsTheSolo) {
    record();
    ASSERT_TRUE(toggleSoloLane(doc, lane(1)));
    ASSERT_TRUE(swipe(0, 2.0, 3.0));
    EXPECT_EQ(vox().soloLane, lane(1));
    ASSERT_TRUE(doc.removeTakeLane(lane(1)));
    EXPECT_FALSE(vox().soloLane.isValid()) << "a deleted lane leaves no solo behind";
}

// Regression test for FRO3594: two lanes holding the same recording both lit when either was picked.
class TwinTakesTest : public TakeCompDocTest {
protected:
    void SetUp() override {
        TakeCompDocTest::SetUp();
        const Take same{"Audio/same.wav", 0.0, 0.0, 8.0, {}};
        ASSERT_TRUE(addTakes(doc, track, {same, same, {"Audio/other.wav", 0.0, 0.0, 8.0, {}}}, {kSpb}));
    }
    using Spans = std::vector<LitSpan>;
    void expectLit(const Spans& first, const Spans& second, const char* what) const {
        EXPECT_EQ(lit(0), first) << what;
        EXPECT_EQ(lit(1), second) << what;
    }
    // As a project saved before the picked lane was stored.
    juce::var savedWithoutPickedLanes() const {
        auto saved = doc.toVar();
        for (auto& clip : *saved["tracks"][0]["clips"].getArray())
            clip.getDynamicObject()->removeProperty("pickedLane");
        return saved;
    }
};

TEST_F(TwinTakesTest, PickingEitherLightsOnlyThatOneAndIsAnUndoStepOfItsOwn) {
    ASSERT_TRUE(swipe(0, 2.0, 6.0));
    expectLit({{2.0, 6.0}}, {}, "the first picked");
    expectOneUndoStep([&] { swipe(1, 2.0, 6.0); }, "pick its twin");
    ASSERT_TRUE(swipe(1, 2.0, 6.0));
    expectLit({}, {{2.0, 6.0}}, "the second picked");
    EXPECT_FALSE(swipe(1, 2.0, 6.0)) << "the same pick again changes nothing";
    ASSERT_TRUE(swipe(0, 2.0, 4.0));
    expectLit({{2.0, 4.0}}, {{4.0, 6.0}}, "half each");
    ASSERT_TRUE(swipe(1, 2.0, 4.0));
    EXPECT_EQ(vox().clips.size(), 3u) << "pieces of one lane join up again";
}

TEST_F(TwinTakesTest, ThePickedLaneSurvivesEveryEditOfTheClip) {
    ASSERT_TRUE(swipe(1, 0.0, 8.0));
    const auto id = vox().clips.at(0).id;
    ASSERT_TRUE(doc.splitClipAtTempo(id, 4.0, synth::SongTempo(kSpb)).first.isValid());
    expectLit({}, {{0.0, 8.0}}, "split");
    ASSERT_TRUE(doc.moveClip(id, 16.0));
    expectLit({}, {{4.0, 8.0}}, "moved away");
    ASSERT_TRUE(doc.moveClip(id, 0.0));
    expectLit({}, {{0.0, 8.0}}, "and back");
    const auto copy = doc.duplicateClip(id);
    ASSERT_TRUE(copy.isValid());
    EXPECT_EQ(doc.getClip(copy)->pickedLane, lane(1)) << "duplicated";

    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(doc.toVar()));
    EXPECT_EQ(loaded.getTrack(track)->clips.at(0).pickedLane, lane(1)) << "saved and loaded";
    const auto other = doc.duplicateTrack(track, "Copy", 0xff102030, {});
    const auto& to = *doc.getTrack(other);
    EXPECT_EQ(to.clips.at(0).pickedLane, to.takeLanes.at(1).id) << "a duplicated track names its own lane";
}

TEST_F(TwinTakesTest, AClipMovedFromALaneToTheTrackRemembersItAndBackOnALaneForgetsIt) {
    ASSERT_TRUE(doc.removeClip(vox().clips.at(0).id));
    const auto copy = doc.duplicateClip(laneClip(1).id);
    ASSERT_TRUE(doc.moveClipToTrack(copy, track, 0.0));
    expectLit({}, {{0.0, 8.0}}, "moved onto the track");
    ASSERT_TRUE(doc.moveClipToTrack(copy, {track, lane(2)}, 16.0));
    EXPECT_FALSE(doc.getClip(copy)->pickedLane.isValid());
}

TEST_F(TwinTakesTest, WithNoLaneToGoByTheFirstThatHoldsTheSoundIsLit) {
    ASSERT_TRUE(swipe(1, 0.0, 8.0));
    TimelineDoc old;
    ASSERT_TRUE(old.fromVar(savedWithoutPickedLanes()));
    const auto& before = *old.getTrack(track);
    const auto litIn = [&](size_t i) {
        return litSpansOf(before, before.takeLanes[i], before.takeLanes[i].clips.at(0), {kSpb}).size();
    };
    EXPECT_EQ(litIn(0), 1u);
    EXPECT_EQ(litIn(1), 0u);
    EXPECT_FALSE(old.compTakeLane(before.takeLanes[0].id, 2.0, 4.0, kSpb)) << "what is lit already plays";
    EXPECT_TRUE(old.compTakeLane(before.takeLanes[1].id, 2.0, 4.0, kSpb));

    ASSERT_TRUE(doc.removeTakeLane(lane(1)));
    EXPECT_EQ(lit(0), (Spans{{0.0, 8.0}})) << "the picked lane deleted: its twin holds what plays";
    ASSERT_TRUE(doc.duplicateTakeLane(lane(0)).isValid());
    ASSERT_TRUE(doc.setClipMuted(laneClip(0).id, true));
    EXPECT_EQ(lit(1), (Spans{{0.0, 8.0}})) << "a muted take is never the lit one";
}

TEST_F(TwinTakesTest, AStretchThePickedLaneNoLongerHoldsIsLitInItsTwin) {
    ASSERT_TRUE(swipe(1, 0.0, 8.0));
    ASSERT_TRUE(doc.resizeClip(laneClip(1).id, 3.0));
    expectLit({{3.0, 8.0}}, {{0.0, 3.0}}, "the picked take trimmed");
}

// Regression test for FRO2867: duplicateTrack copied the comp clips but never the takes behind them.
TEST_F(TakeCompDocTest, ADuplicatedTrackHasItsOwnCopyOfEveryLane) {
    record();
    ASSERT_TRUE(swipe(0, 4.0, 8.0));
    ASSERT_TRUE(toggleSoloLane(doc, lane(1)));
    AppUndoManager undo;
    undo.beginNewTransaction();
    TrackId copy;
    ASSERT_TRUE(undo.recordTimelineChange(doc, [&] { copy = doc.duplicateTrack(track, "Vox copy", 0xff102030, {}); }));
    const auto* to = doc.getTrack(copy);
    ASSERT_NE(to, nullptr);
    ASSERT_EQ(to->takeLanes.size(), 4u);
    EXPECT_EQ(played(doc, copy), played(doc, track));
    EXPECT_EQ(to->soloLane, to->takeLanes[1].id);
    for (size_t i = 0; i < 4; ++i) {
        EXPECT_EQ(shapesOf(to->takeLanes[i].clips), shapesOf(vox().takeLanes[i].clips));
        EXPECT_NE(to->takeLanes[i].id, lane(i));
        EXPECT_NE(to->takeLanes[i].clips[0].id, laneClip(i).id);
    }
    TimelineDoc loaded;
    EXPECT_TRUE(loaded.fromVar(doc.toVar())) << "no id is used twice";
    ASSERT_TRUE(undo.undo());
    EXPECT_EQ(doc.getTracks().size(), 1u);
}

// The song now runs at twice the tempo the takes were cut at. A take played from its start still plays the same moment;
// a stretch picked from inside a take starts at a fixed place in the file, so the lane really does sound different
// there.
TEST_F(TakeCompDocTest, AfterATempoChangeOnlyWhatStillPlaysTheSameMomentIsLit) {
    record();
    EXPECT_EQ(lit(3, 0.25), (std::vector<LitSpan>{{0.0, 8.0}}));
    ASSERT_TRUE(swipe(0, 4.0, 8.0));
    EXPECT_EQ(lit(3, 0.25), (std::vector<LitSpan>{{0.0, 4.0}}));
    EXPECT_TRUE(lit(0, 0.25).empty());
    EXPECT_EQ(lit(0), (std::vector<LitSpan>{{4.0, 8.0}})) << "and back at the old tempo it is lit again";
}

// Moves sections over a take that runs past their edges. The take and the track hold the same audio, so wherever the
// bars go both must still read the same place in the file, and nothing of the take may go missing.
void expectTheTakeMovesWithItsTrack(double bpmAfterBeatOne, SectionDropMode mode, bool group) {
    SCOPED_TRACE(testing::Message() << bpmAfterBeatOne << " bpm, mode " << (int)mode << (group ? ", two" : ", one"));
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "Vox");
    ASSERT_TRUE(addTakes(doc, track, fourPasses(), {kSpb}));
    TempoChangeList changes;
    changes.items[0].bar = 1;
    changes.items[0].bpm = bpmAfterBeatOne;
    changes.count = 1;
    const TempoMapData map(120.0, 1, 4, changes);
    const SongTempo song{kSpb, &map};
    ASSERT_TRUE(doc.makeSection(1.0, 2.0, "Verse", 0xff808080, song).isValid());
    ASSERT_TRUE(doc.makeSection(2.0, 3.0, "Chorus", 0xff808080, song).isValid());
    std::vector<PlacementId> ids;
    for (const auto& placement : doc.getPlacements())
        ids.push_back(placement.id);
    if (!group)
        ids.pop_back();
    ASSERT_TRUE(doc.movePlacementsTogether(ids, 4.0, mode, song));

    const auto fileSecondsAt = [&](const std::vector<Clip>& clips, double beat) {
        for (const auto& clip : clips)
            if (clip.startBeat <= beat && beat < clip.startBeat + clip.lengthBeats)
                return clip.sourceStartSeconds + clipSecondsBetween(clip, clip.startBeat, beat, song);
        return -1.0;
    };
    const auto& vox = *doc.getTrack(track);
    EXPECT_GE(fileSecondsAt(vox.clips, 4.5), 0.0) << "the moved bar plays";
    for (double beat = 0.5; beat < 8.0; beat += 1.0)
        EXPECT_NEAR(fileSecondsAt(vox.takeLanes.at(3).clips, beat), fileSecondsAt(vox.clips, beat), 1.0e-9) << beat;
}

TEST(TakeCompSectionTest, AMovedSectionCarriesItsPartOfATakeThatRunsPastItsEdges) {
    for (const double bpm : {120.0, 60.0})
        for (const auto mode : {SectionDropMode::MakeRoom, SectionDropMode::Cover})
            for (const bool group : {false, true})
                expectTheTakeMovesWithItsTrack(bpm, mode, group);
}
