// TimelineClipLaneSectionGlideTests.cpp -- a section move, place or delete and a repeat stamp glide the clips they
// change instead of popping them: moved clips glide from where they were, clips that come or go with a section block
// grow from and shrink toward that block's origin (docs/layout/undo-glide.md "Points, dots and clips"). The lane is
// refreshed on every doc notification, the way the timeline panel does it, so the section edit's own steps reach it.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"

using synth::PlacementId;
using synth::SectionDropMode;
using synth::SectionId;
using synth::TrackId;
using synth::ui::AnimationMode;

namespace {

constexpr double kSpb = 0.5;

struct ModeGuard {
    explicit ModeGuard(AnimationMode mode) { synth::ui::setAnimationMode(mode); }
    ~ModeGuard() { synth::ui::setAnimationMode(AnimationMode::followSystem); }
};

// Track A: c0 [0,4) and c1 [4,8) in the Verse, tail [8,12) after it. Track B: bass [0,8) in the Verse.
struct SectionRig
    : ClipLaneFixture
    , TimelineDoc::Listener {
    TrackId a, b;
    ClipId c0, c1, tail, bass;
    SectionId verse;
    PlacementId first;

    SectionRig() {
        a = doc.addTrack(TrackKind::Midi, "A");
        b = doc.addTrack(TrackKind::Midi, "B");
        c0 = doc.addClip(a, 0.0, 4.0, "c0");
        doc.addNote(c0, makeNote(0.0, 60));
        c1 = doc.addClip(a, 4.0, 4.0, "c1");
        tail = doc.addClip(a, 8.0, 4.0, "tail");
        bass = doc.addClip(b, 0.0, 8.0, "bass");
        verse = doc.makeSection(0.0, 8.0, "Verse", 0, kSpb);
        first = doc.getPlacements().front().id;
        lane.refreshFromDoc();
        doc.addListener(this);
        lane.getClipGlideForTest().forceAnimateForTest(true);
        lane.getEnterExitForTest().forceAnimateForTest(true);
    }
    ~SectionRig() override { doc.removeListener(this); }
    void timelineChanged(const TimelineDoc&) override { lane.refreshFromDoc(); }

    juce::Rectangle<int> drawn(ClipId id) const { return lane.getDrawnClipRectForTest(id); }
    juce::Rectangle<int> resting(ClipId id) const { return lane.getClipRect(id); }
    synth::ui::KeyedRectTween& glide() { return lane.getClipGlideForTest(); }
    synth::ui::ClipLaneEnterExit& exits() { return lane.getEnterExitForTest(); }
    void paintFrame() {
        juce::Image frame(juce::Image::ARGB, lane.getWidth(), lane.getHeight(), true);
        juce::Graphics g(frame);
        lane.paintEntireComponent(g, false);
    }
    std::vector<ClipId> clipsOn(TrackId track, double from, double to) const {
        std::vector<ClipId> out;
        for (const auto& clip : doc.getTrack(track)->clips)
            if (clip.startBeat >= from && clip.startBeat < to)
                out.push_back(clip.id);
        return out;
    }
};

} // namespace

// Regression test for FRO1619: a section move deleted and re-stamped its clips, so they vanished and popped in.
TEST(TimelineClipLaneSectionGlide, AForwardSectionMoveGlidesItsClipsFromWhereTheyWereAndSettles) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    const auto from = r.drawn(r.c0);
    ASSERT_TRUE(r.doc.movePlacement(r.first, 12.0, SectionDropMode::MakeRoom, kSpb));
    ASSERT_NE(r.doc.getClip(r.c0), nullptr) << "the moved clip keeps its id";
    const auto to = r.resting(r.c0);
    ASSERT_GT(to.getX(), from.getX() + 4);
    ASSERT_TRUE(r.glide().isAnimating());
    EXPECT_EQ(r.drawn(r.c0).getX(), from.getX()) << "the first frame is where the clip was";
    EXPECT_TRUE(r.exits().ghosts().empty()) << "nothing leaves: the same clips moved";
    r.glide().stepForTest(80.0);
    EXPECT_GT(r.drawn(r.c0).getX(), from.getX());
    EXPECT_LT(r.drawn(r.c0).getX(), to.getX());
    EXPECT_NE(r.drawn(r.tail), r.resting(r.tail)) << "the clip the move pushed glides too";
    r.paintFrame();
    r.glide().stepForTest(600.0);
    EXPECT_FALSE(r.glide().isAnimating());
    EXPECT_EQ(r.drawn(r.c0), to);
}

