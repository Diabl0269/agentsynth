// TimelineClipLaneHoverHandlesTests.cpp -- an audio clip shows its fade and volume handles while the pointer is over
// it, selected or not: what a press, a drag, a click and Shift do on them there, that a press beside them still selects
// and moves the clip, and how they fade. Driven through the lane's real mouse path.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"

using synth::ui::ClipFadeGainHandles;
using HoverHandle = ClipFadeGainHandles::Handle;

namespace {

struct HoverBed : ClipLaneFixture {
    synth::TrackId track;
    ClipId clip, other;

    HoverBed() {
        track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = add(0.0);
        other = add(10.0);
    }
    ClipId add(double start) {
        const auto id = doc.addClip(track, start, 8.0, "Tone");
        doc.setClipAsset(id, "Audio/tone.wav", 0.0);
        return id;
    }
    ClipFadeGainHandles& handles() { return lane.getHandlesForTest(); }
    ClipFadeGainHandles::Rects rects(ClipId id) { return handles().rectsForClipForTest(id); }
    void hover(juce::Point<float> at) { lane.mouseMove(makeClipMouseEvent(lane, at, juce::ModifierKeys(), false, at)); }
    juce::Point<float> bodyOf(ClipId id) { // on the clip, off the line and the corner handles
        const auto r = lane.getClipRect(id);
        return {(float)r.getCentreX(), (float)r.getBottom() - 4.0f};
    }
    juce::Point<float> lineOf(ClipId id) {
        const auto r = rects(id);
        return {(float)r.gain.getCentreX() + 20.0f, (float)r.gainLineY};
    }
    void press(juce::Point<float> at, int mods = 0) { lane.mouseDown(leftClick(lane, at, mods)); }
    void drag(juce::Point<float> to, juce::Point<float> from) { lane.mouseDrag(leftDrag(lane, to, from)); }
    void release(juce::Point<float> at, juce::Point<float> from) { lane.mouseUp(leftDrag(lane, at, from)); }
    juce::Image paint() {
        juce::Image image(juce::Image::ARGB, lane.getWidth(), lane.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        lane.paintEntireComponent(g, false);
        return image;
    }
    const synth::Clip& stored(ClipId id) { return *doc.getClip(id); }
};

struct FadesOnForTest {
    explicit FadesOnForTest(bool reduced) {
        // Full motion ignores the system's Reduce Motion, so that case follows the system.
        synth::ui::setAnimationMode(reduced ? synth::ui::AnimationMode::followSystem : synth::ui::AnimationMode::full);
        synth::ui::setReducedMotionForTest(reduced);
    }
    ~FadesOnForTest() {
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    }
};

} // namespace

TEST(ClipHoverHandles, HoveringAnUnselectedClipShowsItsHandlesAndLeavingHidesThem) {
    HoverBed bed;
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 0.0f);
    const auto bare = bed.paint();
    bed.hover(bed.bodyOf(bed.clip));
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 1.0f);
    EXPECT_EQ(bed.handles().shownAmount(bed.other), 0.0f);
    EXPECT_TRUE(bed.selection.getSelected().empty()) << "looking is not selecting";
    const auto shown = bed.paint();
    const auto handle = bed.rects(bed.clip).fadeIn.getCentre();
    EXPECT_NE(bare.getPixelAt(handle.x, handle.y), shown.getPixelAt(handle.x, handle.y));
    bed.lane.mouseExit(leftClick(bed.lane, {}));
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 0.0f);
    EXPECT_TRUE(imagesIdentical(bare, bed.paint()));
}

