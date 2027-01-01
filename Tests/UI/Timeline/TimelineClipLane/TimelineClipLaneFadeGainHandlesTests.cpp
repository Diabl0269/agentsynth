// TimelineClipLaneFadeGainHandlesTests.cpp -- the fade in, fade out and gain handles of a selected audio clip, driven
// through the lane's real mouse path. Each drag keeps its values apart from the document, paints from them, and one
// undo step commits exactly them on release.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/ClipAccessibilityText.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"

using synth::ui::ClipFadeGainHandles;
using Handle = ClipFadeGainHandles::Handle;

namespace {

struct HandleBed : ClipLaneFixture {
    synth::TrackId track;
    ClipId clip;

    HandleBed() {
        track = doc.addTrack(TrackKind::Audio, "Audio");
        clip = doc.addClip(track, 0.0, 8.0, "Tone");
        doc.setClipAsset(clip, "Audio/tone.wav", 0.0);
        selection.setSelection({clip});
    }

    ClipFadeGainHandles& handles() { return lane.getHandlesForTest(); }
    juce::Point<float> centreOfHandle(Handle h) {
        const auto r = handles().rectsForClipForTest(clip);
        return centreOf(h == Handle::FadeIn ? r.fadeIn : h == Handle::FadeOut ? r.fadeOut : r.gain);
    }
    // press the handle, move to `to`, and leave the button down
    void pressAndDrag(Handle h, juce::Point<float> to) {
        const auto from = centreOfHandle(h);
        lane.mouseDown(leftClick(lane, from));
        lane.mouseDrag(leftDrag(lane, to, from));
    }
    void release(juce::Point<float> at, juce::Point<float> anchor) { lane.mouseUp(leftDrag(lane, at, anchor)); }
    const synth::Clip& stored() { return *doc.getClip(clip); }
};

} // namespace

TEST(ClipFadeGainHandles, ASelectedAudioClipShowsThreeHandlesAndAMidiOrUnselectedClipShowsNone) {
    HandleBed bed;
    const auto rects = bed.handles().rectsForClipForTest(bed.clip);
    EXPECT_TRUE(rects.shown);
    EXPECT_LT(rects.fadeIn.getX(), rects.fadeOut.getX());
    const auto clipRect = bed.lane.getClipRect(bed.clip);
    EXPECT_GE(rects.gain.getX(), clipRect.getX()) << "the volume line's band runs the clip's whole width";
    EXPECT_GE(rects.gain.getRight(), clipRect.getRight() - 2);
    EXPECT_EQ(rects.gain.getHeight(), ClipFadeGainHandles::kGainHitHeight);
    EXPECT_EQ(rects.gain.getCentreY(), rects.gainLineY);

    // Unselected: a press on the spot is a clip press (it selects), never a handle drag.
    bed.selection.clear();
    bed.lane.mouseDown(leftClick(bed.lane, centreOf(rects.fadeIn)));
    EXPECT_FALSE(bed.handles().isDragging());
    bed.lane.mouseUp(leftClick(bed.lane, centreOf(rects.fadeIn)));

    // A MIDI clip has none.
    const auto midiTrack = bed.doc.addTrack(TrackKind::Midi, "M");
    const auto midi = bed.doc.addClip(midiTrack, 0.0, 8.0, "m");
    bed.selection.setSelection({midi});
    EXPECT_FALSE(bed.handles().rectsForClipForTest(midi).shown);
}

TEST(ClipFadeGainHandles, DraggingTheFadeInHandleSetsTheFadeOnReleaseAsOneUndoStep) {
    HandleBed bed;
    const int serial = bed.undo.getEditSerial();
    const auto from = bed.centreOfHandle(Handle::FadeIn);
    const juce::Point<float> to{from.x + (float)(bed.state.beatToX(2.0) - bed.state.beatToX(0.0)), from.y};
    bed.pressAndDrag(Handle::FadeIn, to);

    EXPECT_TRUE(bed.handles().isDragging());
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 2.0);
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0) << "the document is untouched until the release";
    EXPECT_EQ(bed.undo.getEditSerial(), serial);

    bed.release(to, from);
    EXPECT_EQ(bed.stored().fadeInBeats, 2.0) << "what the drag showed is what was committed";
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
    EXPECT_TRUE(bed.undo.undo());
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0);
}