TEST(TimelineClipLaneSectionGlide, ARepeatStampGlidesOnlyTheStampedClipsNotTheOneBeingEdited) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    ASSERT_TRUE(r.doc.placeSection(r.verse, 8.0, SectionDropMode::MakeRoom, kSpb).isValid());
    r.glide().stepForTest(600.0);
    r.exits().stepForTest(600.0);
    const auto copy = r.clipsOn(r.a, 8.0, 12.0);
    ASSERT_EQ(copy.size(), 1u);
    const int wide = r.drawn(r.c0).getWidth();

    ASSERT_TRUE(r.doc.resizeClip(copy.front(), 2.0));
    ASSERT_TRUE(r.glide().isAnimating());
    EXPECT_EQ(r.drawn(copy.front()), r.resting(copy.front())) << "the edited clip lands at once";
    ASSERT_NE(r.doc.getClip(r.c0), nullptr);
    EXPECT_LT(r.resting(r.c0).getWidth(), wide);
    EXPECT_EQ(r.drawn(r.c0).getWidth(), wide) << "the other copy's clip glides to its new length";
    EXPECT_EQ(r.drawn(r.bass), r.resting(r.bass)) << "a clip the stamp left alone stays";
    r.glide().stepForTest(600.0);
    EXPECT_EQ(r.drawn(r.c0), r.resting(r.c0));
}

// Under Reduce Motion the other repeats' clips take their new length at once and fade in; nothing travels.
TEST(TimelineClipLaneSectionGlide, UnderReduceMotionARepeatStampLandsAndFadesTheOtherRepeats) {
    ModeGuard reduced(AnimationMode::reduced);
    SectionRig r;
    ASSERT_TRUE(r.doc.placeSection(r.verse, 8.0, SectionDropMode::MakeRoom, kSpb).isValid());
    r.glide().stepForTest(600.0);
    r.exits().stepForTest(600.0);
    const auto copy = r.clipsOn(r.a, 8.0, 12.0);
    ASSERT_EQ(copy.size(), 1u);

    ASSERT_TRUE(r.doc.resizeClip(copy.front(), 2.0));
    EXPECT_EQ(r.drawn(r.c0), r.resting(r.c0)) << "no travel under Reduce Motion: the new length at once";
    EXPECT_TRUE(r.glide().isFading()) << "the restamped repeat fades in";
    EXPECT_TRUE(r.exits().ghosts().empty()) << "the same clip, so nothing leaves";
    r.glide().stepForTest(600.0);
    EXPECT_FALSE(r.glide().isAnimating());
}

TEST(TimelineClipLaneSectionGlide, ACopyAwayFromItsOriginalGrowsFromItsBlocksMiddleAndADeleteShrinksItBackThere) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    const auto placed = r.doc.placeSection(r.verse, 12.0, SectionDropMode::MakeRoom, kSpb);
    ASSERT_TRUE(placed.isValid());
    const auto copies = r.clipsOn(r.a, 12.0, 20.0);
    ASSERT_EQ(copies.size(), 2u);
    const auto rest = r.resting(copies.front());
    const int middle = (int)r.state.beatToX(16.0); // the copy's block is [12, 20)
    EXPECT_LE(r.drawn(copies.front()).getWidth(), 1) << "a new copy starts with no width";
    EXPECT_NEAR(r.drawn(copies.front()).getX(), middle, 1) << "at its block's middle, like the block above it";
    r.glide().stepForTest(80.0);
    EXPECT_GT(r.drawn(copies.front()).getWidth(), 1);
    EXPECT_LT(r.drawn(copies.front()).getWidth(), rest.getWidth());
    r.glide().stepForTest(600.0);
    EXPECT_EQ(r.drawn(copies.front()), rest);

    ASSERT_TRUE(r.doc.deletePlacementAndBars(placed, kSpb));
    ASSERT_TRUE(r.exits().isExitingForTest());
    EXPECT_EQ(r.exits().ghosts().size(), 3u) << "both copies on A and the bass copy on B";
    for (const auto& ghost : r.exits().ghosts()) {
        EXPECT_EQ(ghost.origin, synth::ui::MotionOrigin::Centre);
        EXPECT_NEAR(ghost.anchor(), (float)middle, 1.0f) << "every clip shrinks toward the block's middle";
    }
    EXPECT_FLOAT_EQ(r.exits().scale(), 1.0f);
    r.exits().stepForTest(90.0);
    EXPECT_LT(r.exits().scale(), 1.0f);
    EXPECT_GT(r.exits().scale(), 0.0f);
    EXPECT_FLOAT_EQ(r.exits().alpha(), 1.0f) << "full motion shrinks, it does not fade";
    r.paintFrame();
    r.exits().stepForTest(400.0);
    EXPECT_FALSE(r.exits().isExitingForTest());
    EXPECT_TRUE(r.exits().ghosts().empty());
}