// Regression test for FRO3047: a clip's fade and volume handles showed, and worked, only after a click selected it.
TEST(ClipHoverHandles, AHandleOfAHoveredClipDragsWithoutSelectingItInOneUndoStep) {
    HoverBed bed;
    bed.selection.setSelection({bed.other});
    bed.hover(bed.bodyOf(bed.clip));
    const int serial = bed.undo.getEditSerial();

    auto from = bed.lineOf(bed.clip);
    bed.press(from);
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), HoverHandle::Gain);
    bed.drag(from.translated(0.0f, -24.0f), from);
    bed.release(from.translated(0.0f, -24.0f), from);
    EXPECT_NEAR(bed.stored(bed.clip).gainDb, 6.0, 1e-9);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
    EXPECT_EQ(bed.selection.getSelected(), std::vector<ClipId>{bed.other}) << "the selection is left alone";
    ASSERT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.stored(bed.clip).gainDb, 0.0);

    from = centreOf(bed.rects(bed.clip).fadeIn);
    bed.hover(from);
    bed.press(from);
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), HoverHandle::FadeIn);
    bed.drag(from.translated(80.0f, 0.0f), from);
    bed.release(from.translated(80.0f, 0.0f), from);
    EXPECT_EQ(bed.stored(bed.clip).fadeInBeats, 2.0);
    EXPECT_EQ(bed.stored(bed.other).fadeInBeats, 0.0);
    EXPECT_EQ(bed.selection.getSelected(), std::vector<ClipId>{bed.other});
}

TEST(ClipHoverHandles, APressBesideTheThinLineSelectsAndMovesTheClip) {
    HoverBed bed;
    for (const float off : {-6.0f, 6.0f}) { // inside the band a selected clip has, off the hovered clip's thin one
        bed.selection.clear();
        const double start = bed.stored(bed.clip).startBeat;
        const auto from = bed.lineOf(bed.clip).translated(0.0f, off);
        bed.hover(from);
        EXPECT_EQ(bed.rects(bed.clip).gain.getHeight(), ClipFadeGainHandles::kGainHoverHitHeight);
        bed.press(from);
        EXPECT_FALSE(bed.handles().isDragging());
        EXPECT_TRUE(bed.selection.contains(bed.clip));
        bed.drag(from.translated(40.0f, 0.0f), from);
        bed.release(from.translated(40.0f, 0.0f), from);
        EXPECT_EQ(bed.stored(bed.clip).startBeat, start + 1.0);
        EXPECT_EQ(bed.stored(bed.clip).gainDb, 0.0);
        EXPECT_EQ(bed.rects(bed.clip).gain.getHeight(), ClipFadeGainHandles::kGainHitHeight)
            << "selected, the line has its wide band";
    }
}

TEST(ClipHoverHandles, AClickOnAHandleThatMovesNothingSelectsTheClipAndShiftClickAddsIt) {
    HoverBed bed;
    bed.selection.setSelection({bed.other});
    const int serial = bed.undo.getEditSerial();
    const auto at = centreOf(bed.rects(bed.clip).fadeIn);
    bed.hover(at);
    bed.press(at, juce::ModifierKeys::shiftModifier);
    EXPECT_FALSE(bed.handles().isDragging());
    bed.release(at, at);
    EXPECT_EQ(bed.selection.getSelected().size(), 2u);

    bed.selection.setSelection({bed.other});
    bed.hover(at);
    bed.press(at);
    bed.release(at, at);
    EXPECT_EQ(bed.selection.getSelected(), std::vector<ClipId>{bed.clip});
    EXPECT_EQ(bed.undo.getEditSerial(), serial);
}

TEST(ClipHoverHandles, TheLeftEdgeStillTrimsBelowTheCornerHandle) {
    HoverBed bed;
    const auto rect = bed.lane.getClipRect(bed.other);
    const juce::Point<float> from{(float)rect.getX() + 2.0f, (float)rect.getBottom() - 5.0f};
    bed.hover(from);
    bed.press(from);
    EXPECT_FALSE(bed.handles().isDragging());
    bed.drag(from.translated(40.0f, 0.0f), from);
    bed.release(from.translated(40.0f, 0.0f), from);
    EXPECT_EQ(bed.stored(bed.other).startBeat, 11.0);
    EXPECT_EQ(bed.stored(bed.other).lengthBeats, 7.0);
}

