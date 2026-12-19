// FadeCurveDocTests.cpp -- a clip's fade curves in the document: saved only when bent (so older projects save byte for
// byte as before and load straight), checked on load, carried by split, join, duplicate and stretch, and the drag
// preview kept out of the saved document, the revision and the listeners.
#include "Timeline/TimelineDoc/ClipEdgeSizing.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

struct CurveDoc {
    synth::TimelineDoc doc;
    synth::TrackId track;
    synth::ClipId clip;
    CurveDoc() {
        track = doc.addTrack(synth::TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 0.0, 8.0, "Tone");
        doc.setClipAsset(clip, "Audio/tone.wav", 0.0);
        doc.setClipFades(clip, 2.0, 1.0);
    }
    const synth::Clip& c(synth::ClipId id) { return *doc.getClip(id); }
    juce::String json() const { return juce::JSON::toString(doc.toVar()); }
};

struct CountingListener : synth::TimelineDoc::Listener {
    int calls = 0;
    void timelineChanged(const synth::TimelineDoc&) override { ++calls; }
};

} // namespace

TEST(FadeCurveDoc, BentFadesSurviveASaveAndLoad) {
    CurveDoc a;
    ASSERT_TRUE(a.doc.setClipFadeCurves(a.clip, 0.4, -0.75));
    synth::TimelineDoc b;
    ASSERT_TRUE(b.fromVar(juce::JSON::parse(a.json())));
    EXPECT_EQ(b.getClip(a.clip)->fadeInCurve, 0.4);
    EXPECT_EQ(b.getClip(a.clip)->fadeOutCurve, -0.75);
    EXPECT_EQ(b.getClip(a.clip)->fadeInBeats, 2.0);
}

// A project with straight fades writes no curve key at all, so it saves exactly as it did before curves existed, and
// a file without the keys (every older project) loads straight.
TEST(FadeCurveDoc, StraightFadesWriteNoCurveKeysAndAnOldFileLoadsStraight) {
    CurveDoc a;
    const auto text = a.json();
    EXPECT_FALSE(text.contains("fadeInCurve"));
    EXPECT_FALSE(text.contains("fadeOutCurve"));
    synth::TimelineDoc b;
    ASSERT_TRUE(b.fromVar(juce::JSON::parse(text)));
    EXPECT_EQ(b.getClip(a.clip)->fadeInCurve, 0.0);
    EXPECT_EQ(b.getClip(a.clip)->fadeOutCurve, 0.0);
    EXPECT_EQ(juce::JSON::toString(b.toVar()), text) << "byte for byte";

    // Bending and straightening again leaves the file as it was.
    a.doc.setClipFadeCurves(a.clip, 0.3, 0.0);
    a.doc.setClipFadeCurves(a.clip, 0.0, 0.0);
    EXPECT_EQ(a.json(), text);
}

TEST(FadeCurveDoc, ACurveOutsideMinusOneToOneIsRefusedBySetterAndLoader) {
    CurveDoc a;
    EXPECT_FALSE(a.doc.setClipFadeCurves(a.clip, 1.5, 0.0));
    EXPECT_FALSE(a.doc.setClipFadeCurves(a.clip, 0.0, std::nan("")));
    EXPECT_EQ(a.c(a.clip).fadeInCurve, 0.0);

    auto state = a.doc.toVar();
    auto* clip = state["tracks"][0]["clips"][0].getDynamicObject();
    ASSERT_NE(clip, nullptr);
    clip->setProperty("fadeInCurve", 3.0);
    synth::TimelineDoc b;
    EXPECT_FALSE(b.fromVar(state)) << "a curve out of range is malformed, not clamped";
}

TEST(FadeCurveDoc, SetClipFadesLeavesTheCurvesAndAStretchKeepsThem) {
    CurveDoc a;
    a.doc.setClipFadeCurves(a.clip, 0.5, -0.5);
    a.doc.setClipFades(a.clip, 3.0, 2.0);
    EXPECT_EQ(a.c(a.clip).fadeInCurve, 0.5);
    a.doc.setClipSourceBpm(a.clip, 120.0);
    ASSERT_TRUE(synth::applyWarpedClipStretch(a.doc, a.clip, 0.0, 16.0));
    EXPECT_EQ(a.c(a.clip).fadeInBeats, 6.0) << "the stretch scales the fades";
    EXPECT_EQ(a.c(a.clip).fadeInCurve, 0.5) << "and keeps their bend";
    EXPECT_EQ(a.c(a.clip).fadeOutCurve, -0.5);
}