TEST(TimelineClipLaneSectionGlide, UnderReduceMotionAMoveLandsAndFadesAndADeleteFadesItsClipsOut) {
    ModeGuard reduced(AnimationMode::reduced);
    SectionRig r;
    ASSERT_TRUE(r.doc.movePlacement(r.first, 12.0, SectionDropMode::MakeRoom, kSpb));
    EXPECT_EQ(r.drawn(r.c0), r.resting(r.c0)) << "no travel under Reduce Motion";
    EXPECT_TRUE(r.glide().isFading());
    r.glide().stepForTest(600.0);

    ASSERT_TRUE(r.doc.deletePlacementAndBars(r.first, kSpb));
    ASSERT_TRUE(r.exits().isExitingForTest());
    r.exits().stepForTest(40.0);
    EXPECT_FLOAT_EQ(r.exits().scale(), 1.0f) << "the picture does not shrink";
    EXPECT_LT(r.exits().alpha(), 1.0f) << "it fades";
    r.exits().stepForTest(200.0);
    EXPECT_FALSE(r.exits().isExitingForTest()) << "the fade is short";
}

TEST(TimelineClipLaneSectionGlide, WithAnimationsOffEverySectionEditLandsAtOnce) {
    ModeGuard off(AnimationMode::off);
    SectionRig r;
    ASSERT_TRUE(r.doc.movePlacement(r.first, 12.0, SectionDropMode::MakeRoom, kSpb));
    EXPECT_FALSE(r.glide().isAnimating());
    EXPECT_EQ(r.drawn(r.c0), r.resting(r.c0));
    ASSERT_TRUE(r.doc.placeSection(r.verse, 0.0, SectionDropMode::MakeRoom, kSpb).isValid());
    EXPECT_FALSE(r.glide().isAnimating());
    ASSERT_TRUE(r.doc.deletePlacementAndBars(r.doc.getPlacements().back().id, kSpb));
    EXPECT_FALSE(r.exits().isExitingForTest());
    EXPECT_TRUE(r.exits().ghosts().empty());
}

TEST(TimelineClipLaneSectionGlide, ALoadOrAReplaceWithNoSurvivingClipGrowsAndShrinksNothing) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    TimelineDoc other;
    const auto track = other.addTrack(TrackKind::Midi, "Other");
    other.addClip(track, 2.0, 4.0, "x");
    other.makeSection(0.0, 8.0, "Intro", 0, kSpb);
    ASSERT_TRUE(r.doc.fromVar(other.toVar()));
    r.lane.refreshFromDoc();
    EXPECT_FALSE(r.glide().isAnimating()) << "a new song is not an edit";
    EXPECT_TRUE(r.exits().ghosts().empty());

    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(r.doc.toVar()));
    r.lane.setTimelineDoc(&loaded);
    EXPECT_FALSE(r.glide().isAnimating());
    EXPECT_TRUE(r.exits().ghosts().empty());
    r.lane.setTimelineDoc(&r.doc);
}

TEST(TimelineClipLaneSectionGlide, AnOrdinaryClipEditStillLandsAtOnce) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    ASSERT_TRUE(r.doc.moveClip(r.tail, 10.0));
    EXPECT_FALSE(r.glide().isAnimating());
    ASSERT_TRUE(r.doc.resizeClip(r.c1, 2.0)); // inside the Verse, but it has no other copy to stamp
    EXPECT_FALSE(r.glide().isAnimating());
    EXPECT_TRUE(r.exits().ghosts().empty());
    r.doc.insertTime(0.0, 4.0, kSpb);
    EXPECT_FALSE(r.glide().isAnimating()) << "inserting bars is not a section edit";
}