TEST(ClipHoverHandles, TheyFadeInAndOutAndHandOverFromClipToClip) {
    const FadesOnForTest motion(false);
    HoverBed bed;
    bed.handles().forceHoverFadeForTest(true);
    const auto bare = bed.paint();
    bed.hover(bed.bodyOf(bed.clip));
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 0.0f) << "the first frame is the bare clip: no pop";
    bed.handles().stepHoverFadeForTest(40.0);
    const float part = bed.handles().shownAmount(bed.clip);
    EXPECT_GT(part, 0.0f);
    EXPECT_LT(part, 1.0f);
    const auto mid = bed.paint();
    bed.hover(bed.bodyOf(bed.other)); // half way in, the pointer crosses to the next clip
    EXPECT_NEAR(bed.handles().shownAmount(bed.clip), part, 1e-4f) << "it leaves from where it had got to";
    bed.handles().stepHoverFadeForTest(400.0);
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 0.0f);
    EXPECT_EQ(bed.handles().shownAmount(bed.other), 1.0f);

    bed.hover(bed.bodyOf(bed.clip));
    bed.handles().stepHoverFadeForTest(400.0);
    const auto full = bed.paint();
    const auto corner = bed.rects(bed.clip).fadeIn.getCentre();
    EXPECT_NE(mid.getPixelAt(corner.x, corner.y), bare.getPixelAt(corner.x, corner.y));
    EXPECT_NE(mid.getPixelAt(corner.x, corner.y), full.getPixelAt(corner.x, corner.y));
}

TEST(ClipHoverHandles, UnderReduceMotionTheyLandAtOnce) {
    const FadesOnForTest motion(true);
    HoverBed bed;
    bed.handles().forceHoverFadeForTest(true);
    bed.hover(bed.bodyOf(bed.clip));
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 1.0f);
}

TEST(ClipHoverHandles, AScrollAnEditOrAToolChangeUnderARestingPointerIsFollowed) {
    HoverBed bed;
    const auto at = bed.bodyOf(bed.clip);
    bed.hover(at);
    bed.state.firstVisibleBeat = 10.0; // the next clip slides under the pointer
    bed.paint();
    EXPECT_EQ(bed.handles().hoveredClip(), bed.other);
    bed.lane.setActiveTool(synth::ui::EditTool::Split);
    bed.paint();
    EXPECT_FALSE(bed.handles().hoveredClip().isValid()) << "another tool has another use for the press";
    bed.lane.setActiveTool(synth::ui::EditTool::Select);
    bed.paint();
    EXPECT_EQ(bed.handles().hoveredClip(), bed.other);
    bed.doc.removeClip(bed.other);
    bed.lane.refreshFromDoc();
    bed.paint();
    EXPECT_FALSE(bed.handles().hoveredClip().isValid());
}

TEST(ClipHoverHandles, WhereTwoClipsOverlapTheSelectedOnesHandlesAnswer) {
    HoverBed bed;
    const auto over = bed.add(0.0); // right over the first clip
    bed.selection.setSelection({over});
    bed.hover(bed.bodyOf(bed.clip));
    const auto from = bed.lineOf(over);
    bed.press(from);
    bed.drag(from.translated(0.0f, -24.0f), from);
    bed.release(from.translated(0.0f, -24.0f), from);
    EXPECT_NEAR(bed.stored(over).gainDb, 6.0, 1e-9);
    EXPECT_EQ(bed.stored(bed.clip).gainDb, 0.0);
}