TEST(ClipFadeGainHandles, TheFadeOutHandleSetsTheFadeFromTheClipEnd) {
    HandleBed bed;
    const auto from = bed.centreOfHandle(Handle::FadeOut);
    const juce::Point<float> to{from.x - (float)(bed.state.beatToX(8.0) - bed.state.beatToX(6.0)), from.y};
    bed.pressAndDrag(Handle::FadeOut, to);
    bed.release(to, from);
    EXPECT_EQ(bed.stored().fadeOutBeats, 2.0);
    EXPECT_EQ(bed.stored().fadeInBeats, 0.0);
}

// Regression test for FRO3029: a fade handle at fade 0 sits inside the clip's edge, and the first move shifted the fade
// by that gap as well as by the move.
TEST(ClipFadeGainHandles, AFadeHandleFollowsThePointerFromWhereItWasGrabbedWithNoJumpOnTheFirstMove) {
    HandleBed bed;
    for (const bool fadeIn : {true, false}) {
        const auto h = fadeIn ? Handle::FadeIn : Handle::FadeOut;
        const auto from = bed.centreOfHandle(h);
        const float dx = fadeIn ? 1.0f : -1.0f;
        bed.pressAndDrag(h, {from.x + dx, from.y});
        const double beats =
            fadeIn ? bed.handles().getPreviewForTest().fadeInBeats : bed.handles().getPreviewForTest().fadeOutBeats;
        EXPECT_LT(beats, 0.5) << "one pixel moved is a sliver of fade, not the handle's distance from the edge";
        bed.release({from.x + dx, from.y}, from);
        bed.doc.setClipFades(bed.clip, 0.0, 0.0);
        bed.undo.undo();
    }
    // Grabbed off-centre on the handle, the fade end stays under the same offset.
    const auto from = bed.centreOfHandle(Handle::FadeIn);
    const juce::Point<float> grab{from.x + 3.0f, from.y};
    bed.lane.mouseDown(leftClick(bed.lane, grab));
    bed.lane.mouseDrag(
        leftDrag(bed.lane, {grab.x + (float)(bed.state.beatToX(2.0) - bed.state.beatToX(0.0)), from.y}, grab));
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 2.0);
    bed.lane.cancelDrag();
}

TEST(ClipFadeGainHandles, FadesStayInsideTheClip) {
    HandleBed bed;
    bed.doc.setClipFades(bed.clip, 0.0, 6.0);
    auto from = bed.centreOfHandle(Handle::FadeIn);
    juce::Point<float> far{(float)bed.state.beatToX(20.0), from.y};
    bed.pressAndDrag(Handle::FadeIn, far);
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 8.0);
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeOutBeats, 0.0);
    bed.release(far, from);

    from = bed.centreOfHandle(Handle::FadeOut);
    juce::Point<float> before{(float)bed.state.beatToX(-5.0), from.y};
    bed.pressAndDrag(Handle::FadeOut, before);
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeOutBeats, 8.0);
    EXPECT_EQ(bed.handles().getPreviewForTest().fadeInBeats, 0.0);
    bed.release(before, from);
}

TEST(ClipFadeGainHandles, DraggingTheGainHandleUpAndDownSetsTheGainWithinItsRange) {
    HandleBed bed;
    auto from = bed.centreOfHandle(Handle::Gain);
    juce::Point<float> up{from.x, from.y - 40.0f};
    bed.pressAndDrag(Handle::Gain, up);
    EXPECT_NEAR(bed.handles().getPreviewForTest().gainDb, 10.0, 1e-9);
    EXPECT_EQ(bed.handles().readout(), "+10.0 dB");
    bed.release(up, from);
    EXPECT_NEAR(bed.stored().gainDb, 10.0, 1e-9);

    from = bed.centreOfHandle(Handle::Gain);
    bed.pressAndDrag(Handle::Gain, {from.x, from.y - 5000.0f});
    EXPECT_EQ(bed.handles().getPreviewForTest().gainDb, ClipFadeGainHandles::kMaxGainDb);
    bed.lane.cancelDrag();
    bed.pressAndDrag(Handle::Gain, {from.x, from.y + 5000.0f});
    EXPECT_EQ(bed.handles().getPreviewForTest().gainDb, ClipFadeGainHandles::kMinGainDb);
}