// Regression test for FRO1532: an undo or redo that left no clip standing was taken for a load, so redoing the delete
// of the only clip's section popped the clip away and undoing it popped the clip back.
TEST(TimelineClipLaneSectionGlide, UndoAndRedoOfDeletingTheOnlyClipsSectionGrowAndShrinkIt) {
    ModeGuard full(AnimationMode::full);
    struct OneClip
        : ClipLaneFixture
        , TimelineDoc::Listener {
        ClipId only;
        OneClip() {
            const auto track = doc.addTrack(TrackKind::Midi, "A");
            only = doc.addClip(track, 0.0, 4.0, "only");
            doc.makeSection(0.0, 4.0, "Intro", 0, kSpb);
            doc.makeSection(4.0, 8.0, "Verse", 0, kSpb);
            lane.refreshFromDoc();
            doc.addListener(this);
            lane.getClipGlideForTest().forceAnimateForTest(true);
            lane.getEnterExitForTest().forceAnimateForTest(true);
        }
        ~OneClip() override { doc.removeListener(this); }
        void timelineChanged(const TimelineDoc&) override { lane.refreshFromDoc(); }
    } r;
    const auto intro = r.doc.getPlacements().front().id;
    r.undo.recordTimelineChange(r.doc, [&] { r.doc.deletePlacementAndBars(intro, kSpb); });
    ASSERT_EQ(r.doc.getClip(r.only), nullptr);
    ASSERT_TRUE(r.lane.getEnterExitForTest().isExitingForTest()) << "the delete itself shrinks the clip away";
    r.lane.getEnterExitForTest().stepForTest(600.0);

    ASSERT_TRUE(r.undo.undo());
    ASSERT_NE(r.doc.getClip(r.only), nullptr);
    ASSERT_TRUE(r.lane.getClipGlideForTest().isAnimating()) << "undo grows the clip back in";
    EXPECT_LE(r.lane.getDrawnClipRectForTest(r.only).getWidth(), 1);
    r.lane.getClipGlideForTest().stepForTest(600.0);
    EXPECT_EQ(r.lane.getDrawnClipRectForTest(r.only), r.lane.getClipRect(r.only));

    ASSERT_TRUE(r.undo.redo());
    ASSERT_EQ(r.doc.getClip(r.only), nullptr);
    ASSERT_TRUE(r.lane.getEnterExitForTest().isExitingForTest()) << "redo shrinks it away again, not a pop";
    EXPECT_EQ(r.lane.getEnterExitForTest().ghosts().size(), 1u);
}

// Regression test for FRO1757: an undone copy's clips shrank toward their own centres, not into the original's edge
// the copy grew out of, and a redo mid-shrink started the clips over from nothing.
TEST(TimelineClipLaneSectionGlide, AnUndoneCopysClipsShrinkIntoTheOriginalsEdgeAndARedoMidShrinkGrowsFromThere) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    const int edge = (int)r.state.beatToX(8.0);
    r.undo.recordTimelineChange(r.doc, [&] { r.doc.placeSection(r.verse, 8.0, SectionDropMode::MakeRoom, kSpb); });
    const auto copies = r.clipsOn(r.a, 8.0, 16.0);
    ASSERT_EQ(copies.size(), 2u);
    const auto second = copies.back(); // [12, 16): away from the edge, so its own left edge is not the anchor
    EXPECT_NEAR(r.drawn(second).getX(), edge, 1) << "it grows out of the original's right edge";
    r.glide().stepForTest(80.0);
    EXPECT_GT(r.drawn(second).getX(), edge + 1);
    EXPECT_LT(r.drawn(second).getX(), r.resting(second).getX());
    r.glide().stepForTest(600.0);

    ASSERT_TRUE(r.undo.undo());
    ASSERT_EQ(r.exits().ghosts().size(), 3u);
    for (const auto& ghost : r.exits().ghosts()) {
        EXPECT_EQ(ghost.origin, synth::ui::MotionOrigin::Left);
        EXPECT_NEAR(ghost.anchor(), (float)edge, 1.0f) << "back into the edge it grew out of";
    }
    r.exits().stepForTest(0.0);
    r.exits().stepForTest(60.0);
    const float shrunk = r.exits().scale();
    ASSERT_GT(shrunk, 0.05f);
    ASSERT_LT(shrunk, 1.0f);
    ASSERT_TRUE(r.undo.redo());
    const auto back = r.clipsOn(r.a, 8.0, 16.0);
    ASSERT_EQ(back.size(), 2u);
    const auto rest = r.resting(back.front());
    EXPECT_NEAR(r.drawn(back.front()).getWidth(), rest.getWidth() * shrunk, 1.5)
        << "the redo grows from the size the shrink had reached, no jump";
}