TEST(ClipHoverHandles, AMidiClipAndAFrozenTracksClipShowNone) {
    HoverBed bed;
    const auto midiTrack = bed.doc.addTrack(TrackKind::Midi, "M");
    const auto midi = bed.doc.addClip(midiTrack, 0.0, 8.0, "m");
    bed.hover(bed.bodyOf(midi));
    EXPECT_EQ(bed.handles().shownAmount(midi), 0.0f);

    synth::TrackFreeze freeze;
    freeze.assetRef = "Audio/freeze-1.wav";
    freeze.stripUuid = "strip";
    freeze.lengthBeats = 8.0;
    ASSERT_TRUE(bed.doc.setTrackFreeze(bed.track, freeze));
    bed.hover(bed.bodyOf(bed.clip));
    EXPECT_EQ(bed.handles().shownAmount(bed.clip), 0.0f);
}

// A take lane's clip is an ordinary clip: its handles show on hover, drag, and glide back on undo like a track's.
TEST(ClipHoverHandles, ATakeLaneClipHasTheSameHandlesAndUndoGlide) {
    HoverBed bed;
    const FadesOnForTest motion(false);
    const auto takeLane = bed.doc.addTakeLane(bed.track);
    bed.lane.setTrackExtraHeights({2 * bed.lane.getRowHeight()});
    bed.lane.setTakeLaneHeights(
        {{synth::ui::LaneSlot(bed.lane.getRowHeight()), synth::ui::LaneSlot(bed.lane.getRowHeight())}});
    const auto take = bed.doc.addClip(synth::ClipRow{bed.track, takeLane}, 0.0, 8.0, "Take");
    bed.doc.setClipAsset(take, "Audio/take.wav", 0.0);
    bed.handles().forceGlideForTest(true);
    bed.lane.refreshFromDoc();

    bed.hover(bed.bodyOf(take));
    EXPECT_EQ(bed.handles().hoveredClip(), take);
    const auto from = bed.lineOf(take);
    bed.press(from);
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), HoverHandle::Gain);
    bed.drag(from.translated(0.0f, -24.0f), from);
    bed.release(from.translated(0.0f, -24.0f), from);
    bed.lane.refreshFromDoc();
    ASSERT_GT(bed.stored(take).gainDb, 0.0);

    ASSERT_TRUE(bed.undo.undo());
    bed.lane.refreshFromDoc();
    EXPECT_EQ(bed.stored(take).gainDb, 0.0);
    EXPECT_TRUE(bed.handles().isGliding());
    bed.handles().stepGlideForTest(400.0);
    EXPECT_NEAR(bed.handles().valuesFor(bed.stored(take)).gainDb, 0.0, 1e-6);
}

// Regression test: on a take lane's short clip the selected line's wide band covered the middle, so dragging a selected
// take to another lane changed its volume instead.
TEST(ClipHoverHandles, ASelectedShortClipStillMovesByItsMiddle) {
    HoverBed bed;
    const auto takeLane = bed.doc.addTakeLane(bed.track);
    bed.lane.setTrackExtraHeights({30});
    bed.lane.setTakeLaneHeights({{synth::ui::LaneSlot(30)}});
    const auto take = bed.doc.addClip(synth::ClipRow{bed.track, takeLane}, 0.0, 8.0, "Take");
    bed.doc.setClipAsset(take, "Audio/take.wav", 0.0);
    bed.lane.refreshFromDoc();
    bed.selection.setSelection({take});
    ASSERT_LE(bed.lane.getClipRect(take).getHeight(), 30);
    ASSERT_TRUE(bed.rects(take).shown);

    const auto from = centreOf(bed.lane.getClipRect(take));
    bed.hover(from);
    bed.press(from);
    EXPECT_FALSE(bed.handles().isDragging());
    bed.drag(from.translated(40.0f, 0.0f), from);
    bed.release(from.translated(40.0f, 0.0f), from);
    EXPECT_EQ(bed.stored(take).startBeat, 1.0);
    EXPECT_EQ(bed.stored(take).gainDb, 0.0);

    const auto line = bed.lineOf(take);
    bed.hover(line);
    bed.press(line);
    EXPECT_EQ(bed.handles().getActiveHandleForTest(), HoverHandle::Gain) << "the line itself still drags the volume";
    bed.release(line, line);
}