TEST(ClipFadeGainHandles, AFadeHandleOverTheVolumeLineTakesThePressAndTheLineTakesTheRest) {
    HandleBed bed;
    bed.doc.setClipGainDb(bed.clip, ClipFadeGainHandles::kMaxGainDb); // the line at the clip's top, under the handles
    const auto rects = bed.handles().rectsForClipForTest(bed.clip);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(rects, rects.fadeIn.getCentre()), Handle::FadeIn);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(rects, rects.fadeOut.getCentre()), Handle::FadeOut);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(rects, {rects.gain.getCentreX(), rects.gainLineY}), Handle::Gain);

    // Two fade handles on one spot: the one whose centre is nearer the pointer wins.
    ClipFadeGainHandles::Rects over;
    over.shown = true;
    over.fadeIn = {0, 0, 10, 10};
    over.fadeOut = {6, 0, 10, 10};
    over.gain = {0, 0, 40, 16};
    EXPECT_EQ(ClipFadeGainHandles::handleAt(over, {7, 5}), Handle::FadeIn);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(over, {9, 5}), Handle::FadeOut);
    EXPECT_EQ(ClipFadeGainHandles::handleAt(over, {30, 5}), Handle::Gain);
}

// Regression test for FRO2913: the clip volume line is a grab band along the whole clip, so a drag starting anywhere on
// it changes the gain, and one undo restores it.
TEST(ClipFadeGainHandles, ADragAnywhereAlongTheVolumeLineChangesTheGainAndOneUndoRestoresIt) {
    HandleBed bed;
    const auto rects = bed.handles().rectsForClipForTest(bed.clip);
    const float lineY = (float)rects.gainLineY;
    for (const int x : {rects.gain.getX() + 3, rects.gain.getCentreX(), rects.gain.getRight() - 3}) {
        const int serial = bed.undo.getEditSerial();
        const auto before = bed.stored().gainDb;
        const juce::Point<float> from{(float)x, lineY + 6.0f}; // inside the 16 px band, off the 2 px line
        bed.lane.mouseDown(leftClick(bed.lane, from));
        ASSERT_EQ(bed.handles().getActiveHandleForTest(), Handle::Gain) << "x " << x;
        const juce::Point<float> to{from.x, from.y - 12.0f};
        bed.lane.mouseDrag(leftDrag(bed.lane, to, from));
        bed.release(to, from);
        EXPECT_NEAR(bed.stored().gainDb, before + 3.0, 1e-9) << "x " << x;
        EXPECT_EQ(bed.undo.getEditSerial(), serial + 1);
        EXPECT_TRUE(bed.undo.undo());
        EXPECT_NEAR(bed.stored().gainDb, before, 1e-9) << "x " << x;
    }
    // Above and below the band is the clip itself, not the line.
    const juce::Point<float> off{(float)rects.gain.getCentreX(), lineY + 12.0f};
    bed.lane.mouseDown(leftClick(bed.lane, off));
    EXPECT_FALSE(bed.handles().isDragging());
    bed.lane.mouseUp(leftClick(bed.lane, off));
}

TEST(ClipFadeGainHandles, TheVolumeLineSitsHigherTheLouderTheClipAndTheRangeIsWide) {
    const juce::Rectangle<int> clip{10, 20, 200, 80};
    int previous = 1 << 20;
    for (const double db : {-96.0, -60.0, -12.0, 0.0, 12.0, 36.0}) {
        const int y = ClipFadeGainHandles::gainLineY(clip, db);
        EXPECT_LT(y, previous) << db;
        previous = y;
        EXPECT_GE(y - ClipFadeGainHandles::kGainHitHeight / 2, clip.getY()) << "the band stays inside the clip";
        EXPECT_LE(y + ClipFadeGainHandles::kGainHitHeight / 2, clip.getBottom());
    }
    EXPECT_EQ(ClipFadeGainHandles::gainLineY(clip, -500.0), ClipFadeGainHandles::gainLineY(clip, -96.0));
    EXPECT_EQ(ClipFadeGainHandles::clampGainDb(-500.0), -96.0);
    EXPECT_EQ(ClipFadeGainHandles::clampGainDb(500.0), 36.0);
    EXPECT_EQ(ClipFadeGainHandles::clampGainDb(-60.04), -60.0) << "the old floor is no longer the limit";
    EXPECT_EQ(ClipFadeGainHandles::clampGainDb(30.0), 30.0) << "past the old +12";
    EXPECT_EQ(ClipFadeGainHandles::gainText(-96.0), "-96.0 dB");
}