// A split's two halves look unlike the one selected clip they replace, so the old picture fades off them.
TEST(TimelineClipLaneSectionGlide, ASplitFadesTheOldClipsPictureOffItsTwoHalves) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    const auto whole = r.resting(r.tail);
    ASSERT_TRUE(r.doc.splitClipAtTempo(r.tail, 2.0, kSpb).second.isValid());
    ASSERT_TRUE(r.exits().isExitingForTest());
    ASSERT_EQ(r.exits().ghosts().size(), 1u);
    EXPECT_EQ(r.exits().ghosts().front().rect, whole) << "the whole clip as it was";
    r.lane.refreshFromDoc();
    EXPECT_EQ(r.exits().ghosts().size(), 1u) << "a second refresh does not cut the fade short";
    r.exits().stepForTest(90.0);
    EXPECT_FLOAT_EQ(r.exits().scale(), 1.0f) << "it fades where it stands";
    EXPECT_LT(r.exits().alpha(), 1.0f);
    r.paintFrame();
    r.exits().stepForTest(400.0);
    EXPECT_TRUE(r.exits().ghosts().empty());
}

TEST(TimelineClipLaneSectionGlide, ATrimAloneIsNoSplitAndLeavesNoPicture) {
    ModeGuard full(AnimationMode::full);
    SectionRig r;
    ASSERT_TRUE(r.doc.resizeClip(r.tail, 2.0));
    EXPECT_TRUE(r.exits().ghosts().empty());
}

namespace {

// One plain clip (no section block anywhere), added as an undo step.
struct BlocklessRig
    : ClipLaneFixture
    , TimelineDoc::Listener {
    ClipId clip;
    BlocklessRig() {
        const auto track = doc.addTrack(TrackKind::Audio, "Take");
        doc.addTrack(TrackKind::Audio, "Other");
        lane.refreshFromDoc();
        doc.addListener(this);
        lane.getClipGlideForTest().forceAnimateForTest(true);
        lane.getEnterExitForTest().forceAnimateForTest(true);
        undo.recordTimelineChange(doc, [&] { clip = doc.addClip(track, 4.0, 8.0, "Take"); });
    }
    ~BlocklessRig() override { doc.removeListener(this); }
    void timelineChanged(const TimelineDoc&) override { lane.refreshFromDoc(); }
};

} // namespace

// Regression test for FRO2877: a clip with no section block shrank into its centre on undo but a redo grew it from its
// left edge, so the redo was not the undo played backwards. The default origin of every block-less clip is its centre.
TEST(TimelineClipLaneSectionGlide, ABlocklessClipGrowsOnRedoFromTheCentreItsUndoShrankInto) {
    ModeGuard full(AnimationMode::full);
    BlocklessRig r;
    const auto rest = r.lane.getClipRect(r.clip);
    ASSERT_GT(rest.getWidth(), 100);

    ASSERT_TRUE(r.undo.undo());
    ASSERT_EQ(r.lane.getEnterExitForTest().ghosts().size(), 1u);
    const auto& ghost = r.lane.getEnterExitForTest().ghosts().front();
    EXPECT_EQ(ghost.origin, synth::ui::MotionOrigin::Centre);
    EXPECT_NEAR(ghost.anchor(), (float)rest.getCentreX(), 1.0f) << "the undo shrinks into the clip's own middle";
    r.lane.getEnterExitForTest().stepForTest(600.0);

    ASSERT_TRUE(r.undo.redo());
    const auto restAgain = r.lane.getClipRect(r.clip);
    ASSERT_TRUE(r.lane.getClipGlideForTest().isAnimating()) << "the redo grows the clip back in";
    for (const double ms : {0.0, 30.0, 40.0, 40.0}) {
        r.lane.getClipGlideForTest().stepForTest(ms);
        const auto drawn = r.lane.getDrawnClipRectForTest(r.clip);
        EXPECT_NEAR(drawn.getCentreX(), restAgain.getCentreX(), 1.5) << "the middle stays put on every frame";
        EXPECT_NEAR(drawn.getCentreY(), restAgain.getCentreY(), 1.5);
        if (drawn.getWidth() < restAgain.getWidth() - 2) {
            EXPECT_LT(drawn.getHeight(), restAgain.getHeight())
                << "a centre grow scales the height too, as the exit does";
            EXPECT_NEAR((double)drawn.getWidth() / restAgain.getWidth(),
                        (double)drawn.getHeight() / restAgain.getHeight(), 0.08);
        }
    }
    r.lane.getClipGlideForTest().stepForTest(600.0);
    EXPECT_EQ(r.lane.getDrawnClipRectForTest(r.clip), r.lane.getClipRect(r.clip));
}