TEST(FadeCurveDoc, SplitKeepsEachEdgesCurveAndStraightensTheCut) {
    CurveDoc a;
    a.doc.setClipFadeCurves(a.clip, 0.5, -0.5);
    const auto [left, right] = a.doc.splitClip(a.clip, 4.0);
    ASSERT_TRUE(right.isValid());
    EXPECT_EQ(a.c(left).fadeInCurve, 0.5);
    EXPECT_EQ(a.c(left).fadeOutBeats, 0.0);
    EXPECT_EQ(a.c(left).fadeOutCurve, 0.0) << "nothing fades at the cut";
    EXPECT_EQ(a.c(right).fadeInCurve, 0.0);
    EXPECT_EQ(a.c(right).fadeOutCurve, -0.5);

    ASSERT_TRUE(a.doc.joinClips(left, right));
    EXPECT_EQ(a.c(left).fadeInCurve, 0.5);
    EXPECT_EQ(a.c(left).fadeOutCurve, -0.5) << "the joined clip takes the right half's end";
}

TEST(FadeCurveDoc, ADuplicateKeepsBothCurves) {
    CurveDoc a;
    a.doc.setClipFadeCurves(a.clip, 0.25, 1.0);
    const auto dup = a.doc.duplicateClip(a.clip);
    ASSERT_TRUE(dup.isValid());
    EXPECT_EQ(a.c(dup).fadeInCurve, 0.25);
    EXPECT_EQ(a.c(dup).fadeOutCurve, 1.0);
}

// The drag preview is beside the document: never saved, never a revision, never a listener call; the hook hears it.
TEST(FadeCurveDoc, TheMixPreviewIsNotADocumentChange) {
    CurveDoc a;
    CountingListener listener;
    a.doc.addListener(&listener);
    int hooks = 0;
    a.doc.onMixPreviewChanged = [&] { ++hooks; };
    const auto text = a.json();
    const auto revision = a.doc.getRevision();

    a.doc.setClipMixPreview(synth::ClipMixPreview{a.clip, 4.0, 0.0, 0.7, 0.0, -12.0});
    a.doc.setClipMixPreview(synth::ClipMixPreview{a.clip, 4.0, 0.0, 0.7, 0.0, -12.0}); // the same: no second call
    EXPECT_EQ(hooks, 1);
    EXPECT_EQ(listener.calls, 0);
    EXPECT_EQ(a.doc.getRevision(), revision);
    EXPECT_EQ(a.json(), text);

    ASSERT_TRUE(a.doc.fromVar(juce::JSON::parse(text)));
    EXPECT_FALSE(a.doc.getClipMixPreview().has_value()) << "a replaced document ends any preview";
    a.doc.removeListener(&listener);
}

// A section's placements hold the same music: bending a fade on one placement's clip bends it on the other, and a
// curve alone is enough for two clips to differ.
TEST(FadeCurveDoc, ABendOnOnePlacementReachesItsSibling) {
    CurveDoc d;
    const auto section = d.doc.makeSection(0.0, 8.0, "A", 0xff00ff00, 0.5);
    ASSERT_TRUE(section.isValid());
    ASSERT_TRUE(d.doc.placeSection(section, 16.0, synth::SectionDropMode::Cover, 0.5).isValid());
    const auto& clips = d.doc.getTrack(d.track)->clips;
    ASSERT_EQ(clips.size(), 2u);
    const auto first = clips[0].startBeat < clips[1].startBeat ? clips[0].id : clips[1].id;
    const auto second = first == clips[0].id ? clips[1].id : clips[0].id;

    synth::Clip bent = d.c(first);
    bent.fadeInCurve = 0.5;
    EXPECT_FALSE(synth::sameClipContent(d.c(first), bent)) << "a curve alone makes two clips differ";

    ASSERT_TRUE(d.doc.setClipFadeCurves(first, 0.5, -0.25));
    EXPECT_DOUBLE_EQ(d.c(second).fadeInCurve, 0.5);
    EXPECT_DOUBLE_EQ(d.c(second).fadeOutCurve, -0.25);
}