TEST(ClipFadeGainHandles, ShiftMakesAGainDragAFineOne) {
    EXPECT_DOUBLE_EQ(ClipFadeGainHandles::gainDragStepPx(40.0, false), 40.0);
    EXPECT_DOUBLE_EQ(ClipFadeGainHandles::gainDragStepPx(40.0, true), 40.0 * ClipFadeGainHandles::kFineDragFactor);

    HandleBed bed;
    constexpr int kShift = juce::ModifierKeys::shiftModifier;
    const auto from = bed.centreOfHandle(Handle::Gain);
    const juce::Point<float> to{from.x, from.y - 40.0f};
    bed.lane.mouseDown(leftClick(bed.lane, from, kShift));
    ASSERT_EQ(bed.handles().getActiveHandleForTest(), Handle::Gain);
    bed.lane.mouseDrag(leftDrag(bed.lane, to, from, kShift));
    EXPECT_NEAR(bed.handles().getPreviewForTest().gainDb, 1.0, 1e-9) << "40 px is 10 dB, a tenth of it fine";
    // Letting go of Shift part way continues from where the line is: no jump.
    const juce::Point<float> further{from.x, from.y - 44.0f};
    bed.lane.mouseDrag(leftDrag(bed.lane, further, from));
    EXPECT_NEAR(bed.handles().getPreviewForTest().gainDb, 2.0, 1e-9);
    bed.lane.cancelDrag();
}

// Regression test for FRO2913: an undo or redo of a fade or gain change glides the drawn values instead of jumping.
TEST(ClipFadeGainHandles, UndoAndRedoGlideTheDrawnFadesAndGainFromTheOldValuesToTheNew) {
    HandleBed bed;
    bed.handles().forceGlideForTest(true);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    synth::ui::setReducedMotionForTest(false);

    const auto from = bed.centreOfHandle(Handle::Gain);
    const juce::Point<float> to{from.x, from.y - 40.0f}; // +10 dB
    bed.pressAndDrag(Handle::Gain, to);
    bed.release(to, from);
    bed.lane.refreshFromDoc();
    ASSERT_NEAR(bed.stored().gainDb, 10.0, 1e-9);
    EXPECT_FALSE(bed.handles().isGliding()) << "the drag's own commit lands at once";

    ASSERT_TRUE(bed.undo.undo());
    bed.lane.refreshFromDoc();
    EXPECT_NEAR(bed.stored().gainDb, 0.0, 1e-9) << "the document is final at once";
    EXPECT_TRUE(bed.handles().isGliding());
    bed.handles().stepGlideForTest(40.0);
    const double mid = bed.handles().valuesFor(bed.stored()).gainDb;
    EXPECT_GT(mid, 0.0) << "mid-glide the drawn gain is between the old value and the new";
    EXPECT_LT(mid, 10.0);
    bed.handles().stepGlideForTest(400.0);
    EXPECT_FALSE(bed.handles().isGliding());
    EXPECT_NEAR(bed.handles().valuesFor(bed.stored()).gainDb, 0.0, 1e-9);

    ASSERT_TRUE(bed.undo.redo());
    bed.lane.refreshFromDoc();
    bed.handles().stepGlideForTest(40.0);
    const double up = bed.handles().valuesFor(bed.stored()).gainDb;
    EXPECT_GT(up, 0.0);
    EXPECT_LT(up, 10.0);
    bed.handles().stepGlideForTest(400.0);
    EXPECT_NEAR(bed.handles().valuesFor(bed.stored()).gainDb, 10.0, 1e-9);

    // The fades glide with it, and an ordinary edit (a key nudge) never does.
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
    bed.lane.refreshFromDoc();
    EXPECT_FALSE(bed.handles().isGliding());
    bed.doc.setClipFades(bed.clip, 0.0, 0.0);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

TEST(ClipFadeGainHandles, EscapeAbandonsAHandleDragAndAClickWithoutMovingAddsNoUndoStep) {
    HandleBed bed;
    const int serial = bed.undo.getEditSerial();
    const auto from = bed.centreOfHandle(Handle::Gain);
    bed.pressAndDrag(Handle::Gain, {from.x, from.y - 40.0f});
    EXPECT_TRUE(bed.lane.cancelDrag());
    bed.release({from.x, from.y - 40.0f}, from);
    EXPECT_EQ(bed.stored().gainDb, 0.0);
    EXPECT_EQ(bed.undo.getEditSerial(), serial);

    bed.lane.mouseDown(leftClick(bed.lane, from));
    bed.lane.mouseUp(leftClick(bed.lane, from));
    EXPECT_EQ(bed.undo.getEditSerial(), serial);
}

TEST(ClipFadeGainHandles, TheKeysNudgeFadesAndGainAsOneUndoStepEach) {
    HandleBed bed;
    const int serial = bed.undo.getEditSerial();
    constexpr int kShiftAlt = juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier;
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(kShiftAlt), 0)));
    EXPECT_GT(bed.stored().fadeInBeats, 0.0);
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_NEAR(bed.stored().gainDb, 0.5, 1e-9);
    EXPECT_EQ(bed.undo.getEditSerial(), serial + 2);
    EXPECT_TRUE(bed.lane.keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_NEAR(bed.stored().gainDb, 0.0, 1e-9);
}

TEST(ClipFadeGainHandles, ThePaintedClipSurvivesFadesGainCrossfadesAndADragInFlight) {
    HandleBed bed;
    const auto second = bed.doc.addClip(bed.track, 6.0, 8.0, "Two"); // overlaps Tone by two beats
    bed.doc.setClipAsset(second, "Audio/tone.wav", 0.0);
    bed.doc.setClipFades(bed.clip, 1.0, 0.5);
    bed.doc.setClipGainDb(bed.clip, -12.0);
    bed.selection.setSelection({bed.clip, second});
    juce::Image image(juce::Image::ARGB, bed.lane.getWidth(), bed.lane.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        bed.lane.paintEntireComponent(g, false);
    }
    const auto from = bed.centreOfHandle(Handle::Gain);
    bed.pressAndDrag(Handle::Gain, {from.x, from.y - 30.0f});
    juce::Graphics g(image);
    bed.lane.paintEntireComponent(g, false);
    bed.lane.cancelDrag();
    EXPECT_EQ(bed.stored().gainDb, -12.0) << "a cancelled drag leaves the clip as it was";
}

TEST(ClipFadeGainHandles, TheScreenReaderTextNamesGainAndFades) {
    HandleBed bed;
    bed.doc.setClipGainDb(bed.clip, -3.0);
    bed.doc.setClipFades(bed.clip, 1.0, 0.5);
    const auto text = synth::ui::describeClipForAccessibility(bed.stored(), *bed.doc.getTrackForClip(bed.clip), 4.0);
    EXPECT_TRUE(text.contains("gain -3.0 dB")) << text;
    EXPECT_TRUE(text.contains("fade in 1 beat")) << text;
    EXPECT_TRUE(text.contains("fade out 0.5 beats")) << text;
}

// The pitch tag ("-12.25 st") sits under the handles whatever the fades are, so none covers it: they show on a mere
// hover. The volume line reaches it only near silence, a curve dot only on a fade bent far down.
TEST(ClipFadeGainHandles, ThePitchTagIsClearOfEveryHandleForAnyFadeAndWidth) {
    for (const int width : {60, 120, 400}) {
        const juce::Rectangle<int> clipRect(10, 20, width, 56);
        const auto tag = ClipFadeGainHandles::pitchTagBounds(clipRect, 48);
        ASSERT_FALSE(tag.isEmpty()) << width;
        for (double fadeOut = 0.0; fadeOut <= 4.0; fadeOut += 0.125) {
            ClipFadeGainHandles::Values values;
            values.fadeOutBeats = fadeOut;
            const auto rects = ClipFadeGainHandles::rectsFor(
                clipRect, width / 4.0, values, ClipFadeGainHandles::kHandleSize, ClipFadeGainHandles::kNameStripHeight);
            EXPECT_FALSE(tag.intersects(rects.fadeIn)) << width << " " << fadeOut;
            EXPECT_FALSE(tag.intersects(rects.fadeOut)) << width << " " << fadeOut;
            EXPECT_FALSE(tag.intersects(rects.curveOut)) << width << " " << fadeOut;
            for (const double gainDb : {-40.0, 0.0, 36.0}) {
                values.gainDb = gainDb;
                EXPECT_FALSE(tag.intersects(ClipFadeGainHandles::rectsFor(clipRect, width / 4.0, values,
                                                                          ClipFadeGainHandles::kHandleSize,
                                                                          ClipFadeGainHandles::kNameStripHeight)
                                                .gain))
                    << width << " " << fadeOut << " " << gainDb;
            }
        }
    }
    EXPECT_TRUE(ClipFadeGainHandles::pitchTagBounds({0, 0, 200, 24}, 48).isEmpty());
}
